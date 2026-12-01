// day10_mpp_GStreamer：4 个 GStreamer 示例的统一入口。
// 第一个参数选示例，后面的参数原样交给这个示例：
//   day10_mpp_GStreamer gst01 [mp4 路径]                              一行字符串建 pipeline，MPP 硬解
//   day10_mpp_GStreamer gst02 [mp4 路径]                              手动建 pipeline，看动态 pad 和每帧 buffer
//   day10_mpp_GStreamer gst03 [mp4 路径] [帧数] [输出 .yuv 路径]       appsink 取出解码帧存成 NV12
//   day10_mpp_GStreamer gst04 [帧数] [输出 .h264 路径]                 appsrc 推 NV12 给 mpph264enc 编码
//   day10_mpp_GStreamer all                                           用默认参数依次跑 gst01～gst04

#include "examples/gst_examples.h"

#include <gst/gst.h>

#include <cstdio>
#include <cstring>

namespace {

/**
 * @brief 一个示例：子命令名、入口函数、一句话说明
 */
struct ExampleEntry {
    const char* commandName;
    int (*runExample)(int argc, char* argv[]);
    const char* summary;
};

// 子命令表：新增示例时在这里加一行
const ExampleEntry kExampleEntries[] = {
        {"gst01", runGst01ParseLaunchDecode, "一行字符串建 pipeline（gst_parse_launch），MPP 硬解，bus 等结束"},
        {"gst02", runGst02BuildPipelineByHand, "手动建元素、连接，处理 qtdemux 的动态 pad，用 pad probe 看每帧 buffer"},
        {"gst03", runGst03AppsinkSaveNv12, "appsink 把 mppvideodec 的输出拿到自己代码里，写成 NV12 .yuv"},
        {"gst04", runGst04AppsrcEncodeH264, "appsrc 把自己画的 NV12 帧交给 mpph264enc，编码成 .h264"},
};

/**
 * @brief 打印用法和所有示例
 * @param[in] programName 程序名（argv[0]）
 * @return 无
 * @note 参数不对时调用
 */
void printUsage(const char* programName) {
    std::printf("用法：%s <示例> [示例参数...]\n\n示例：\n", programName);
    for (const ExampleEntry& exampleEntry : kExampleEntries) {
        std::printf("  %-6s %s\n", exampleEntry.commandName, exampleEntry.summary);
    }
    std::printf("  %-6s 用默认参数依次跑上面全部示例\n", "all");
}

/**
 * @brief 用默认参数依次跑全部示例，遇到失败继续跑下一个
 * @return 0 = 全部成功；1 = 至少一个失败
 * @note 每个示例只收到 argv[0]（示例名），所以都用各自的默认参数
 */
int runAllExamplesWithDefaults() {
    int failedExampleCount = 0;
    for (const ExampleEntry& exampleEntry : kExampleEntries) {
        std::printf("\n========== %s：%s ==========\n", exampleEntry.commandName, exampleEntry.summary);
        // 示例函数的 argv 类型是 char*（和 main 一致），这里只传示例名，复制一份可写的
        char exampleName[16];
        std::snprintf(exampleName, sizeof(exampleName), "%s", exampleEntry.commandName);
        char* exampleArgv[] = {exampleName, nullptr};
        if (exampleEntry.runExample(1, exampleArgv) != 0) {
            ++failedExampleCount;
        }
    }
    std::printf("\n全部跑完：%d 个失败\n", failedExampleCount);
    return failedExampleCount == 0 ? 0 : 1;
}

}  // namespace

/**
 * @brief 程序入口：初始化 GStreamer，按第一个参数选择示例运行
 * @param[in] argc 参数个数
 * @param[in] argv argv[1] 是示例名（gst01～gst04 或 all），argv[2] 起交给示例
 * @return 示例的返回值；参数不对时返回 1
 * @note gst_init 只在这里调一次，4 个示例都不再调
 */
int main(int argc, char* argv[]) {
    // 第 1 步 初始化 GStreamer
    // gst_init：初始化库、扫描插件目录（第一次运行会生成插件缓存，稍慢）。
    // 传 &argc、&argv 是为了让它吃掉 --gst-debug 这类 GStreamer 自己的命令行参数，并把 argc、argv 改成剩下的部分
    gst_init(&argc, &argv);

    if (argc < 2) {
        printUsage(argv[0]);
        return 1;
    }

    // 第 2 步 选示例
    const char* requestedCommandName = argv[1];
    if (std::strcmp(requestedCommandName, "all") == 0) {
        return runAllExamplesWithDefaults();
    }
    for (const ExampleEntry& exampleEntry : kExampleEntries) {
        if (std::strcmp(requestedCommandName, exampleEntry.commandName) == 0) {
            // 第 3 步 运行示例：argc - 1、argv + 1 去掉程序名，示例看到的 argv[0] 就是示例名，argv[1] 起是它自己的参数
            return exampleEntry.runExample(argc - 1, argv + 1);
        }
    }

    std::fprintf(stderr, "不认识的示例：%s\n\n", requestedCommandName);
    printUsage(argv[0]);
    return 1;
}
