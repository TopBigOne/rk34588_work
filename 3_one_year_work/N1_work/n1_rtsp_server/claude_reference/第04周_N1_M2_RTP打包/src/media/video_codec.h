#pragma once

// 码流的编码格式。M1、M2 只用 H264，M3 加 H265
enum class VideoCodec { H264, H265 };

/**
 * @brief 编码格式的名字，打日志用
 * @param[in] codec 编码格式
 * @return "H.264" 或 "H.265"
 */
inline const char *getVideoCodecName(VideoCodec codec) {
    return codec == VideoCodec::H264 ? "H.264" : "H.265";
}
