// gst03：用 appsink 把 mppvideodec 解出来的图像拿到自己的代码里，写成 NV12 的 .yuv 文件。
// appsink 是 GStreamer 留给应用程序的"出口"：pipeline 前面的事交给 GStreamer，最后的数据由我们自己处理
// （送进 AI 推理、自己画到屏幕、写文件……）。
//
// 数据流：mp4 → qtdemux → h264parse → mppvideodec → appsink → 本程序 → .yuv 文件
//
// 用法：day10_mpp_GStreamer gst03 [mp4 路径] [最多保存几帧] [输出 .yuv 路径]

#include "examples/gst_examples.h"

#include "common/gst_pipeline_control.h"
#include "common/gst_ptr.h"

#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/video/video.h>

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

namespace {

const char* const kDefaultMediaPath = "/userdata/day8_media/yequ_640x480.mp4";
const char* const kDefaultOutputPath = "/tmp/day10_gst/gst03_decoded_nv12.yuv";
constexpr int kDefaultMaxSavedFrameCount = 30;

/**
 * @brief 关闭 FILE* 的删除器
 * @note 给 FilePtr 用，离开作用域自动 fclose
 */
struct FileCloser {
    /**
     * @brief 关闭文件
     * @param[in] file 文件指针
     * @return 无
     * @note 由 unique_ptr 自动调用
     */
    void operator()(FILE* file) const { std::fclose(file); }
};
using FilePtr = std::unique_ptr<FILE, FileCloser>;

/**
 * @brief 把一帧 NV12 图像按"紧凑排列"（每行正好 width 字节，没有对齐填充）写进文件
 * @param[in] videoFrame 已经 gst_video_frame_map 过的帧，里面有每个平面的地址和 stride
 * @param[in] outputFile 打开的输出文件
 * @return true = 写成功；false = 写文件失败
 * @note NV12 有 2 个平面：平面 0 是 Y（height 行），平面 1 是 UV 交错（height / 2 行）；两个平面每行都是 width 字节。
 *       解码器输出的每行通常带对齐填充（stride ≥ width），直接整块写出去会多出垃圾数据，所以要逐行拷有效部分
 */
bool writeNv12FrameWithoutPadding(const GstVideoFrame& videoFrame, FILE* outputFile) {
    // GST_VIDEO_FRAME_WIDTH：图像宽度（像素）。NV12 的 Y 每像素 1 字节、UV 每 2 像素共用 2 字节，所以每行都是 width 字节
    const int rowSizeBytes = GST_VIDEO_FRAME_WIDTH(&videoFrame);
    for (int planeIndex = 0; planeIndex < 2; ++planeIndex) {
        // GST_VIDEO_FRAME_PLANE_DATA：这个平面第一个字节在 CPU 上的地址
        // GST_VIDEO_FRAME_PLANE_STRIDE：相邻两行开头之间隔多少字节（= 宽度 + 对齐填充），对应 MPP 的 hor_stride
        // GST_VIDEO_FRAME_COMP_HEIGHT(帧, 分量)：这个分量有几行。NV12 里分量 0（Y）在平面 0，分量 1（U）在平面 1，
        //   所以这里分量序号正好等于平面序号；Y 是 height 行，UV 是 height / 2 行
        const auto* planeStart = static_cast<const guint8*>(GST_VIDEO_FRAME_PLANE_DATA(&videoFrame, planeIndex));
        const int strideBytes = GST_VIDEO_FRAME_PLANE_STRIDE(&videoFrame, planeIndex);
        const int rowCount = GST_VIDEO_FRAME_COMP_HEIGHT(&videoFrame, planeIndex);
        for (int rowIndex = 0; rowIndex < rowCount; ++rowIndex) {
            const guint8* rowStart = planeStart + static_cast<size_t>(rowIndex) * strideBytes;
            if (std::fwrite(rowStart, 1, rowSizeBytes, outputFile) != static_cast<size_t>(rowSizeBytes)) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace

/**
 * @brief 示例 3：MPP 硬解 mp4，用 appsink 取出前若干帧写成 NV12 文件
 * @param[in] argc 参数个数（含 argv[0]）
 * @param[in] argv argv[0] 是示例名，argv[1] mp4 路径（可选），argv[2] 最多保存几帧（可选），argv[3] 输出路径（可选）
 * @return 0 = 成功；1 = 失败
 * @note 调用前 main 已经 gst_init。输出文件可以拉回 Mac，用 ffplay -f rawvideo -pixel_format nv12 -video_size 宽x高 文件名 播放检查
 */
int runGst03AppsinkSaveNv12(int argc, char* argv[]) {
    const std::string mediaPath = argc > 1 ? argv[1] : kDefaultMediaPath;
    const int maxSavedFrameCount = argc > 2 ? std::atoi(argv[2]) : kDefaultMaxSavedFrameCount;
    const std::string outputPath = argc > 3 ? argv[3] : kDefaultOutputPath;

    // 第 1 步 建 pipeline。appsink 的几个属性：
    //   name=frameSink       起个名字，后面用 gst_bin_get_by_name 找到它
    //   sync=false           不按时间戳等待，解出来就交给我们
    //   max-buffers=4        appsink 里最多攒 4 帧没被取走；攒满后上游会停下来等（drop=false 时），
    //                        这样 MPP 的输出 buffer 不会被我们占光。对应 MPP 解码器输出 buffer 池的大小有限
    //   drop=false           攒满时让上游等，而不是丢帧
    // appsink 前面的 video/x-raw,format=NV12 是 caps 过滤：要求 mppvideodec 输出 NV12
    const std::string pipelineDescription =
            "filesrc location=" + mediaPath +
            " ! qtdemux ! h264parse ! mppvideodec ! video/x-raw,format=NV12"
            " ! appsink name=frameSink sync=false max-buffers=4 drop=false";
    std::printf("pipeline：%s\n", pipelineDescription.c_str());

    GError* parseError = nullptr;
    GstElement* rawPipeline = gst_parse_launch(pipelineDescription.c_str(), &parseError);
    if (rawPipeline == nullptr) {
        std::fprintf(stderr, "建 pipeline 失败：%s\n", parseError ? parseError->message : "未知原因");
        g_clear_error(&parseError);
        return 1;
    }
    GstElementPtr pipelinePtr(GST_ELEMENT(gst_object_ref_sink(rawPipeline)));
    // gst_bin_get_by_name：在 pipeline 里按名字找元素，返回一份引用（transfer full），要 unref
    GstElementPtr frameSinkPtr(gst_bin_get_by_name(GST_BIN(pipelinePtr.get()), "frameSink"));

    FilePtr outputFilePtr(std::fopen(outputPath.c_str(), "wb"));
    if (!outputFilePtr) {
        std::fprintf(stderr, "打不开输出文件 %s（目录不存在？）\n", outputPath.c_str());
        return 1;
    }

    // 第 2 步 跑起来，循环从 appsink 取帧
    if (!changePipelineState(pipelinePtr.get(), GST_STATE_PLAYING)) {
        changePipelineState(pipelinePtr.get(), GST_STATE_NULL);
        return 1;
    }

    int savedFrameCount = 0;
    while (savedFrameCount < maxSavedFrameCount) {
        // gst_app_sink_pull_sample：阻塞等下一帧。返回 nullptr 有两种情况：收到 EOS（文件解完了），或者 pipeline 出错停了。
        // GstSample = 一个 buffer + 描述它的 caps（宽、高、格式），返回一份引用，用完要 unref。
        // sample 释放之前，buffer 背后那块 MPP 输出内存一直被我们占着，解码器不能复用它
        GstSamplePtr samplePtr(gst_app_sink_pull_sample(GST_APP_SINK(frameSinkPtr.get())));
        if (!samplePtr) {
            break;
        }

        // gst_sample_get_caps / gst_sample_get_buffer：借用 sample 里的东西，不增加引用计数，不用释放
        GstCaps* frameCaps = gst_sample_get_caps(samplePtr.get());
        GstBuffer* frameBuffer = gst_sample_get_buffer(samplePtr.get());

        // GstVideoInfo：从 caps 解析出宽、高、格式、默认的 stride 和平面偏移
        GstVideoInfo videoInfo;
        if (!gst_video_info_from_caps(&videoInfo, frameCaps)) {
            std::fprintf(stderr, "caps 解析失败\n");
            break;
        }
        if (savedFrameCount == 0) {
            std::printf("图像：%dx%d，格式 %s\n", GST_VIDEO_INFO_WIDTH(&videoInfo), GST_VIDEO_INFO_HEIGHT(&videoInfo),
                        GST_VIDEO_INFO_NAME(&videoInfo));
        }

        // gst_video_frame_map：把 buffer 映射到 CPU 能读的地址，并算出每个平面的地址和 stride。
        // 如果 buffer 带了 GstVideoMeta（解码器写进去的真实 stride，例如 MPP 按 16 或 64 字节对齐），优先用它，
        // 所以这里拿到的 stride 和 MPP 的 hor_stride 一致，不用自己猜。用完必须 gst_video_frame_unmap
        GstVideoFrame videoFrame;
        if (!gst_video_frame_map(&videoFrame, &videoInfo, frameBuffer, GST_MAP_READ)) {
            std::fprintf(stderr, "第 %d 帧映射失败\n", savedFrameCount);
            break;
        }
        if (savedFrameCount == 0) {
            std::printf("Y 平面 stride=%d 字节，UV 平面 stride=%d 字节\n", GST_VIDEO_FRAME_PLANE_STRIDE(&videoFrame, 0),
                        GST_VIDEO_FRAME_PLANE_STRIDE(&videoFrame, 1));
        }
        const bool isWritten = writeNv12FrameWithoutPadding(videoFrame, outputFilePtr.get());
        gst_video_frame_unmap(&videoFrame);
        if (!isWritten) {
            std::fprintf(stderr, "写文件失败\n");
            break;
        }
        ++savedFrameCount;
    }

    // 第 3 步 停下来
    // 提前取够帧数时文件还没解完，直接切 NULL 就行：没被取走的帧会被丢弃，MPP 解码器正常销毁
    changePipelineState(pipelinePtr.get(), GST_STATE_NULL);
    std::printf("已保存 %d 帧到 %s\n", savedFrameCount, outputPath.c_str());
    return savedFrameCount > 0 ? 0 : 1;
}
