#include <stdlib.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "config/nvr_config.h"
#include "pipeline/encoded_frame_queue.h"
#include "source/ffmpeg_frame_source.h"
#include "storage/mp4_file_writer.h"
#include "storage/segment_recorder.h"
#include "storage/record_index.h"
#include "tests/check.h"

int g_failedCheckCount = 0;
int g_passedCheckCount = 0;

static std::string g_testDirectory; // mkdtemp 建的临时目录，配置文件和“录像根目录”都放这里

static std::string writeConfigFile(const std::string &fileName, const std::string &content) {
    const std::string filePath = g_testDirectory + "/" + fileName;
    std::ofstream(filePath) << content;
    return filePath;
}

static std::string buildGoodConfigText() {
    return "# 正确的配置\n"
           "channel.0.url = rtsp://127.0.0.1:8554/live/ch0\n"
           "channel.0.detect = 1\n"
           "channel.1.url = rtsp://127.0.0.1:8554/live/ch1\n"
           "channel.2.url = rtsp://127.0.0.1:8554/live/ch2\n"
           "channel.3.url = rtsp://127.0.0.1:8554/live/ch3\n"
           "record.root = " +
           g_testDirectory +
           "/\n"
           "record.segment_seconds = 60\n"
           "record.min_free_mb = 1024\n"
           "detect.model = /userdata/n5/model/yolov5s-640-640.rknn\n"
           "detect.score_threshold = 0.25\n";
}

static void testGoodConfig() {
    printf("testGoodConfig\n");
    NvrConfig config;
    CHECK(loadNvrConfig(writeConfigFile("good.conf", buildGoodConfigText()), config));
    CHECK(config.channels.size() == 4);
    CHECK(config.channels[0].shouldDetect);
    CHECK(!config.channels[1].shouldDetect);
    CHECK(config.channels[3].rtspUrl == "rtsp://127.0.0.1:8554/live/ch3");
    CHECK(config.recordRootPath == g_testDirectory); // 结尾的 / 去掉了
    CHECK(config.recordDatabasePath == g_testDirectory + "/record_index.db");
    CHECK(config.eventDatabasePath == g_testDirectory + "/event_index.db");
    CHECK(config.storageQuota.minFreeBytes == 1024LL * 1024 * 1024);
    CHECK(config.storageQuota.maxTotalRecordingBytes == 0);
    CHECK(config.detectScoreThreshold > 0.249f && config.detectScoreThreshold < 0.251f);
    CHECK(config.mosaicFps == 30); // 默认值
}

static void testBadConfigs() {
    printf("testBadConfigs（下面的 E 日志是预期的）\n");
    NvrConfig config;
    std::string text = buildGoodConfigText();

    // 计划 M1 验收的 3 种：地址为空、两路都开检测、录像目录不存在
    std::string emptyUrlText = text;
    emptyUrlText.replace(emptyUrlText.find("rtsp://127.0.0.1:8554/live/ch1"), 30, "");
    CHECK(!loadNvrConfig(writeConfigFile("empty_url.conf", emptyUrlText), config));
    CHECK(!loadNvrConfig(writeConfigFile("two_detect.conf", text + "channel.2.detect = 1\n"), config));
    std::string missingRootText = text;
    missingRootText.replace(missingRootText.find(g_testDirectory + "/\n"), g_testDirectory.size() + 1, "/no/such/dir");
    CHECK(!loadNvrConfig(writeConfigFile("missing_root.conf", missingRootText), config));
    CHECK(loadNvrConfig(writeConfigFile("missing_root.conf", missingRootText), config, false)); // 不查目录时能过

    // 其他格式错误
    CHECK(!loadNvrConfig(writeConfigFile("unknown_key.conf", text + "record.segmnet_seconds = 30\n"), config));
    CHECK(!loadNvrConfig(writeConfigFile("bad_int.conf", text + "mosaic.fps = 30fps\n"), config));
    CHECK(!loadNvrConfig(writeConfigFile("out_of_range.conf", text + "mosaic.fps = 0\n"), config));
    CHECK(!loadNvrConfig(writeConfigFile("no_equal.conf", text + "mosaic.fps 30\n"), config));
    CHECK(!loadNvrConfig(writeConfigFile("duplicate.conf", text + "record.segment_seconds = 30\n"), config));
    std::string badFloatText = text;
    badFloatText.replace(badFloatText.find("= 0.25"), 6, "= 1.5");
    CHECK(!loadNvrConfig(writeConfigFile("bad_float.conf", badFloatText), config));
    badFloatText.replace(badFloatText.find("= 1.5"), 5, "= .5");
    CHECK(!loadNvrConfig(writeConfigFile("bad_float2.conf", badFloatText), config));
    CHECK(!loadNvrConfig(writeConfigFile("gap.conf", text + "channel.5.url = rtsp://x\n"), config));
    CHECK(!loadNvrConfig(g_testDirectory + "/no_such.conf", config));

    // 没有一路开检测时，detect.model 可以不写
    std::string noDetectText = text;
    noDetectText.replace(noDetectText.find("channel.0.detect = 1"), 20, "channel.0.detect = 0");
    noDetectText.replace(noDetectText.find("detect.model"), 12, "#detect.model");
    CHECK(loadNvrConfig(writeConfigFile("no_detect.conf", noDetectText), config));
    noDetectText.replace(noDetectText.find("channel.0.detect = 0"), 20, "channel.0.detect = 1");
    CHECK(!loadNvrConfig(writeConfigFile("detect_no_model.conf", noDetectText), config));
}

static QueuedEncodedFrame makeQueuedFrame(int64_t frameIndex, bool isKeyFrame) {
    auto framePtr = std::make_shared<EncodedFrame>();
    framePtr->frameIndex = frameIndex;
    framePtr->isKeyFrame = isKeyFrame;
    QueuedEncodedFrame queuedFrame;
    queuedFrame.framePtr = framePtr;
    return queuedFrame;
}

static void testEncodedFrameQueue() {
    printf("testEncodedFrameQueue（下面的 W 日志是预期的）\n");
    EncodedFrameQueue queue(2, "测试队列", false);
    // 容量 2：K0 P1 放进去，P2 满了开始丢，P3 接着丢，K4 时还满（没人取）也丢
    queue.push(makeQueuedFrame(0, true));
    queue.push(makeQueuedFrame(1, false));
    queue.push(makeQueuedFrame(2, false));
    QueuedEncodedFrame droppedWithStreamInfo = makeQueuedFrame(3, false);
    droppedWithStreamInfo.newStreamInfoPtr = std::make_shared<StreamInfo>();
    queue.push(droppedWithStreamInfo);
    queue.push(makeQueuedFrame(4, true));
    CHECK(queue.getDroppedFrameCount() == 3);
    QueuedEncodedFrame poppedFrame;
    CHECK(queue.pop(poppedFrame) == EncodedPopResult::Frame && poppedFrame.framePtr->frameIndex == 0);
    CHECK(queue.pop(poppedFrame) == EncodedPopResult::Frame && poppedFrame.framePtr->frameIndex == 1);
    // 空了，但还在丢的状态：P5 照丢，K6 放进去，标 isAfterGap，并且带上被丢掉的 P3 的流参数
    queue.push(makeQueuedFrame(5, false));
    queue.push(makeQueuedFrame(6, true));
    queue.push(makeQueuedFrame(7, false));
    CHECK(queue.getDroppedFrameCount() == 4);
    CHECK(queue.pop(poppedFrame) == EncodedPopResult::Frame && poppedFrame.framePtr->frameIndex == 6);
    CHECK(poppedFrame.isAfterGap);
    CHECK(poppedFrame.newStreamInfoPtr != nullptr);
    CHECK(queue.pop(poppedFrame) == EncodedPopResult::Frame && poppedFrame.framePtr->frameIndex == 7);
    CHECK(!poppedFrame.isAfterGap && poppedFrame.newStreamInfoPtr == nullptr);
    CHECK(queue.getMaxQueuedFrameCount() == 2);
    // closeInput：剩下的取完才 EndOfStream；之后 push 不进去
    queue.push(makeQueuedFrame(8, false));
    queue.closeInput();
    queue.push(makeQueuedFrame(9, false));
    CHECK(queue.pop(poppedFrame) == EncodedPopResult::Frame && poppedFrame.framePtr->frameIndex == 8);
    CHECK(queue.pop(poppedFrame) == EncodedPopResult::EndOfStream);
}

// 计划风险 11：4 路一起录时，最早的段可能是别的通道正在录的段，循环覆盖不能删它
static void testOldestRecordingSkipsUnfinished() {
    printf("testOldestRecordingSkipsUnfinished\n");
    RecordIndex recordIndex;
    CHECK(recordIndex.open(g_testDirectory + "/record_index.db"));
    const int64_t openRecordingId = recordIndex.insertRecordingStart(0, 1000, "/rec/ch0/a.mp4"); // ch0 正在录，最早
    const int64_t closedRecordingId = recordIndex.insertRecordingStart(1, 2000, "/rec/ch1/b.mp4");
    CHECK(recordIndex.finishRecording(closedRecordingId, 62000, 1234));
    RecordingEntry oldestEntry;
    CHECK(recordIndex.findOldestRecording(oldestEntry));
    CHECK(oldestEntry.recordingId == closedRecordingId);
    CHECK(oldestEntry.recordingId != openRecordingId);
    CHECK(recordIndex.deleteRecording(closedRecordingId));
    CHECK(!recordIndex.findOldestRecording(oldestEntry)); // 只剩正在录的：没有能删的
}

// 2026-11-29 板上实测加的：B 帧流的时间戳小幅倒退不能被当成“上游重启”，否则一帧一个段
static void testSegmentRecorderToleratesReorderedFrames() {
    printf("testSegmentRecorderToleratesReorderedFrames\n");
    FfmpegFrameSource source;
    if (!source.open("/Users/dev/Documents/AV/rk_test_data/aaa.264", 30)) {
        printf("  跳过：没有 aaa.264\n");
        return;
    }
    std::vector<EncodedFrame> frames;
    for (int frameIndex = 0; frameIndex < 90; ++frameIndex) {
        EncodedFrame frame;
        CHECK(source.receiveNextFrame(frame) == ReceiveResult::FrameReady);
        frames.push_back(std::move(frame));
    }
    const StreamInfo &streamInfo = source.getStreamInfo();
    SegmentRecorderConfig recorderConfig;
    recorderConfig.recordRootPath = g_testDirectory + "/reorder_rec";
    recorderConfig.channelIndex = 1;
    recorderConfig.segmentDurationSeconds = 60;
    SegmentRecorder recorder;
    CHECK(recorder.open(recorderConfig, buildVideoTrackParams(streamInfo, streamInfo.width, streamInfo.height)));
    // 第 10、11 帧时间戳对调：第 11 帧比第 10 帧早 1 帧（像 B 帧）
    std::swap(frames[10].extendedRtpTimestamp, frames[11].extendedRtpTimestamp);
    for (const EncodedFrame &frame : frames) {
        CHECK(recorder.writeFrame(frame));
    }
    CHECK(recorder.getReorderedDroppedCount() == 1);
    // 再把前 60 帧按原来的时间戳送一遍：倒退 3 秒 = 上游重启 → 第 0 帧（IDR）开新段
    for (int frameIndex = 0; frameIndex < 60; ++frameIndex) {
        CHECK(recorder.writeFrame(frames[frameIndex]));
    }
    CHECK(recorder.close());
    CHECK(recorder.getClosedSegmentCount() == 2);
    // 第二遍里第 10、11 帧还是对调的，又丢 1 帧
    CHECK(recorder.getReorderedDroppedCount() == 2);
    CHECK(recorder.getWrittenFrameCount() == 89 + 59);
}

int main() {
    char directoryTemplate[] = "/tmp/n5_mac_tests_XXXXXX";
    if (mkdtemp(directoryTemplate) == nullptr) {
        printf("mkdtemp 失败\n");
        return 1;
    }
    g_testDirectory = directoryTemplate;
    testGoodConfig();
    testBadConfigs();
    testEncodedFrameQueue();
    testOldestRecordingSkipsUnfinished();
    testSegmentRecorderToleratesReorderedFrames();
    printf("\n通过 %d 项，失败 %d 项\n", g_passedCheckCount, g_failedCheckCount);
    return g_failedCheckCount == 0 ? 0 : 1;
}
