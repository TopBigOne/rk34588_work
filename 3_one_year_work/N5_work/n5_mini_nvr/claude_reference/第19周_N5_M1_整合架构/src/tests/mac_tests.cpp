#include <stdlib.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <string>

#include "config/nvr_config.h"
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

int main() {
    char directoryTemplate[] = "/tmp/n5_mac_tests_XXXXXX";
    if (mkdtemp(directoryTemplate) == nullptr) {
        printf("mkdtemp 失败\n");
        return 1;
    }
    g_testDirectory = directoryTemplate;
    testGoodConfig();
    testBadConfigs();
    printf("\n通过 %d 项，失败 %d 项\n", g_passedCheckCount, g_failedCheckCount);
    return g_failedCheckCount == 0 ? 0 : 1;
}
