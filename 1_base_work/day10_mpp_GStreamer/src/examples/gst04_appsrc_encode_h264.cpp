// gst04：用 appsrc 把自己生成的 NV12 图像送进 GStreamer，交给 mpph264enc 硬编码成 H.264 文件。
// appsrc 是 GStreamer 留给应用程序的"入口"：数据从哪来（摄像头、网络、自己画的）由我们决定，后面的编码、封装、写文件交给 GStreamer。
//
// 数据流：本程序画的 NV12 帧 → appsrc → mpph264enc（MPP 硬编）→ h264parse → filesink → .h264 文件
//
// 用法：day10_mpp_GStreamer gst04 [帧数] [输出 .h264 路径]

#include "examples/gst_examples.h"

#include "common/gst_pipeline_control.h"
#include "common/gst_ptr.h"

#include <gst/app/gstappsrc.h>
#include <gst/gst.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

const char* const kDefaultOutputPath = "/tmp/day10_gst/gst04_encoded_1280x720.h264";
constexpr int kDefaultFrameCount = 300;
constexpr int kFrameWidth = 1280;
constexpr int kFrameHeight = 720;
constexpr int kFps = 30;
// NV12 一帧的字节数：Y 平面 width × height + UV 平面 width × height / 2
constexpr size_t kNv12FrameSizeBytes = static_cast<size_t>(kFrameWidth) * kFrameHeight * 3 / 2;

/**
 * @brief 在一块紧凑排列（stride = width）的 NV12 内存里画一帧会移动的斜条纹
 * @param[in]  frameIndex  第几帧，从 0 开始；条纹位置随它移动，编码后能看出画面在动
 * @param[out] nv12Data    至少 kNv12FrameSizeBytes 字节的内存
 * @return 无
 * @note UV 全部填 128 表示"没有颜色"，所以画面是灰度的
 */
void drawMovingStripesNv12(int frameIndex, guint8* nv12Data) {
    guint8* yPlane = nv12Data;
    for (int rowIndex = 0; rowIndex < kFrameHeight; ++rowIndex) {
        for (int columnIndex = 0; columnIndex < kFrameWidth; ++columnIndex) {
            // 亮度沿对角线变化，每帧整体平移 4 个像素；& 0xFF 让数值在 0～255 之间循环
            yPlane[rowIndex * kFrameWidth + columnIndex] =
                    static_cast<guint8>((columnIndex + rowIndex + frameIndex * 4) & 0xFF);
        }
    }
    guint8* uvPlane = nv12Data + static_cast<size_t>(kFrameWidth) * kFrameHeight;
    std::memset(uvPlane, 128, static_cast<size_t>(kFrameWidth) * kFrameHeight / 2);
}

}  // namespace

/**
 * @brief 示例 4：用 appsrc 推 NV12 帧给 mpph264enc，编码成 H.264 文件
 * @param[in] argc 参数个数（含 argv[0]）
 * @param[in] argv argv[0] 是示例名，argv[1] 帧数（可选），argv[2] 输出路径（可选）
 * @return 0 = 编码完成；1 = 失败
 * @note 调用前 main 已经 gst_init。输出文件可以拉回 Mac，用 ffplay 播放，或用 ffprobe -show_frames 看每帧的类型（I / P）
 */
int runGst04AppsrcEncodeH264(int argc, char* argv[]) {
    const int frameCount = argc > 1 ? std::atoi(argv[1]) : kDefaultFrameCount;
    const std::string outputPath = argc > 2 ? argv[2] : kDefaultOutputPath;

    // 第 1 步 建 pipeline
    //   appsrc name=frameSource   起名字，后面找到它
    //     format=time             我们给 buffer 打的时间戳单位是时间（纳秒），而不是字节数
    //     block=true              appsrc 内部队列满了时，gst_app_src_push_buffer 会阻塞等待，而不是无限攒内存
    //     max-bytes=...           队列上限：攒 4 帧就满
    //   mpph264enc bps=4000000 gop=30   MPP 编码参数：目标码率 4 Mbps，每 30 帧一个 I 帧
    //   h264parse                 整理码流（补 SPS/PPS、按帧切分），filesink 写出来的就是标准的 Annex B .h264
    const std::string pipelineDescription =
            "appsrc name=frameSource format=time block=true max-bytes=" + std::to_string(kNv12FrameSizeBytes * 4) +
            " ! mpph264enc bps=4000000 gop=30 ! h264parse ! filesink location=" + outputPath;
    std::printf("pipeline：%s\n", pipelineDescription.c_str());

    GError* parseError = nullptr;
    GstElement* rawPipeline = gst_parse_launch(pipelineDescription.c_str(), &parseError);
    if (rawPipeline == nullptr) {
        std::fprintf(stderr, "建 pipeline 失败：%s\n", parseError ? parseError->message : "未知原因");
        g_clear_error(&parseError);
        return 1;
    }
    GstElementPtr pipelinePtr(GST_ELEMENT(gst_object_ref_sink(rawPipeline)));
    GstElementPtr frameSourcePtr(gst_bin_get_by_name(GST_BIN(pipelinePtr.get()), "frameSource"));

    // 第 2 步 告诉下游我们要送什么格式
    // appsrc 自己不知道数据是什么，要用 caps 声明：NV12、1280x720、30fps。
    // 编码器收到 caps 后才会配置 MPP（对应 gstmppenc.c 里设置 prep:width、prep:height、prep:format 的地方）。
    // gst_caps_new_simple(格式名, 字段名, 类型, 值, ..., nullptr)：每个字段要写明类型（G_TYPE_STRING、G_TYPE_INT……）
    GstCapsPtr frameCapsPtr(gst_caps_new_simple("video/x-raw",
                                                "format", G_TYPE_STRING, "NV12",
                                                "width", G_TYPE_INT, kFrameWidth,
                                                "height", G_TYPE_INT, kFrameHeight,
                                                "framerate", GST_TYPE_FRACTION, kFps, 1,
                                                nullptr));
    // gst_app_src_set_caps 不拿走 caps 的所有权（内部会自己 ref），所以 frameCapsPtr 照常自动释放
    gst_app_src_set_caps(GST_APP_SRC(frameSourcePtr.get()), frameCapsPtr.get());

    if (!changePipelineState(pipelinePtr.get(), GST_STATE_PLAYING)) {
        changePipelineState(pipelinePtr.get(), GST_STATE_NULL);
        return 1;
    }

    // 第 3 步 一帧一帧地推
    int pushedFrameCount = 0;
    for (int frameIndex = 0; frameIndex < frameCount; ++frameIndex) {
        // gst_buffer_new_allocate：分配一个装得下一帧的 GstBuffer。第 1 个参数 nullptr = 用默认内存分配器（普通 CPU 内存），
        // 第 3 个参数 nullptr = 默认对齐方式
        GstBuffer* frameBuffer = gst_buffer_new_allocate(nullptr, kNv12FrameSizeBytes, nullptr);

        // gst_buffer_map：拿到 buffer 内存的 CPU 地址（mapInfo.data）才能往里写；GST_MAP_WRITE 表示要写。用完必须 unmap
        GstMapInfo mapInfo;
        gst_buffer_map(frameBuffer, &mapInfo, GST_MAP_WRITE);
        drawMovingStripesNv12(frameIndex, mapInfo.data);
        gst_buffer_unmap(frameBuffer, &mapInfo);

        // 时间戳：第 frameIndex 帧在 frameIndex / fps 秒。单位是纳秒，GST_SECOND = 1 000 000 000。
        // gst_util_uint64_scale(a, b, c) = a × b / c，内部防止乘法溢出
        GST_BUFFER_PTS(frameBuffer) = gst_util_uint64_scale(frameIndex, GST_SECOND, kFps);
        GST_BUFFER_DURATION(frameBuffer) = gst_util_uint64_scale(1, GST_SECOND, kFps);

        // gst_app_src_push_buffer：把 buffer 交给 appsrc。它会拿走 buffer 的所有权（transfer full），我们之后不能再碰它，也不用 unref。
        // 返回 GST_FLOW_OK 以外的值，说明下游出错或 pipeline 正在停止，就不用再推了
        GstFlowReturn pushResult = gst_app_src_push_buffer(GST_APP_SRC(frameSourcePtr.get()), frameBuffer);
        if (pushResult != GST_FLOW_OK) {
            std::fprintf(stderr, "第 %d 帧推送失败：%s\n", frameIndex, gst_flow_get_name(pushResult));
            break;
        }
        ++pushedFrameCount;
    }

    // 第 4 步 告诉 pipeline 没有更多数据了
    // gst_app_src_end_of_stream：appsrc 往下游发 EOS。编码器收到 EOS 后把内部还没输出的帧全部编完吐出来
    // （相当于 MPP 编码时最后一帧带 EOS 标志），filesink 写完后，bus 上才会出现 EOS 消息
    gst_app_src_end_of_stream(GST_APP_SRC(frameSourcePtr.get()));
    const bool isFinishedNormally = waitForEndOfStreamOrError(pipelinePtr.get());

    changePipelineState(pipelinePtr.get(), GST_STATE_NULL);
    std::printf("%s：推了 %d 帧，输出 %s\n", isFinishedNormally ? "编码完成" : "编码出错", pushedFrameCount,
                outputPath.c_str());
    return isFinishedNormally ? 0 : 1;
}
