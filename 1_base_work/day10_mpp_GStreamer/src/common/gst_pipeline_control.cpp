#include "common/gst_pipeline_control.h"

#include "common/gst_ptr.h"

#include <cstdio>

/**
 * @brief 把 pipeline 切到目标状态（NULL / READY / PAUSED / PLAYING）
 * @param[in] pipeline     要切换的 pipeline，不能为空
 * @param[in] targetState  目标状态
 * @return true = 切换成功或正在异步切换；false = 切换失败
 * @note 见头文件
 */
bool changePipelineState(GstElement* pipeline, GstState targetState) {
    // gst_element_set_state：给 pipeline 下命令，pipeline 会把命令传给里面的每个元素。
    // 返回值有 4 种：SUCCESS（马上切完）、ASYNC（正在切，稍后完成）、NO_PREROLL（直播源，没有预先缓冲的帧）、FAILURE（失败）
    GstStateChangeReturn stateChangeResult = gst_element_set_state(pipeline, targetState);
    if (stateChangeResult == GST_STATE_CHANGE_FAILURE) {
        // gst_element_state_get_name：把枚举转成 "PLAYING" 这样的字符串，返回的是静态字符串，不用释放
        std::fprintf(stderr, "切换到 %s 失败：通常是某个元素没法打开（文件不存在、硬件打不开），看 bus 上的 ERROR 消息\n",
                     gst_element_state_get_name(targetState));
        return false;
    }
    return true;
}

/**
 * @brief 阻塞读取 pipeline 的 bus，直到收到 EOS 或 ERROR
 * @param[in] pipeline 正在运行的 pipeline
 * @return true = 收到 EOS；false = 收到 ERROR
 * @note 见头文件
 */
bool waitForEndOfStreamOrError(GstElement* pipeline) {
    // bus（消息总线）：pipeline 里的元素在自己的线程里干活，有事（出错、结束、状态变了）就往 bus 上发一条消息，
    // 应用程序在自己的线程里从 bus 读消息。gst_element_get_bus 返回一份引用（transfer full），用 Ptr 自动 unref
    GstBusPtr busPtr(gst_element_get_bus(pipeline));

    // 只关心这 3 种消息，其他消息（标签、缓冲进度……）直接丢掉
    const auto interestedMessageTypes =
            static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR | GST_MESSAGE_STATE_CHANGED);

    while (true) {
        // gst_bus_timed_pop_filtered：等一条符合类型的消息。
        //   第 2 个参数 GST_CLOCK_TIME_NONE = 一直等，不超时
        //   返回的消息归我们（transfer full），用完要 unref
        GstMessagePtr messagePtr(gst_bus_timed_pop_filtered(busPtr.get(), GST_CLOCK_TIME_NONE, interestedMessageTypes));
        if (!messagePtr) {
            // 等待时间无限，正常不会走到这里；pipeline 被销毁时才可能返回空
            return false;
        }

        switch (GST_MESSAGE_TYPE(messagePtr.get())) {
            case GST_MESSAGE_EOS:
                // EOS（End Of Stream）：源元素读完了数据，EOS 一路传到 sink，sink 把最后的数据处理完后才发这条消息
                std::printf("[bus] 收到 EOS：数据全部处理完\n");
                return true;

            case GST_MESSAGE_ERROR: {
                // 出错消息里带两样东西：
                //   GError* error    给人看的错误描述（error->message）
                //   gchar* debugInfo 给开发者看的细节：哪个文件哪一行、哪个元素
                // 两个都是新分配的，用完分别要 g_clear_error 和 g_free
                GError* error = nullptr;
                gchar* debugInfo = nullptr;
                gst_message_parse_error(messagePtr.get(), &error, &debugInfo);
                // GST_OBJECT_NAME：发消息的元素的名字（例如 mppvideodec0），能看出是哪一环出的错
                std::fprintf(stderr, "[bus] 元素 %s 报错：%s\n       调试信息：%s\n",
                             GST_OBJECT_NAME(GST_MESSAGE_SRC(messagePtr.get())), error->message,
                             debugInfo ? debugInfo : "（无）");
                g_clear_error(&error);
                g_free(debugInfo);
                return false;
            }

            case GST_MESSAGE_STATE_CHANGED: {
                // 每个元素状态变了都会发这条消息，数量很多；这里只打印 pipeline 自己的，看整体走到哪一步了
                if (GST_MESSAGE_SRC(messagePtr.get()) != GST_OBJECT(pipeline)) {
                    break;
                }
                GstState oldState = GST_STATE_NULL;
                GstState newState = GST_STATE_NULL;
                // 第 4 个参数是"最终要去的状态"（pending），这里不关心，传 nullptr
                gst_message_parse_state_changed(messagePtr.get(), &oldState, &newState, nullptr);
                std::printf("[bus] pipeline 状态：%s → %s\n", gst_element_state_get_name(oldState),
                            gst_element_state_get_name(newState));
                break;
            }

            default:
                break;
        }
    }
}
