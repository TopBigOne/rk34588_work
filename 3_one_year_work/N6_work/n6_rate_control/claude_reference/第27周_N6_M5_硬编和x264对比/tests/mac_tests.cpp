// Mac 上测不依赖 MPP 的部分：参数解析、按 stride 读 NV12、循环读、CSV、汇总
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "app/experiment_args.h"
#include "app/run_x264_encode.h"
#include "common/file_ptr.h"
#include "sink/frame_stats_writer.h"
#include "sink/run_summary_writer.h"
#include "source/yuv_file_reader.h"

static int g_failedCheckCount = 0;
static int g_passedCheckCount = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (condition) {                                                                                               \
            g_passedCheckCount++;                                                                                      \
        } else {                                                                                                       \
            g_failedCheckCount++;                                                                                      \
            printf("[FAIL] %s:%d  %s\n", __FILE__, __LINE__, #condition);                                              \
        }                                                                                                              \
    } while (0)

static bool parseArgList(std::vector<std::string> argList, ExperimentConfig &config, std::string &errorMessage) {
    std::vector<char *> argv;
    for (std::string &arg : argList) {
        argv.push_back(arg.data());
    }
    return parseExperimentArgs(static_cast<int>(argv.size()), argv.data(), config, errorMessage);
}

static void testParseArgs() {
    ExperimentConfig config;
    std::string errorMessage;
    CHECK(parseArgList({"n6", "encode", "--input", "a.nv12", "--output", "a.h264", "--rc", "fixqp", "--qp", "32",
                        "--gop", "120", "--loop", "3", "--bps", "2000000", "--name", "run1"},
                       config, errorMessage));
    CHECK(config.command == ExperimentCommand::MppEncode);
    CHECK(config.rcMode == RateControlMode::FixQp);
    CHECK(config.fixedQp == 32);
    CHECK(config.gopFrameCount == 120);
    CHECK(config.loopCount == 3);
    CHECK(config.targetBps == 2000000);
    CHECK(config.runName == "run1");

    ExperimentConfig badConfig;
    CHECK(!parseArgList({"n6", "encode", "--input", "a", "--output", "b", "--bps", "4M"}, badConfig, errorMessage));
    CHECK(!parseArgList({"n6", "encode", "--input", "a", "--output", "b", "--rc", "cvbr"}, badConfig, errorMessage));
    ExperimentConfig noInputConfig;
    CHECK(!parseArgList({"n6", "encode", "--output", "b"}, noInputConfig, errorMessage)); // 缺 --input
    CHECK(!parseArgList({"n6", "encode", "--input", "a", "--output", "b", "--rc", "fixqp", "--qp", "60"}, badConfig,
                        errorMessage));
    CHECK(!parseArgList({"n6", "encode", "--input", "a", "--output", "b", "--gop"}, badConfig, errorMessage));

    ExperimentConfig smartGopConfig;
    CHECK(parseArgList({"n6", "encode", "--input", "a", "--output", "b", "--smart-gop", "--gop", "300", "--vi-len", "30"},
                       smartGopConfig, errorMessage));
    CHECK(smartGopConfig.isSmartGopEnabled && smartGopConfig.gopFrameCount == 300 &&
          smartGopConfig.virtualIntraIntervalFrameCount == 30);
    ExperimentConfig badSmartGopConfig;
    CHECK(!parseArgList({"n6", "encode", "--input", "a", "--output", "b", "--smart-gop", "--gop", "30", "--vi-len", "30"},
                        badSmartGopConfig, errorMessage));

    ExperimentConfig x264Config;
    CHECK(parseArgList({"n6", "x264", "--input", "a", "--output", "b", "--preset", "medium", "--threads", "4"},
                       x264Config, errorMessage));
    CHECK(x264Config.command == ExperimentCommand::X264Encode && x264Config.presetName == "medium" &&
          x264Config.threadCount == 4);
    ExperimentConfig badX264Config;
    CHECK(!parseArgList({"n6", "x264", "--input", "a", "--output", "b", "--rc", "avbr"}, badX264Config, errorMessage));
    ExperimentConfig x264FaultConfig;
    CHECK(!parseArgList({"n6", "x264", "--input", "a", "--output", "b", "--fault", "bps-kbps"}, x264FaultConfig,
                        errorMessage));
    ExperimentConfig faultConfig;
    CHECK(parseArgList({"n6", "encode", "--input", "a", "--output", "b", "--fault", "rc-number-2"}, faultConfig,
                       errorMessage));
    CHECK(faultConfig.faultName == "rc-number-2");
    ExperimentConfig badFaultConfig;
    CHECK(!parseArgList({"n6", "encode", "--input", "a", "--output", "b", "--fault", "xxx"}, badFaultConfig,
                        errorMessage));
    ExperimentConfig readOnlyConfig;
    CHECK(parseArgList({"n6", "readonly", "--input", "a"}, readOnlyConfig, errorMessage)); // 不要 --output
    CHECK(readOnlyConfig.command == ExperimentCommand::ReadOnlyBaseline);

    ExperimentConfig captureConfig;
    CHECK(parseArgList({"n6", "capture", "--output", "x.nv12", "--frames", "10"}, captureConfig, errorMessage));
    CHECK(captureConfig.captureFrameCount == 10);
    CHECK(captureConfig.maxFrameCount == 0);
}

// 4×4 的 NV12：Y 16 字节，UV 8 字节；每帧第 1 个字节写帧号，其余按位置编号
static void writeTestNv12(const char *path, int frameCount) {
    FilePtr filePtr(fopen(path, "wb"));
    for (int frameIndex = 0; frameIndex < frameCount; ++frameIndex) {
        uint8_t frame[24];
        for (int byteIndex = 0; byteIndex < 24; ++byteIndex) {
            frame[byteIndex] = static_cast<uint8_t>(byteIndex + 1);
        }
        frame[0] = static_cast<uint8_t>(100 + frameIndex);
        fwrite(frame, 1, sizeof(frame), filePtr.get());
    }
}

static void testYuvReaderStrideAndLoop(const std::string &tempDir) {
    const std::string path = tempDir + "/small.nv12";
    writeTestNv12(path.c_str(), 2);

    YuvFileReader yuvReader;
    CHECK(yuvReader.open(path.c_str(), 4, 4, 2));
    CHECK(yuvReader.getFrameCountPerLoop() == 2);

    // 目标 stride 8×6：Y 在前 8×6=48 字节里，每行前 4 字节有效；UV 从第 48 字节开始
    const int horStride = 8;
    const int verStride = 6;
    std::vector<uint8_t> destination(horStride * verStride * 3 / 2, 0xEE);
    bool isEndOfInput = false;
    CHECK(yuvReader.readNextFrame(destination.data(), horStride, verStride, isEndOfInput));
    CHECK(!isEndOfInput);
    CHECK(destination[0] == 100);                  // 第 0 帧
    CHECK(destination[1] == 2 && destination[3] == 4);
    CHECK(destination[4] == 0xEE);                 // 行尾填充不动
    CHECK(destination[8] == 5);                    // Y 第 1 行从 horStride 开始
    CHECK(destination[3 * 8 + 3] == 16);           // Y 最后一个
    CHECK(destination[4 * 8] == 0xEE);             // Y 第 4、5 行（verStride 多出来的）不动
    CHECK(destination[48] == 17);                  // UV 第 0 行在 horStride × verStride
    CHECK(destination[48 + 8] == 21);              // UV 第 1 行
    CHECK(destination[48 + 8 + 3] == 24);

    // 第 1 帧，然后循环回第 0 帧，再第 1 帧，然后结束：一共 4 帧
    CHECK(yuvReader.readNextFrame(destination.data(), horStride, verStride, isEndOfInput) && !isEndOfInput);
    CHECK(destination[0] == 101);
    CHECK(yuvReader.readNextFrame(destination.data(), horStride, verStride, isEndOfInput) && !isEndOfInput);
    CHECK(destination[0] == 100);
    std::vector<uint8_t> packedFrame;
    CHECK(yuvReader.readNextPackedFrame(packedFrame, isEndOfInput) && !isEndOfInput);
    CHECK(packedFrame.size() == 24 && packedFrame[0] == 101 && packedFrame[23] == 24);
    CHECK(yuvReader.readNextFrame(destination.data(), horStride, verStride, isEndOfInput));
    CHECK(isEndOfInput);
    CHECK(yuvReader.getReadFrameCount() == 4);

    // stride 比宽小要报错
    YuvFileReader strideReader;
    CHECK(strideReader.open(path.c_str(), 4, 4, 1));
    CHECK(!strideReader.readNextFrame(destination.data(), 2, 4, isEndOfInput));

    // 文件大小不是整数帧（宽高写错）要报错
    YuvFileReader wrongSizeReader;
    CHECK(!wrongSizeReader.open(path.c_str(), 6, 4, 1));
    CHECK(!wrongSizeReader.open((tempDir + "/not_exist.nv12").c_str(), 4, 4, 1));
}

static std::string readWholeFile(const std::string &path) {
    std::ifstream fileStream(path);
    return std::string((std::istreambuf_iterator<char>(fileStream)), std::istreambuf_iterator<char>());
}

static void testCsvWriters(const std::string &tempDir) {
    const std::string statsPath = tempDir + "/stats.csv";
    {
        FrameStatsWriter statsWriter;
        CHECK(statsWriter.open(statsPath.c_str()));
        FrameStat frameStat;
        frameStat.frameIndex = 7;
        frameStat.sizeBytes = 12345;
        frameStat.isKeyFrame = true;
        frameStat.averageQp = 31;
        frameStat.encodeDurationUs = 4567;
        frameStat.isUsingLongTermRef = true;
        CHECK(statsWriter.writeFrameStat(frameStat));
    }
    CHECK(readWholeFile(statsPath) ==
          "frameIndex,sizeBytes,isKeyFrame,averageQp,encodeDurationUs,isUsingLongTermRef\n7,12345,1,31,4567,1\n");

    const std::string summaryPath = tempDir + "/summary.csv";
    RunSummary summary;
    summary.runName = "a";
    summary.frameCount = 300;
    summary.wallSeconds = 2;
    summary.cpuSeconds = 1;
    CHECK(appendRunSummary(summaryPath.c_str(), summary));
    summary.runName = "b";
    CHECK(appendRunSummary(summaryPath.c_str(), summary));
    const std::string summaryText = readWholeFile(summaryPath);
    int lineCount = 0;
    for (char character : summaryText) {
        lineCount += character == '\n' ? 1 : 0;
    }
    CHECK(lineCount == 3); // 表头只写一次
    CHECK(summaryText.find("\na,") != std::string::npos && summaryText.find("\nb,") != std::string::npos);
    CHECK(summaryText.find(",50.0,") != std::string::npos); // cpuPercent = 1 / 2
}

// 生成 320×240、60 帧、画面在动的 NV12（Y 是移动的斜条纹，UV 是灰）
static void writeMovingNv12(const char *path, int width, int height, int frameCount) {
    FilePtr filePtr(fopen(path, "wb"));
    std::vector<uint8_t> frame(static_cast<size_t>(width) * height * 3 / 2, 128);
    for (int frameIndex = 0; frameIndex < frameCount; ++frameIndex) {
        for (int row = 0; row < height; ++row) {
            for (int column = 0; column < width; ++column) {
                frame[static_cast<size_t>(row) * width + column] =
                    static_cast<uint8_t>(((column + row + frameIndex * 4) / 8 % 2) ? 220 : 30);
            }
        }
        fwrite(frame.data(), 1, frame.size(), filePtr.get());
    }
}

// x264 的流程（send_frame / receive_packet / 冲刷 / CSV / 汇总）用 Mac 的 h264_videotoolbox 走一遍
static void testSoftwareEncodePipeline(const std::string &tempDir) {
    const std::string inputPath = tempDir + "/moving_320x240.nv12";
    writeMovingNv12(inputPath.c_str(), 320, 240, 60);

    ExperimentConfig config;
    config.command = ExperimentCommand::X264Encode;
    config.x264CodecName = "h264_videotoolbox";
    config.inputPath = inputPath;
    config.outputPath = tempDir + "/vt.h264";
    config.statsPath = tempDir + "/vt.csv";
    config.summaryPath = tempDir + "/m5_summary.csv";
    config.runName = "vt_test";
    config.width = 320;
    config.height = 240;
    config.loopCount = 2;
    config.targetBps = 500 * 1000;
    config.gopFrameCount = 30;
    CHECK(runX264Encode(config) == 0);
    CHECK(std::filesystem::file_size(config.outputPath) > 1000);
    const std::string statsText = readWholeFile(config.statsPath);
    int statsLineCount = 0;
    for (char character : statsText) {
        statsLineCount += character == '\n' ? 1 : 0;
    }
    CHECK(statsLineCount == 1 + 120); // 表头 + 60 帧 × 2 遍
    CHECK(statsText.find("\n0,") != std::string::npos);

    ExperimentConfig readOnlyConfig = config;
    readOnlyConfig.command = ExperimentCommand::ReadOnlyBaseline;
    readOnlyConfig.runName = "readonly_test";
    CHECK(runReadOnlyBaseline(readOnlyConfig) == 0);
    const std::string summaryText = readWholeFile(config.summaryPath);
    CHECK(summaryText.find("\nvt_test,x264,moving_320x240.nv12,h264,cbr,500000,30,-1,2,30,120,") != std::string::npos);
    CHECK(summaryText.find("\nreadonly_test,none,") != std::string::npos);
    CHECK(summaryText.find(",preset\n") != std::string::npos);

    // 找不到编码器要返回失败，不能崩
    ExperimentConfig missingCodecConfig = config;
    missingCodecConfig.x264CodecName = "no_such_encoder";
    missingCodecConfig.summaryPath.clear();
    CHECK(runX264Encode(missingCodecConfig) == 1);
    printf("x264 流程测试的输出：%s\n", config.outputPath.c_str());
}

int main() {
    const std::string tempDir = std::filesystem::temp_directory_path().string() + "/n6_mac_tests";
    std::filesystem::remove_all(tempDir);
    std::filesystem::create_directories(tempDir);

    testParseArgs();
    testYuvReaderStrideAndLoop(tempDir);
    testCsvWriters(tempDir);
    testSoftwareEncodePipeline(tempDir);

    printf("通过 %d 项，失败 %d 项\n", g_passedCheckCount, g_failedCheckCount);
    return g_failedCheckCount == 0 ? 0 : 1;
}
