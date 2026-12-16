#pragma once

/**
 * 视频编码格式。M1、M2 只用 H264，M3 加 H265。决定三件事：NAL 头怎么解析（H.264 1 字节、H.265 2 字节）、
 * SDP 里 a=rtpmap 写 H264 还是 H265、大 NAL 用哪种 RTP 分片（H.264 FU-A、H.265 FU）
 */
enum class VideoCodec { H264, H265 };

/**
 * @brief 编码格式的名字，打日志用
 * @param[in] codec 编码格式
 * @return "H.264" 或 "H.265"
 */
inline const char *getVideoCodecName(VideoCodec codec) {
    return codec == VideoCodec::H264 ? "H.264" : "H.265";
}
