#include "video/decode/mpp_video_decoder.h"

#include <utility> // std::move

#include "common/log.h"

// 匿名命名空间：里面的东西只在本文件里能用（作用和以前在前面加 static 一样）
namespace {
    const char *const kTag = "MppVideoDecoder";
} // namespace

/**
 * @brief 创建解码器
 * @param[in] codingType               码流格式
 * @param[in] requestedBufferModeKind  输出图像内存的配置
 * @return true = 成功；false = 失败
 * @note 第 0 步 按配置新建 FrameBufferMode 子类；第 1 步 创建；第 2 步 按码流格式初始化；第 3 步 关掉内部分帧。
 *       第 0 步只 new 对象，不分配内存：解码器要等解析出 SPS（知道宽高）以后才发 info change，那时才准备内存
 */
bool MppVideoDecoder::init(MppCodingType codingType, FrameBufferModeKind requestedBufferModeKind) {
    if (decoderCtx) {
        LOGE(kTag, "init 只能调用一次");
        return false;
    }
    // 第 0 步 策略对象：以后 info change 时怎么准备内存，全由它决定
    frameBufferModePtr = createFrameBufferMode(requestedBufferModeKind);
    {
        std::lock_guard<std::mutex> statsLock(statsMutex); // lock_guard：构造时加锁，出了大括号自动解锁
        frameBufferStats.modeKind = frameBufferModePtr->getKind();
    }
    LOGI(kTag, "输出图像内存配置：%s", frameBufferModePtr->getTitle());

    // 第 1 步 创建：mpp_create 写回两个值（实例、函数表），所以传它们的地址
    MPP_CHECK(mpp_create(&decoderCtx, &decoderApi), false);
    // 第 2 步 初始化成"解码器"，码流格式由 codingType 决定（H.264 / H.265 用的是同一套接口）
    MPP_CHECK(mpp_init(decoderCtx, MPP_CTX_DEC, codingType), false);

    // 第 3 步 split_parse = 0：不让解码器自己找帧边界。mp4 拆出来的包本来就是一整帧，
    // 一个包对应一个 pts；要是打开内部分帧，解码器会把包拼起来再切开，pts 和帧就可能对不上
    MPP_CHECK(mpp_dec_cfg_init(&decoderCfg), false);
    // GET_CFG：先把解码器当前的配置读到 decoderCfg 里，再改其中一项，最后 SET_CFG 写回去
    MPP_CHECK(decoderApi->control(decoderCtx, MPP_DEC_GET_CFG, decoderCfg), false);
    MPP_CHECK(mpp_dec_cfg_set_u32(decoderCfg, "base:split_parse", 0), false);
    MPP_CHECK(decoderApi->control(decoderCtx, MPP_DEC_SET_CFG, decoderCfg), false);
    return true;
}

/**
 * @brief 送一整帧的码流
 * @param[in] data       码流
 * @param[in] sizeBytes  字节数
 * @param[in] ptsUs      显示时间，微秒
 * @return Sent / Full / Error
 * @note 第 1 步 包成 MppPacket 并带上 pts；第 2 步 送进解码器
 */
FeedResult MppVideoDecoder::feedPacket(const uint8_t *data, size_t sizeBytes, int64_t ptsUs) {
    // 第 1 步 包成 MppPacket：mpp_packet_init 不复制数据，只记下地址和长度。
    // 它的参数是 void*（不带 const），所以要 const_cast；解码器不会改这块数据
    MppPacket rawPacket = nullptr;
    MPP_CHECK(mpp_packet_init(&rawPacket, const_cast<uint8_t *>(data), sizeBytes), FeedResult::Error);
    MppPacketPtr packetPtr(rawPacket); // 函数返回时自动 mpp_packet_deinit
    // pts 跟着包走：解出来的帧上用 mpp_frame_get_pts 取回同一个数
    mpp_packet_set_pts(packetPtr.get(), ptsUs);

    // 第 2 步 送进去。MPP_ERR_BUFFER_FULL 不是错误：输入队列满了，等解码器消化一些再送
    const MPP_RET putRet = decoderApi->decode_put_packet(decoderCtx, packetPtr.get());
    if (putRet == MPP_OK) {
        return FeedResult::Sent;
    }
    if (putRet == MPP_ERR_BUFFER_FULL) {
        return FeedResult::Full;
    }
    LOGE(kTag, "decode_put_packet ret=%d", static_cast<int>(putRet));
    return FeedResult::Error;
}

/**
 * @brief 送一个只带 EOS 标志的空包
 * @return Sent / Full / Error
 * @note 数据指针是 nullptr、长度 0，MPP 认这种包
 */
FeedResult MppVideoDecoder::feedEndOfStream() {
    MppPacket rawPacket = nullptr;
    MPP_CHECK(mpp_packet_init(&rawPacket, nullptr, 0), FeedResult::Error);
    MppPacketPtr packetPtr(rawPacket);
    mpp_packet_set_eos(packetPtr.get()); // 打上"后面没有了"的标志

    const MPP_RET putRet = decoderApi->decode_put_packet(decoderCtx, packetPtr.get());
    if (putRet == MPP_OK) {
        return FeedResult::Sent;
    }
    if (putRet == MPP_ERR_BUFFER_FULL) {
        return FeedResult::Full;
    }
    LOGE(kTag, "decode_put_packet(EOS) ret=%d", static_cast<int>(putRet));
    return FeedResult::Error;
}

/**
 * @brief 取一个输出帧
 * @param[out] outputFramePtr  取到的帧
 * @return Frame / None / Error
 * @note 循环：取到的是 info change 帧就处理掉，接着取，直到取到真正的帧或者没有帧
 */
GetFrameResult MppVideoDecoder::getFrame(MppFramePtr &outputFramePtr) {
    while (true) {
        MppFrame rawFrame = nullptr;
        MPP_CHECK(decoderApi->decode_get_frame(decoderCtx, &rawFrame), GetFrameResult::Error);
        if (!rawFrame) {
            return GetFrameResult::None; // 现在没有帧：还没解出来，或者还没送够码流
        }
        MppFramePtr framePtr(rawFrame);
        if (mpp_frame_get_info_change(rawFrame)) {
            // info change 帧没有画面，只告诉我们"宽高、stride 定下来了，请准备内存池"
            if (!handleInfoChange(rawFrame)) {
                return GetFrameResult::Error;
            }
            continue; // framePtr 在这里析构，info change 帧被释放
        }
        if (mpp_frame_get_buffer(rawFrame)) {
            updateFrameBufferStats(rawFrame); // 带画面的帧：数一数用的是哪块 buffer
        }
        outputFramePtr = std::move(framePtr); // 所有权交给调用方
        return GetFrameResult::Frame;
    }
}

/**
 * @brief 清空解码器
 * @return true = 成功；false = 失败
 * @note MppApi::reset：丢掉所有还没解的码流和还没取走的帧，解码器回到"等关键帧"的状态
 *       （rk_mpi.h 里的说明：clear all data in mpp context, discard all packet and frame）
 */
bool MppVideoDecoder::reset() {
    MPP_CHECK(decoderApi->reset(decoderCtx), false);
    return true;
}

/**
 * @brief 处理 info change
 * @param[in] infoChangeFrame  info change 帧
 * @return true = 成功；false = 失败
 * @note 第 1 步 读新参数；第 2 步 按配置准备内存（4 种配置只有这一步不一样）；第 3 步 告诉解码器"准备好了"
 */
bool MppVideoDecoder::handleInfoChange(MppFrame infoChangeFrame) {
    // 第 1 步 读新参数
    const RK_U32 width = mpp_frame_get_width(infoChangeFrame);
    const RK_U32 height = mpp_frame_get_height(infoChangeFrame);
    const RK_U32 horStride = mpp_frame_get_hor_stride(infoChangeFrame);
    const RK_U32 verStride = mpp_frame_get_ver_stride(infoChangeFrame);
    const size_t bufSizeBytes = mpp_frame_get_buf_size(infoChangeFrame); // 一帧要多大的 buffer
    infoChangeCount++;
    LOGI(kTag, "info change：%ux%u，stride %ux%u，buf_size %zu，配置 %s", width, height, horStride, verStride,
         bufSizeBytes, frameBufferModePtr->getTitle());
    // 分辨率变了时旧 buffer 都作废，"见过几块"重新数
    seenOutputBuffers.clear();
    {
        std::lock_guard<std::mutex> statsLock(statsMutex);
        frameBufferStats.infoChangeCount = infoChangeCount;
        frameBufferStats.frameWidth = static_cast<int>(width);
        frameBufferStats.frameHeight = static_cast<int>(height);
        frameBufferStats.frameBufferSizeBytes = bufSizeBytes;
        frameBufferStats.distinctOutputBufferCount = 0;
    }

    // 第 2 步 准备内存：流程在父类 FrameBufferMode::setUpFrameBuffers，每一步具体怎么做在 4 个子类里
    if (!frameBufferModePtr->setUpFrameBuffers(decoderCtx, decoderApi, bufSizeBytes)) {
        return false;
    }
    {
        std::lock_guard<std::mutex> statsLock(statsMutex);
        frameBufferStats.allocatorName = frameBufferModePtr->getAllocatorName();
        frameBufferStats.groupLimitCount = frameBufferModePtr->getGroupLimitCount();
        frameBufferStats.externalAllocatedBytes = frameBufferModePtr->getExternalAllocatedBytes();
    }

    // 第 3 步 告诉解码器"准备好了"，它才会接着解
    MPP_CHECK(decoderApi->control(decoderCtx, MPP_DEC_SET_INFO_CHANGE_READY, nullptr), false);
    updateFrameBufferStats(nullptr);
    return true;
}

/**
 * @brief 更新内存统计
 * @param[in] outputFrame  刚取到的帧；nullptr = 只刷新组的数字
 * @return 无
 * @note 第 1 步 记下这一帧用的 buffer；第 2 步 读组的数字（纯内部没有组）；第 3 步 读 MPP 内部分配总量；第 4 步 加锁写进统计
 */
void MppVideoDecoder::updateFrameBufferStats(MppFrame outputFrame) {
    // 第 1 步 MppBuffer 是句柄（指针），同一块 buffer 每次拿到的句柄相同，放进 set 里自动去重
    if (outputFrame) {
        seenOutputBuffers.insert(mpp_frame_get_buffer(outputFrame));
    }

    // 第 2 步 组的数字：
    //   mpp_buffer_group_usage   组里所有 buffer 的大小加起来（字节）
    //   mpp_buffer_group_unused  内部组返回 上限 − 正在用的块数（还能再拿几块）；外部组返回真正空闲的块数
    //   纯内部配置没有组（getFrameGroup 是 nullptr），这几个数都是 0
    int groupBufferCount = 0;
    int groupUnusedCount = 0;
    size_t groupUsageBytes = 0;
    const MppBufferGroup frameGroup = frameBufferModePtr->getFrameGroup();
    if (frameGroup) {
        groupUsageBytes = mpp_buffer_group_usage(frameGroup);
        groupUnusedCount = static_cast<int>(mpp_buffer_group_unused(frameGroup));
    }

    // 第 3 步 mpp_buffer_total_now：整个进程里 MPP 内部组分配过的字节数（外部 commit 的不算，只有 INTERNAL 才
    //   inc_total；解码器自己的码流 buffer、信息表也在里面）。名字叫 now，实际只加不减，是 MPP 的 bug：
    //   mpp_buffer_impl.cpp put_buffer 第 290 行先把 buffer->info.size 清成 0，第 303 行 dec_total 才用它去减，减的是 0。
    //   所以这是"启动以来累计分配"，total_max 永远等于它，不再读（2026-12-10 实测：换几次文件涨到 434.7 MB，
    //   全系统 dma-buf 一直 86～88 MB，见 doc/1_四种内存配置.md 6.4）
    const RK_U32 mppInternalAllocatedSinceStartBytes = mpp_buffer_total_now();

    // 第 4 步 写进统计。组里有几块 = 总字节数 ÷ 每块字节数（MPP 没有直接给块数的接口）
    std::lock_guard<std::mutex> statsLock(statsMutex);
    if (frameGroup && frameBufferStats.frameBufferSizeBytes > 0) {
        groupBufferCount = static_cast<int>(groupUsageBytes / frameBufferStats.frameBufferSizeBytes);
    }
    frameBufferStats.groupBufferCount = groupBufferCount;
    frameBufferStats.groupUnusedCount = groupUnusedCount;
    frameBufferStats.groupUsageBytes = groupUsageBytes;
    frameBufferStats.distinctOutputBufferCount = static_cast<int>(seenOutputBuffers.size());
    frameBufferStats.mppInternalAllocatedSinceStartBytes = mppInternalAllocatedSinceStartBytes;
    if (outputFrame) {
        frameBufferStats.outputFrameCount++;
    }
}

/**
 * @brief 取统计副本
 * @return 统计
 * @note 加锁复制
 */
FrameBufferStats MppVideoDecoder::getFrameBufferStats() const {
    std::lock_guard<std::mutex> statsLock(statsMutex);
    return frameBufferStats;
}

/**
 * @brief 销毁解码器
 * @return 无
 * @note 第 1 步 释放配置；先 reset 再销毁 MppCtx：解码器不再拿着任何 buffer；
 *       第 2 步 releaseFrameBuffers：先放掉 buffer 组（外部组只是"登记"被删掉，fd 不会被关），
 *              再关掉外部分配的 dma-buf fd（MPP 已经不引用它们了）；
 *       第 3 步 销毁策略对象（设备 fd 在子类析构里关）。
 *       不靠成员的析构顺序，显式写出来，顺序一眼看得见
 */
MppVideoDecoder::~MppVideoDecoder() {
    if (decoderCfg) {
        mpp_dec_cfg_deinit(decoderCfg);
    }
    if (decoderCtx) {
        // reset：清掉解码器里的参考帧和还没取走的帧，帧槽对 buffer 的引用跟着放掉（mpi_dec_test.c 销毁前也先 reset）。
        //   不 reset 直接 mpp_destroy，中途切配置时还被当参考帧的 1 块 buffer 不会还回组
        //   （2026-12-10 上板：syslog 报 clear_slots_impl 断言、group deinit 时 1 块 ref_count 3 没放）
        decoderApi->reset(decoderCtx);
        mpp_destroy(decoderCtx);
    }
    if (frameBufferModePtr) {
        frameBufferModePtr->releaseFrameBuffers();
        frameBufferModePtr.reset();
    }
}
