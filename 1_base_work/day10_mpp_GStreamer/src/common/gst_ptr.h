#pragma once

#include <gst/gst.h>

#include <memory>

/**
 * @brief 释放 GstObject 子类（GstElement、GstBus、GstPad……）的删除器，给 std::unique_ptr 用
 *
 * @note GStreamer 的对象都带引用计数：拿到一份引用（文档里写 "transfer full"）就要负责 unref 一次。
 *       unique_ptr 离开作用域时自动调用这里的 operator()，等于自动 gst_object_unref，不会忘
 */
struct GstObjectUnrefDeleter {
    /**
     * @brief 把引用计数减 1，减到 0 时 GStreamer 释放这个对象
     * @param[in] object GstObject 子类的指针，unique_ptr 保证不为空时才调用
     * @return 无
     * @note gpointer 是 GLib 的 void*，这样一个删除器能给 GstElement、GstBus、GstPad 共用
     */
    void operator()(gpointer object) const { gst_object_unref(object); }
};

/**
 * @brief 释放 GstMessage（bus 上的消息）的删除器
 * @note GstMessage 不是 GstObject，是 GstMiniObject（更轻量的引用计数对象），要用 gst_message_unref
 */
struct GstMessageUnrefDeleter {
    /**
     * @brief 把消息的引用计数减 1
     * @param[in] message 消息指针
     * @return 无
     * @note 由 unique_ptr 自动调用
     */
    void operator()(GstMessage* message) const { gst_message_unref(message); }
};

/**
 * @brief 释放 GstCaps（格式描述）的删除器
 * @note GstCaps 也是 GstMiniObject，用 gst_caps_unref
 */
struct GstCapsUnrefDeleter {
    /**
     * @brief 把 caps 的引用计数减 1
     * @param[in] caps caps 指针
     * @return 无
     * @note 由 unique_ptr 自动调用
     */
    void operator()(GstCaps* caps) const { gst_caps_unref(caps); }
};

/**
 * @brief 释放 GstSample（appsink 交出来的"一帧 buffer + 它的 caps"）的删除器
 * @note 释放 sample 时，里面的 buffer 也跟着释放，buffer 背后的 MPP 帧这时才还给解码器
 */
struct GstSampleUnrefDeleter {
    /**
     * @brief 把 sample 的引用计数减 1
     * @param[in] sample sample 指针
     * @return 无
     * @note 由 unique_ptr 自动调用
     */
    void operator()(GstSample* sample) const { gst_sample_unref(sample); }
};

/**
 * @brief 释放 g_malloc 出来的字符串（例如 gst_caps_to_string 的返回值）的删除器
 * @note GLib 分配的内存要用 g_free 释放，不能用 free 或 delete
 */
struct GFreeDeleter {
    /**
     * @brief 释放 GLib 分配的内存
     * @param[in] memory 内存地址
     * @return 无
     * @note 由 unique_ptr 自动调用
     */
    void operator()(gpointer memory) const { g_free(memory); }
};

// 名字都以 Ptr 结尾：一看就知道它把裸指针又包了一层，传给 GStreamer 函数时要 .get()
using GstElementPtr = std::unique_ptr<GstElement, GstObjectUnrefDeleter>;
using GstBusPtr = std::unique_ptr<GstBus, GstObjectUnrefDeleter>;
using GstPadPtr = std::unique_ptr<GstPad, GstObjectUnrefDeleter>;
using GstMessagePtr = std::unique_ptr<GstMessage, GstMessageUnrefDeleter>;
using GstCapsPtr = std::unique_ptr<GstCaps, GstCapsUnrefDeleter>;
using GstSamplePtr = std::unique_ptr<GstSample, GstSampleUnrefDeleter>;
using GCharPtr = std::unique_ptr<gchar, GFreeDeleter>;
