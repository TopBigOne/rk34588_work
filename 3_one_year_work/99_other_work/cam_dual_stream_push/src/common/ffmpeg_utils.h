// 来源：3_one_year_work/N5_work/n5_mini_nvr/claude_reference/第22周_N5_M4_24小时稳定性/src/common/ffmpeg_utils.h
// 只留推流用得到的：输出上下文、AVPacket、错误码转文字（删掉了输入上下文）
#pragma once

#include <memory>
#include <string>

// FFmpeg 是 C 库：头文件里的函数按 C 的规则命名，C++ 里 include 要包在 extern "C" 里，否则链接时找不到符号
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

/** AvOutputFormatContextPtr 的删除器 */
struct AvOutputFormatContextDeleter {
    /**
     * @brief 释放输出用的 AVFormatContext
     * @param[in] formatContext  avformat_alloc_output_context2 得到的上下文
     * @return 无
     * @note 输出上下文用 avformat_free_context 释放，不能用 avformat_close_input（那是给输入上下文的）。
     *       它不会发 TEARDOWN、不写 trailer：那一步要在释放前自己调 av_write_trailer
     */
    void operator()(AVFormatContext *formatContext) const { avformat_free_context(formatContext); }
};
using AvOutputFormatContextPtr = std::unique_ptr<AVFormatContext, AvOutputFormatContextDeleter>;

/** AvPacketPtr 的删除器 */
struct AvPacketDeleter {
    /**
     * @brief 释放 AVPacket 结构体（以及它引用的数据，如果有）
     * @param[in] packet  av_packet_alloc 得到的包
     * @return 无
     * @note av_packet_free 要的是 AVPacket**（地址），它释放后把指针置空
     */
    void operator()(AVPacket *packet) const { av_packet_free(&packet); }
};
using AvPacketPtr = std::unique_ptr<AVPacket, AvPacketDeleter>;

/**
 * @brief 申请一个空的 AVPacket，交给 AvPacketPtr 管理
 * @return 包的智能指针；内存不够时里面是 nullptr
 */
inline AvPacketPtr allocateAvPacket() { return AvPacketPtr(av_packet_alloc()); }

/**
 * @brief 把 FFmpeg 函数返回的负数错误码换成文字，例如 -111 → "Connection refused"
 * @param[in] errorCode  FFmpeg 函数的返回值（< 0）
 * @return 错误说明
 */
inline std::string convertFfmpegErrorToString(int errorCode) {
    char errorText[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(errorCode, errorText, sizeof(errorText));
    return errorText;
}
