#include "pipeline/stream_decode_stage.h"

#include "common/thread_name.h"

#include "common/annexb_utils.h"

#include <unistd.h> // usleep
#include <cstring>
#include <charconv>
#include <cstdlib>

#include <utility>

#include "common/log.h"

static const char *const kTag = "StreamDecode";
static constexpr int kFeedRetrySleepUs = 1000;   // 解码器输入满了，等 1 ms 再送
static constexpr int kEosDrainTimeoutMs = 2000;  // 送了 EOS 以后最多等 2 秒排空

// 同一帧画面给两处用（预览队列 + 检测槽），计划风险 4：MppFrame 不能被两个 unique_ptr 拥有，
// 所以再建一个 MppFrame 指向同一块 buffer。mpp_frame_set_buffer 会给 buffer 加引用
// （rk_code/external/mpp/mpp/base/mpp_frame.cpp 第 113～121 行，已核对），两个 MppFrame 都释放了 buffer 才回内存池
static MppFramePtr shareDecodedFrame(MppFrame decodedFrame) {
    MppFrame sharedFrame = nullptr;
    if (mpp_frame_init(&sharedFrame) != MPP_OK) {
        return MppFramePtr();
    }
    mpp_frame_set_width(sharedFrame, mpp_frame_get_width(decodedFrame));
    mpp_frame_set_height(sharedFrame, mpp_frame_get_height(decodedFrame));
    mpp_frame_set_hor_stride(sharedFrame, mpp_frame_get_hor_stride(decodedFrame));
    mpp_frame_set_ver_stride(sharedFrame, mpp_frame_get_ver_stride(decodedFrame));
    mpp_frame_set_fmt(sharedFrame, mpp_frame_get_fmt(decodedFrame));
    mpp_frame_set_pts(sharedFrame, mpp_frame_get_pts(decodedFrame));
    mpp_frame_set_buffer(sharedFrame, mpp_frame_get_buffer(decodedFrame));
    return MppFramePtr(sharedFrame);
}

StreamDecodeStage::~StreamDecodeStage() {
    join();
}

bool StreamDecodeStage::start(int requestedChannelIndex, EncodedFrameQueue &requestedInputQueue,
                              FrameQueue &requestedPreviewQueue, LatestFrameSlot *requestedDetectSlot) {
    if (decodeThread.joinable()) {
        LOGE(kTag, "start 只能调用一次");
        return false;
    }
    channelIndex = requestedChannelIndex;
    logName = "ch" + std::to_string(channelIndex);
    inputQueue = &requestedInputQueue;
    previewQueue = &requestedPreviewQueue;
    detectSlot = requestedDetectSlot;
    decodeThread = std::thread([this] { runDecodeLoop(); });
    return true;
}

void StreamDecodeStage::join() {
    if (decodeThread.joinable()) {
        decodeThread.join();
    }
}

void StreamDecodeStage::runDecodeLoop() {
    setCurrentThreadName(logName + "-decode");
    QueuedEncodedFrame queuedFrame;
    while (inputQueue->pop(queuedFrame) == EncodedPopResult::Frame) {
        // 第 1 步 （重新）连上的第一帧：按这次连接的编码格式准备解码器
        if (queuedFrame.newStreamInfoPtr) {
            clockRateHz = queuedFrame.newStreamInfoPtr->clockRateHz > 0 ? queuedFrame.newStreamInfoPtr->clockRateHz
                                                                         : 90000;
            if (!createDecoderIfNeeded(*queuedFrame.newStreamInfoPtr)) {
                break;
            }
            const StreamInfo &streamInfo = *queuedFrame.newStreamInfoPtr;
            parameterSetsAnnexB = buildAnnexBExtradata(ParameterSets{streamInfo.vps, streamInfo.sps, streamInfo.pps});
            isWaitingForKeyFrame = true;
        }
        // 第 2 步 前面少了帧（断线 / 队列满丢过）：参考帧没了，从关键帧重新开始，不然会花屏
        if (queuedFrame.isAfterGap) {
            isWaitingForKeyFrame = true;
        }
        if (!decoderPtr) {
            continue; // 还没收到过流参数（不会发生：接收线程连上后第一帧一定带 newStreamInfoPtr）
        }
        const EncodedFrame &frame = *queuedFrame.framePtr;
        bool shouldPrependParameterSets = false;
        if (isWaitingForKeyFrame) {
            if (!frame.isKeyFrame) {
                continue;
            }
            isWaitingForKeyFrame = false;
            shouldPrependParameterSets = !parameterSetsAnnexB.empty();
        }
        // 第 3 步 送进去、把能取的帧都取出来。pts 用码流时间（微秒），检测结果和 EventRecorder 按它对时间
        const int64_t ptsUs = frame.extendedRtpTimestamp * 1000000 / clockRateHz;
        const uint8_t *feedData = frame.annexBData.data();
        size_t feedSizeBytes = frame.annexBData.size();
        if (shouldPrependParameterSets) {
            // 帧里本来就带 SPS 也没关系：重复的参数集 MPP 照样接受
            keyFrameWithParameterSets.assign(parameterSetsAnnexB.begin(), parameterSetsAnnexB.end());
            keyFrameWithParameterSets.insert(keyFrameWithParameterSets.end(), frame.annexBData.begin(), frame.annexBData.end());
            feedData = keyFrameWithParameterSets.data();
            feedSizeBytes = keyFrameWithParameterSets.size();
        }
        if (!feedFrame(feedData, feedSizeBytes, false, ptsUs)) {
            break;
        }
    }

    // 第 4 步 输入结束：送 EOS，把解码器里剩下的帧取完，再告诉预览队列“不会再有了”
    if (decoderPtr && feedFrame(nullptr, 0, true, 0)) {
        const int64_t drainStartFrameCount = decodedFrameCount.load();
        for (int waitedMs = 0; waitedMs < kEosDrainTimeoutMs; waitedMs++) {
            MppFramePtr framePtr;
            const GetFrameResult getResult = decoderPtr->getFrame(framePtr);
            if (getResult == GetFrameResult::Error) {
                break;
            }
            if (getResult == GetFrameResult::None) {
                usleep(1000);
                continue;
            }
            if (mpp_frame_get_eos(framePtr.get())) {
                if (mpp_frame_get_buffer(framePtr.get())) {
                    deliverDecodedFrame(std::move(framePtr));
                }
                break;
            }
            deliverDecodedFrame(std::move(framePtr));
        }
        LOGI(kTag, "%s 排空：EOS 后又出了 %lld 帧", logName.c_str(),
             static_cast<long long>(decodedFrameCount.load() - drainStartFrameCount));
    }
    previewQueue->closeInput();
    LOGI(kTag, "%s 解码线程退出：解出 %lld 帧，预览丢最旧 %lld 帧，建过 %d 次解码器", logName.c_str(),
         static_cast<long long>(decodedFrameCount.load()), static_cast<long long>(previewDroppedFrameCount.load()),
         decoderCreateCount.load());
}

bool StreamDecodeStage::createDecoderIfNeeded(const StreamInfo &streamInfo) {
    // 同一种编码格式就接着用原来的解码器：分辨率变了 MPP 自己会报 info change，MppDecoder 里重配内存池
    if (decoderPtr && decoderCodec == streamInfo.codec) {
        return true;
    }
    if (decoderPtr) {
        LOGW(kTag, "%s 编码格式变了，换一个解码器（旧的留到退出时再销毁）", logName.c_str());
        retiredDecoderPtrs.push_back(std::move(decoderPtr));
    }
    auto newDecoderPtr = std::make_unique<MppDecoder>();
    const MppCodingType codingType = streamInfo.codec == VideoCodec::H265 ? MPP_VIDEO_CodingHEVC : MPP_VIDEO_CodingAVC;
    if (!newDecoderPtr->init(codingType, logName.c_str())) {
        return false;
    }
    decoderPtr = std::move(newDecoderPtr);
    decoderCodec = streamInfo.codec;
    decoderCreateCount++;
    LOGI(kTag, "%s 解码器：%s", logName.c_str(), streamInfo.codec == VideoCodec::H265 ? "H.265" : "H.264");
    return true;
}

bool StreamDecodeStage::feedFrame(const uint8_t *data, size_t sizeBytes, bool isEos, int64_t ptsUs) {
    while (true) {
        const FeedResult feedResult = decoderPtr->feed(data, sizeBytes, isEos, ptsUs);
        if (feedResult == FeedResult::Error) {
            LOGE(kTag, "%s 送码流失败", logName.c_str());
            return false;
        }
        // 送进去了也取一次：解码器输出队列不取，它很快就不收新的码流了
        if (!drainDecodedFrames()) {
            return false;
        }
        if (feedResult == FeedResult::Sent) {
            return true;
        }
        usleep(kFeedRetrySleepUs); // Full：等解码器腾出位置再送同一块
    }
}

bool StreamDecodeStage::drainDecodedFrames() {
    while (true) {
        MppFramePtr framePtr;
        const GetFrameResult getResult = decoderPtr->getFrame(framePtr);
        if (getResult == GetFrameResult::None) {
            return true;
        }
        if (getResult == GetFrameResult::Error) {
            LOGE(kTag, "%s 取帧失败", logName.c_str());
            return false;
        }
        MppFrame rawFrame = framePtr.get();
        const RK_U32 errorInfo = mpp_frame_get_errinfo(rawFrame);
        const RK_U32 discardFlag = mpp_frame_get_discard(rawFrame);
        if (errorInfo || discardFlag || !mpp_frame_get_buffer(rawFrame)) {
            continue; // 错误帧（丢帧后参考帧不全）或没有画面的空帧：不显示
        }
        deliverDecodedFrame(std::move(framePtr));
    }
}

void StreamDecodeStage::deliverDecodedFrame(MppFramePtr framePtr) {
    decodedFrameCount++;
    // M4 故障注入（默认关）：环境变量 N5_FAULT_LEAK_BYTES=N 时，每解出一帧多分配 N 字节、不释放
    static const long kFaultLeakBytes = [] {
        // 不用 strtol：工具链 glibc 2.38 的头文件在 C++20 下会把它绑到 __isoc23_strtol，板子（2.37）上跑不了
        const char *leakText = std::getenv("N5_FAULT_LEAK_BYTES");
        long leakBytes = 0;
        if (leakText) {
            std::from_chars(leakText, leakText + std::strlen(leakText), leakBytes);
        }
        return leakBytes;
    }();
    if (kFaultLeakBytes > 0) {
        auto *leakedBytes = new uint8_t[static_cast<size_t>(kFaultLeakBytes)];
        std::memset(leakedBytes, 0x5A, static_cast<size_t>(kFaultLeakBytes)); // 写一遍：不写的话页没真正分配，RSS 不涨
    }
    if (detectSlot) {
        MppFramePtr sharedFramePtr = shareDecodedFrame(framePtr.get());
        if (sharedFramePtr) {
            detectSlot->put(std::move(sharedFramePtr)); // 检测跟不上时槽里的旧帧被换掉（LatestSlot 记 droppedCount）
        }
    }
    if (previewQueue->pushDroppingOldest(std::move(framePtr))) {
        previewDroppedFrameCount++;
    }
}
