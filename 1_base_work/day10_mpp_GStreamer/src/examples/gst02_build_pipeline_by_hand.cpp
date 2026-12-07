// gst02：不用字符串，手动一个一个创建元素、连起来。
// 和 gst01 是同一条解码 pipeline，但能看清 gst_parse_launch 在背后替我们做了哪些事：
//   1. gst_element_factory_make 创建元素，g_object_set 设置属性
//   2. gst_bin_add_many 把元素放进 pipeline，gst_element_link 把能直接连的连起来
//   3. qtdemux 的输出 pad 要等读到 mp4 文件头才知道有几路流，所以是"动态 pad"，要在 pad-added 回调里再连
//   4. 在 mppvideodec 的输出 pad 上挂一个 probe（探针），看每一帧 buffer 的时间戳、大小、内存类型
//
// 用法：day10_mpp_GStreamer gst02 [mp4 路径]

#include "examples/gst_examples.h"

#include "common/gst_pipeline_control.h"
#include "common/gst_ptr.h"

#include <gst/allocators/gstdmabuf.h>
#include <gst/gst.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>

namespace {

const char* const kDefaultMediaPath = "/userdata/day8_media/yequ_640x480.mp4";
// 前几帧打印详细信息，后面只计数，避免刷屏
constexpr int kVerboseFrameCount = 3;

/**
 * @brief 解码统计，probe 回调往里写，main 最后读
 * @note probe 回调跑在 GStreamer 的数据流线程（streaming thread）里，不是 main 线程，所以计数用 std::atomic
 */
struct DecodedFrameStats {
    std::atomic<int> decodedFrameCount{0};
};

/**
 * @brief qtdemux 新出现一个输出 pad 时被调用：如果是 H.264 视频，就把它连到 h264parse 的输入 pad
 * @param[in] demuxer  发出信号的 qtdemux 元素
 * @param[in] newPad   新出现的输出 pad（每路流一个：视频一个、音频一个）
 * @param[in] userData 注册信号时传进来的 h264parse 元素（GstElement*）
 * @return 无
 * @note 这是 GLib 的"信号"（signal）回调，签名由 qtdemux 的 pad-added 信号规定。
 *       mp4 里的音频 pad 没人接，qtdemux 会把音频数据丢掉，不影响视频
 */
void linkDemuxerVideoPadToParser(GstElement* demuxer, GstPad* newPad, gpointer userData) {
    auto* parser = static_cast<GstElement*>(userData);

    // 第 1 步 看新 pad 输出的是什么格式
    // gst_pad_get_current_caps：pad 当前协商好的格式（caps），返回一份引用，要 unref
    GstCapsPtr newPadCapsPtr(gst_pad_get_current_caps(newPad));
    if (!newPadCapsPtr) {
        return;
    }
    // caps 里可以有多个结构（structure），每个结构是"格式名 + 一组字段"，例如
    //   video/x-h264, stream-format=avc, width=640, height=480, ...
    // gst_structure_get_name 取格式名 "video/x-h264"，返回的字符串属于 caps，不用释放
    const gchar* formatName = gst_structure_get_name(gst_caps_get_structure(newPadCapsPtr.get(), 0));
    std::printf("[pad-added] %s 新出现 pad %s，格式 %s\n", GST_ELEMENT_NAME(demuxer), GST_PAD_NAME(newPad), formatName);
    if (!g_str_has_prefix(formatName, "video/x-h264")) {
        return;
    }

    // 第 2 步 连到 h264parse 的输入 pad
    // gst_element_get_static_pad：拿元素上固定存在的 pad（"静态 pad"，元素一创建就有），返回一份引用
    GstPadPtr parserSinkPadPtr(gst_element_get_static_pad(parser, "sink"));
    if (gst_pad_is_linked(parserSinkPadPtr.get())) {
        return;
    }
    // gst_pad_link：把输出 pad（src）连到输入 pad（sink），连的时候两边会检查格式是否兼容
    GstPadLinkReturn linkResult = gst_pad_link(newPad, parserSinkPadPtr.get());
    if (GST_PAD_LINK_FAILED(linkResult)) {
        std::fprintf(stderr, "[pad-added] 连接 h264parse 失败，错误码 %d\n", static_cast<int>(linkResult));
    }
}

/**
 * @brief 挂在 mppvideodec 输出 pad 上的探针：每一帧解码好的图像经过这个 pad 时被调用一次
 * @param[in] decoderSrcPad mppvideodec 的输出 pad
 * @param[in] probeInfo     这次经过的数据，类型是 GST_PAD_PROBE_TYPE_BUFFER 时里面是一个 GstBuffer
 * @param[in] userData      注册时传进来的 DecodedFrameStats*
 * @return GST_PAD_PROBE_OK：只看不改，数据照常往下游流
 * @note 跑在数据流线程里，不能在这里做耗时的事，否则会拖慢整条 pipeline
 */
GstPadProbeReturn printDecodedFrameInfo(GstPad* decoderSrcPad, GstPadProbeInfo* probeInfo, gpointer userData) {
    auto* stats = static_cast<DecodedFrameStats*>(userData);
    // fetch_add 返回加 1 之前的值，正好是这一帧的序号（从 0 开始）
    const int frameIndex = stats->decodedFrameCount.fetch_add(1);
    if (frameIndex >= kVerboseFrameCount) {
        return GST_PAD_PROBE_OK;
    }

    // GstBuffer：GStreamer 里装一块数据的容器，带时间戳（PTS）、时长等元数据，真正的数据在它里面的 GstMemory 中
    GstBuffer* decodedBuffer = GST_PAD_PROBE_INFO_BUFFER(probeInfo);

    if (frameIndex == 0) {
        // 第一帧时打印输出 pad 协商好的完整 caps：能看到 format=NV12、width、height、framerate
        GstCapsPtr outputCapsPtr(gst_pad_get_current_caps(decoderSrcPad));
        GCharPtr capsTextPtr(gst_caps_to_string(outputCapsPtr.get()));
        std::printf("[probe] mppvideodec 输出的 caps：%s\n", capsTextPtr.get());
    }

    // GST_BUFFER_PTS：显示时间戳，单位纳秒（GstClockTime）；GST_TIME_FORMAT / GST_TIME_ARGS 把它打印成 0:00:00.040000000
    // gst_buffer_peek_memory(buffer, 0)：看 buffer 里的第 0 块内存，不增加引用计数，不用释放
    // gst_is_dmabuf_memory：这块内存是不是 dma-buf（一个 fd 代表一块物理内存）。
    //   是的话，下游（显示、RGA、编码器）可以直接拿 fd 用，不用把图像拷到 CPU 内存
    GstMemory* firstMemory = gst_buffer_peek_memory(decodedBuffer, 0);
    std::printf("[probe] 第 %d 帧：pts=%" GST_TIME_FORMAT "，大小 %zu 字节，内存块数 %u，是 dma-buf：%s\n", frameIndex,
                GST_TIME_ARGS(GST_BUFFER_PTS(decodedBuffer)), gst_buffer_get_size(decodedBuffer),
                gst_buffer_n_memory(decodedBuffer), gst_is_dmabuf_memory(firstMemory) ? "是" : "否");
    return GST_PAD_PROBE_OK;
}

}  // namespace

/**
 * @brief 示例 2：手动搭一条 MPP 硬解 pipeline，打印动态 pad 和每帧 buffer 的信息
 * @param[in] argc 参数个数（含 argv[0]）
 * @param[in] argv argv[0] 是示例名，argv[1] 可选，mp4 路径
 * @return 0 = 解码完成；1 = 创建元素失败或运行出错
 * @note 调用前 main 已经 gst_init。每个元素名字后面的字符串（"source"、"decoder"……）是我们起的实例名，出错时 bus 消息里会显示它
 */
int runGst02BuildPipelineByHand(int argc, char* argv[]) {
    const std::string mediaPath = argc > 1 ? argv[1] : kDefaultMediaPath;

    // 第 1 步 创建 pipeline 和 5 个元素
    // gst_pipeline_new：pipeline 本身也是一个元素（GstBin 的子类），作用是装别的元素、统一管理状态和时钟
    // gst_element_factory_make(工厂名, 实例名)：按工厂名（就是 gst-inspect-1.0 列出来的那个名字）创建元素。
    //   插件没装、名字写错时返回 nullptr。创建出来的元素是浮动引用，放进 bin 后由 bin 持有，我们不用 unref
    GstElementPtr pipelinePtr(GST_ELEMENT(gst_object_ref_sink(gst_pipeline_new("manual-decode-pipeline"))));
    GstElement* fileSource = gst_element_factory_make("filesrc", "source");
    GstElement* demuxer = gst_element_factory_make("qtdemux", "demuxer");
    GstElement* parser = gst_element_factory_make("h264parse", "parser");
    GstElement* decoder = gst_element_factory_make("mppvideodec", "decoder");
    GstElement* frameSink = gst_element_factory_make("fakesink", "sink");
    if (!fileSource || !demuxer || !parser || !decoder || !frameSink) {
        std::fprintf(stderr, "有元素创建失败：用 gst-inspect-1.0 检查 filesrc、qtdemux、h264parse、mppvideodec、fakesink 是否都在\n");
        return 1;
    }

    // 第 2 步 设置属性
    // g_object_set(对象, "属性名", 值, ..., nullptr)：GLib 的可变参数函数，最后必须以 nullptr 结尾。
    // 值的类型要和属性类型完全一致（字符串传 const char*，gboolean 传 TRUE/FALSE），传错不会报编译错误，运行时会出问题
    g_object_set(fileSource, "location", mediaPath.c_str(), nullptr);
    g_object_set(frameSink, "sync", FALSE, nullptr);

    // 第 3 步 放进 pipeline，连接
    // gst_bin_add_many：把元素放进 pipeline，从此 pipeline 持有它们，最后以 nullptr 结尾
    gst_bin_add_many(GST_BIN(pipelinePtr.get()), fileSource, demuxer, parser, decoder, frameSink, nullptr);
    // gst_element_link：把前一个元素的输出 pad 连到后一个元素的输入 pad。
    // filesrc → qtdemux 可以直接连：qtdemux 的输入 pad 是静态的
    if (!gst_element_link(fileSource, demuxer)) {
        std::fprintf(stderr, "filesrc → qtdemux 连接失败\n");
        return 1;
    }
    // h264parse → mppvideodec → fakesink 也可以直接连：这几个元素的 pad 都是静态的
    if (!gst_element_link_many(parser, decoder, frameSink, nullptr)) {
        std::fprintf(stderr, "h264parse → mppvideodec → fakesink 连接失败\n");
        return 1;
    }
    // qtdemux → h264parse 现在连不上：qtdemux 还没读文件，不知道里面有几路流，输出 pad 还不存在。
    // 注册 pad-added 信号：qtdemux 读到文件头、创建出输出 pad 时，调用 linkDemuxerVideoPadToParser 去连。
    // G_CALLBACK 把函数指针转成 GLib 要的通用类型；最后一个参数 parser 会原样传给回调的 userData
    g_signal_connect(demuxer, "pad-added", G_CALLBACK(linkDemuxerVideoPadToParser), parser);

    // 第 4 步 在解码器的输出 pad 上挂探针
    // GST_PAD_PROBE_TYPE_BUFFER：只在有 buffer（一帧数据）经过时调用，事件（EOS、caps 变化）不调用
    DecodedFrameStats decodedFrameStats;
    GstPadPtr decoderSrcPadPtr(gst_element_get_static_pad(decoder, "src"));
    gst_pad_add_probe(decoderSrcPadPtr.get(), GST_PAD_PROBE_TYPE_BUFFER, printDecodedFrameInfo, &decodedFrameStats,
                      nullptr);

    // 第 5 步 跑起来，等结束
    const auto startTime = std::chrono::steady_clock::now();
    if (!changePipelineState(pipelinePtr.get(), GST_STATE_PLAYING)) {
        changePipelineState(pipelinePtr.get(), GST_STATE_NULL);
        return 1;
    }
    const bool isFinishedNormally = waitForEndOfStreamOrError(pipelinePtr.get());
    const auto elapsedMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startTime).count();

    // 第 6 步 停下来。切到 NULL 后数据流线程都已退出，这时读 decodedFrameCount 不会再变
    changePipelineState(pipelinePtr.get(), GST_STATE_NULL);

    const int decodedFrameCount = decodedFrameStats.decodedFrameCount.load();
    const double decodeFps = elapsedMs > 0 ? decodedFrameCount * 1000.0 / static_cast<double>(elapsedMs) : 0.0;
    std::printf("%s：共 %d 帧，耗时 %lld ms，平均 %.1f fps\n", isFinishedNormally ? "解码完成" : "解码出错",
                decodedFrameCount, static_cast<long long>(elapsedMs), decodeFps);
    return isFinishedNormally ? 0 : 1;
}
