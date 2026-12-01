// gst01：最短的 GStreamer 程序。
// 用一行字符串描述 pipeline（和 gst-launch-1.0 的写法完全一样），交给 gst_parse_launch 建好，
// 切到 PLAYING 跑起来，在 bus 上等结束，最后切回 NULL 释放资源。
//
// 数据流：mp4 文件 → qtdemux（解封装）→ h264parse（整理码流）→ mppvideodec（MPP 硬解）→ fakesink（丢弃）
//
// 用法：day10_mpp_GStreamer gst01 [mp4 路径]

#include "examples/gst_examples.h"

#include "common/gst_pipeline_control.h"
#include "common/gst_ptr.h"

#include <gst/gst.h>

#include <chrono>
#include <cstdio>
#include <string>

namespace {

const char* const kDefaultMediaPath = "/userdata/day8_media/yequ_640x480.mp4";

/**
 * @brief 拼出解码 pipeline 的描述字符串
 * @param[in] mediaPath mp4 文件在板子上的路径
 * @return gst-launch 语法的字符串，可以直接交给 gst_parse_launch
 * @note fakesink 的 sync=false：不按时间戳等待，能解多快就解多快，测的是解码速度而不是播放速度
 */
std::string buildDecodePipelineDescription(const std::string& mediaPath) {
    return "filesrc location=" + mediaPath +
           " ! qtdemux ! h264parse ! mppvideodec name=decoder ! fakesink sync=false";
}

}  // namespace

/**
 * @brief 示例 1：用 gst_parse_launch 建一条 MPP 硬解 pipeline 并跑完
 * @param[in] argc 参数个数（含 argv[0]）
 * @param[in] argv argv[0] 是示例名，argv[1] 可选，mp4 路径；不给就用 kDefaultMediaPath
 * @return 0 = 解码完成；1 = 建 pipeline 失败或运行出错
 * @note 调用前 main 已经 gst_init。mppvideodec 运行时由板子插件目录里的 libgstrockchipmpp.so 提供，程序本身不链接 MPP
 */
int runGst01ParseLaunchDecode(int argc, char* argv[]) {
    // 第 1 步 准备 pipeline 描述（gst_init 已经在 main 里做过）
    const std::string mediaPath = argc > 1 ? argv[1] : kDefaultMediaPath;
    const std::string pipelineDescription = buildDecodePipelineDescription(mediaPath);
    std::printf("pipeline：%s\n", pipelineDescription.c_str());

    // 第 2 步 用一行字符串建 pipeline
    // gst_parse_launch：按 gst-launch 语法解析字符串，创建每个元素、设置属性、把它们连起来，
    // 返回一个装着所有元素的 pipeline。失败时返回 nullptr，并把原因写进 parseError（例如"没有 mppvideodec 这个元素"）
    GError* parseError = nullptr;
    GstElement* rawPipeline = gst_parse_launch(pipelineDescription.c_str(), &parseError);
    if (rawPipeline == nullptr) {
        std::fprintf(stderr, "建 pipeline 失败：%s\n", parseError ? parseError->message : "未知原因");
        g_clear_error(&parseError);
        return 1;
    }
    // gst_parse_launch 返回的是"浮动引用"（floating reference）：表示"还没有人认领"。
    // gst_object_ref_sink 把它变成我们持有的正常引用，之后由 pipelinePtr 负责 unref
    GstElementPtr pipelinePtr(GST_ELEMENT(gst_object_ref_sink(rawPipeline)));

    // 第 3 步 跑起来，等结束
    // 状态机：NULL（什么都没分配）→ READY（打开设备、文件）→ PAUSED（数据流到 sink 前停住，预先缓冲一帧）→ PLAYING（数据流动）
    // 直接要求切到 PLAYING，pipeline 会自己依次走完中间状态
    const auto startTime = std::chrono::steady_clock::now();
    if (!changePipelineState(pipelinePtr.get(), GST_STATE_PLAYING)) {
        changePipelineState(pipelinePtr.get(), GST_STATE_NULL);
        return 1;
    }
    const bool isFinishedNormally = waitForEndOfStreamOrError(pipelinePtr.get());
    const auto elapsedMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startTime).count();

    // 第 4 步 停下来，释放资源
    // 切到 NULL：每个元素关文件、释放 buffer；mppvideodec 在这一步调用 mpp_destroy（gstmppdec.c 的 stop 回调）。
    // pipeline 必须先切到 NULL 再 unref，否则 GStreamer 会打印警告
    changePipelineState(pipelinePtr.get(), GST_STATE_NULL);

    std::printf("%s，耗时 %lld ms\n", isFinishedNormally ? "解码完成" : "解码出错", static_cast<long long>(elapsedMs));
    return isFinishedNormally ? 0 : 1;
}
