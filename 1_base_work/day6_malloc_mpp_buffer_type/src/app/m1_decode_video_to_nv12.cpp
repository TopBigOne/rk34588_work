#include "app/m1_decode_video_to_nv12.h"

#include <cerrno>        // errno
#include <cstdio>        // fopen、fwrite
#include <cstring>       // strerror
#include <linux/dma-buf.h> // DMA_BUF_IOCTL_SYNC、struct dma_buf_sync
#include <sys/ioctl.h>   // ioctl
#include <utility> // std::move
#include <vector>

#include "common/ffmpeg_utils.h"
#include "common/log.h"
#include "common/mpp_utils.h"
#include "common/time_utils.h"
#include "demux/mp4_demuxer.h"
#include "video/decode/annexb_converter.h"
#include "video/decode/mpp_video_decoder.h"

// 匿名命名空间（namespace 后面不写名字）：里面的常量和函数只在本文件里能用，别的 .cpp 看不见，
// 链接时也不会和别的文件里的同名函数冲突。作用和以前在前面加 static 一样
namespace {
    const char *const kTag = "M1";

    /**
     * @brief 对一块 dma-buf 做 CPU 缓存同步：CPU 读之前调一次（开始），读完调一次（结束）
     * @param[in] dmaBufFd      dma-buf fd（mpp_buffer_get_fd 拿到的）
     * @param[in] isAccessStart true = 开始读（DMA_BUF_SYNC_START）；false = 读完了（DMA_BUF_SYNC_END）
     * @return true = 成功；false = ioctl 失败（已打印原因）
     * @note 为什么要同步：解码器硬件写内存不经过 CPU 缓存。如果这块内存是"带缓存"的（纯内部配置用的 system heap 就是），
     *       CPU 缓存里可能还留着这块 buffer 上一次装的旧画面，不先让缓存作废，CPU 会读到旧数据。
     *       DMA_BUF_IOCTL_SYNC（linux/dma-buf.h）就是告诉内核"CPU 要开始 / 结束访问了"，内核按需要让缓存作废或写回；
     *       不带缓存的内存（system-uncached）内核什么都不用做，调用也没有坏处。
     *       不用 MPP 的 mpp_buffer_sync_ro_begin：它只对"MPP 认为带缓存"的组同步，外部组一律当成不带缓存跳过
     *       （rk_code/external/mpp/mpp/base/mpp_buffer.cpp 第 293～297 行），而 DRM dumb buffer 带不带缓存 MPP 并不知道
     */
    bool syncDmaBufForCpuRead(int dmaBufFd, bool isAccessStart) {
        // struct dma_buf_sync 只有一个字段 flags：START / END 二选一，再或上 READ（CPU 只读，不写）
        struct dma_buf_sync bufferSync = {};
        bufferSync.flags = (isAccessStart ? DMA_BUF_SYNC_START : DMA_BUF_SYNC_END) | DMA_BUF_SYNC_READ;
        if (ioctl(dmaBufFd, DMA_BUF_IOCTL_SYNC, &bufferSync) < 0) {
            LOGE(kTag, "DMA_BUF_IOCTL_SYNC(%s) fd %d 失败：%s", isAccessStart ? "START" : "END", dmaBufFd, strerror(errno));
            return false;
        }
        return true;
    }

    /**
     * @brief 把一帧 NV12 去掉 stride 填充后写进文件
     * @param[in] frame       解码帧
     * @param[in] outputFile  输出文件
     * @return true = 写成功；false = 失败
     * @note 第 1 步 拿 CPU 地址（第一次会 mmap）；第 2 步 缓存同步（开始）；第 3 步 逐行写；第 4 步 缓存同步（结束）。
     *       解码器的 buffer 每行 horStride 字节、一共 verStride 行（H.264 1080p 是 1920×1088），
     *       有效画面只有 width × height。Y 平面在前（verStride 行），UV 平面紧跟其后（verStride / 2 行）。
     *       逐行只写有效的 width 字节：先 height 行 Y，再 height / 2 行 UV
     */
    bool writeCompactNv12(MppFrame frame, FILE *outputFile) {
        MppBuffer frameBuffer = mpp_frame_get_buffer(frame);
        // 第 1 步 mpp_buffer_get_ptr：这块 buffer 在 CPU 这边的地址。分配时 MPP 并不 mmap（ptr 是 NULL），
        //   第一次调用 get_ptr 才调分配器的 mmap（mpp_buffer.cpp 第 175～176 行）：
        //   内部组 → allocator_dma_heap.c 第 345 行；外部 commit 的 → allocator_ext_dma.c 第 108 行。
        //   两处都是 mmap(NULL, 大小, 读写, MAP_SHARED, dma-buf fd, 0)：把同一块物理内存映射进本进程，不复制。
        //   映射一直留着，同一块 buffer 下次再来直接返回同一个地址
        const uint8_t *bufferStart = static_cast<const uint8_t *>(mpp_buffer_get_ptr(frameBuffer));
        if (!bufferStart) {
            LOGE(kTag, "mpp_buffer_get_ptr 返回空（mmap 失败）");
            return false;
        }
        const int dmaBufFd = mpp_buffer_get_fd(frameBuffer);
        const size_t width = mpp_frame_get_width(frame);
        const size_t height = mpp_frame_get_height(frame);
        const size_t horStride = mpp_frame_get_hor_stride(frame);
        const size_t verStride = mpp_frame_get_ver_stride(frame);

        // 第 2 步 CPU 要开始读了
        if (!syncDmaBufForCpuRead(dmaBufFd, true)) {
            return false;
        }

        // 第 3 步 逐行写
        bool isWriteOk = true;
        const uint8_t *yPlane = bufferStart;                          // Y 平面从 buffer 开头开始
        const uint8_t *uvPlane = bufferStart + horStride * verStride; // UV 平面在 Y 平面（含填充行）后面
        for (size_t rowIndex = 0; isWriteOk && rowIndex < height; rowIndex++) {
            isWriteOk = fwrite(yPlane + rowIndex * horStride, 1, width, outputFile) == width;
        }
        for (size_t rowIndex = 0; isWriteOk && rowIndex < height / 2; rowIndex++) {
            isWriteOk = fwrite(uvPlane + rowIndex * horStride, 1, width, outputFile) == width;
        }

        // 第 4 步 读完了（写文件失败也要结束同步，开始和结束必须成对）
        const bool isSyncEndOk = syncDmaBufForCpuRead(dmaBufFd, false);
        return isWriteOk && isSyncEndOk;
    }

    /**
     * @brief 把解码器里现在能取的帧都取出来写文件
     * @param[in]     decoder            解码器
     * @param[in]     outputFile         输出文件
     * @param[in]     maxFrameCount      最多写几帧，0 = 不限
     * @param[in,out] writtenFrameCount  已经写了几帧，每写一帧加 1
     * @param[out]    hasReachedEos      取到带 EOS 标志的帧时设成 true
     * @return true = 正常（包括写够了帧数提前返回）；false = 出错
     * @note 带错误标志的帧也照写（保持帧数对得上），但打一条警告。
     *       写够 maxFrameCount 帧就停：解码器里可能一次攒着好几帧，不在这里停的话会多写
     *       （2026-11-18 上板实测：要 300 帧写出了 306 帧）
     */
    bool drainFramesToFile(MppVideoDecoder &decoder, FILE *outputFile, int maxFrameCount, int &writtenFrameCount,
                           bool &hasReachedEos) {
        while (maxFrameCount <= 0 || writtenFrameCount < maxFrameCount) {
            MppFramePtr framePtr;
            const GetFrameResult getResult = decoder.getFrame(framePtr);
            if (getResult == GetFrameResult::None) {
                return true;
            }
            if (getResult == GetFrameResult::Error) {
                return false;
            }
            MppFrame frame = framePtr.get();
            if (mpp_frame_get_eos(frame)) {
                hasReachedEos = true;
            }
            if (!mpp_frame_get_buffer(frame)) {
                continue; // 只带 EOS 标志的空帧
            }
            if (mpp_frame_get_errinfo(frame) || mpp_frame_get_discard(frame)) {
                LOGW(kTag, "第 %d 帧带错误标志", writtenFrameCount);
            }
            if (!writeCompactNv12(frame, outputFile)) {
                LOGE(kTag, "写文件失败");
                return false;
            }
            writtenFrameCount++;
        }
        return true; // 写够了
    }
} // namespace

namespace m1 {
    /**
     * @brief M1 主流程
     * @param[in] inputPath      mp4 路径
     * @param[in] outputPath     nv12 路径
     * @param[in] maxFrameCount  最多几帧
     * @param[in] bufferModeKind     内存配置
     * @return 0 = 成功；1 = 失败
     * @note 第 1 步 打开 mp4、建 Annex B 转换和解码器；第 2 步 循环读包，只要视频包，转换后送进解码器、取帧写文件；
     *       第 3 步 文件读完送 EOS，把剩下的帧取完；第 4 步 打印统计
     */
    int runDecodeVideoToNv12(const char *inputPath, const char *outputPath, int maxFrameCount,
                             FrameBufferModeKind bufferModeKind) {
        // 第 1 步 打开
        Mp4Demuxer demuxer;
        if (!demuxer.open(inputPath)) {
            return 1;
        }
        const AVStream *videoStream = demuxer.getVideoStream();
        if (!videoStream) {
            LOGE(kTag, "%s 里没有视频流", inputPath);
            return 1;
        }
        AnnexbConverter annexbConverter;
        MppVideoDecoder decoder;
        const MppCodingType codingType =
                videoStream->codecpar->codec_id == AV_CODEC_ID_HEVC ? MPP_VIDEO_CodingHEVC : MPP_VIDEO_CodingAVC;
        if (!annexbConverter.init(videoStream) || !decoder.init(codingType, bufferModeKind)) {
            return 1;
        }
        FilePtr outputFilePtr(fopen(outputPath, "wb")); // "wb"：写、二进制
        if (!outputFilePtr) {
            LOGE(kTag, "打不开输出文件 %s", outputPath);
            return 1;
        }

        // 第 2 步 循环读包
        const int64_t startTimeUs = getSteadyTimeUs();
        int videoPacketCount = 0;
        int writtenFrameCount = 0;
        bool hasReachedEos = false;
        while (maxFrameCount <= 0 || writtenFrameCount < maxFrameCount) {
            AvPacketPtr packetPtr;
            if (demuxer.readPacket(packetPtr) != ReadPacketResult::Packet) {
                break; // 读完了（或出错）
            }
            if (packetPtr->stream_index != videoStream->index) {
                continue; // 音频包不要
            }
            videoPacketCount++;
            const int64_t packetTimestamp = packetPtr->pts != AV_NOPTS_VALUE ? packetPtr->pts : packetPtr->dts;
            const int64_t ptsUs = convertToMicroseconds(packetTimestamp, videoStream->time_base);

            std::vector<AvPacketPtr> annexbPackets;
            if (!annexbConverter.convert(std::move(packetPtr), annexbPackets)) {
                return 1;
            }
            for (const AvPacketPtr &annexbPacketPtr : annexbPackets) {
                // 第一个包打印开头几个字节：应该是起始码 00 00 00 01，证明 Annex B 转换生效了
                if (videoPacketCount == 1) {
                    const uint8_t *data = annexbPacketPtr->data;
                    LOGI(kTag, "第一个包 %d 字节，开头 %02x %02x %02x %02x %02x", annexbPacketPtr->size, data[0], data[1],
                         data[2], data[3], data[4]);
                }
                // 送进去；满了就先取帧再重送
                while (true) {
                    const FeedResult feedResult = decoder.feedPacket(
                            annexbPacketPtr->data, static_cast<size_t>(annexbPacketPtr->size), ptsUs);
                    if (feedResult == FeedResult::Sent) {
                        break;
                    }
                    if (feedResult == FeedResult::Error) {
                        return 1;
                    }
                    if (!drainFramesToFile(decoder, outputFilePtr.get(), maxFrameCount, writtenFrameCount, hasReachedEos)) {
                        return 1;
                    }
                    sleepForUs(1000);
                }
            }
            if (!drainFramesToFile(decoder, outputFilePtr.get(), maxFrameCount, writtenFrameCount, hasReachedEos)) {
                return 1;
            }
        }

        // 第 3 步 送 EOS，取完剩下的帧（限制了帧数时就不等了）
        if (maxFrameCount <= 0) {
            while (decoder.feedEndOfStream() == FeedResult::Full) {
                drainFramesToFile(decoder, outputFilePtr.get(), maxFrameCount, writtenFrameCount, hasReachedEos);
                sleepForUs(1000);
            }
            int64_t lastProgressTimeUs = getSteadyTimeUs();
            while (!hasReachedEos && getSteadyTimeUs() - lastProgressTimeUs < 2 * 1000 * 1000) {
                const int frameCountBefore = writtenFrameCount;
                if (!drainFramesToFile(decoder, outputFilePtr.get(), maxFrameCount, writtenFrameCount, hasReachedEos)) {
                    return 1;
                }
                if (writtenFrameCount != frameCountBefore) {
                    lastProgressTimeUs = getSteadyTimeUs();
                }
                sleepForUs(1000);
            }
        }

        // 第 4 步 统计
        const double elapsedSeconds = (getSteadyTimeUs() - startTimeUs) / 1e6;
        LOGI(kTag, "视频包 %d 个，写出 %d 帧，EOS %s，info change %d 次，用时 %.2f 秒（%.1f fps）→ %s", videoPacketCount,
             writtenFrameCount, hasReachedEos ? "收到" : "没收到", decoder.getInfoChangeCount(), elapsedSeconds,
             writtenFrameCount / elapsedSeconds, outputPath);
        const FrameBufferStats stats = decoder.getFrameBufferStats();
        LOGI(kTag, "内存配置 %s：%s；组 %d 块（上限 %d），输出帧见过 %d 块不同 buffer，我们自己分配 %zu 字节，"
                   "MPP 内部组总量 现在 %u 字节 / 最大 %u 字节",
             getFrameBufferModeTitle(stats.modeKind), stats.allocatorName.c_str(), stats.groupBufferCount,
             stats.groupLimitCount, stats.distinctOutputBufferCount, stats.externalAllocatedBytes,
             stats.mppInternalTotalNowBytes, stats.mppInternalTotalMaxBytes);
        return 0;
    }
} // namespace m1
