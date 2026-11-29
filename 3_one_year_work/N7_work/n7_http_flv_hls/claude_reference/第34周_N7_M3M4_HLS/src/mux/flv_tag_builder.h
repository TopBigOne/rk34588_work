// N11 M2 没有代码（N11 只有计划），本阶段新写。只管拼字节，不碰文件和网络
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace flv_tag_type {
inline constexpr uint8_t kAudio = 0x08;
inline constexpr uint8_t kVideo = 0x09;
inline constexpr uint8_t kScriptData = 0x12;
} // namespace flv_tag_type

inline constexpr size_t kFlvTagHeaderBytes = 11;

// FLV 文件头 9 字节 + PreviousTagSize0（4 字节 0），共 13 字节
std::vector<uint8_t> buildFlvFileHeader(bool hasVideo, bool hasAudio);

// 一个完整的 tag：11 字节 tag 头 + tagData + 4 字节 PreviousTagSize（= 11 + tagData 长度）
std::vector<uint8_t> buildFlvTag(uint8_t tagType, uint32_t timestampMs, const std::vector<uint8_t> &tagData);

// video tag 的数据部分（和 RTMP video 消息一样）：
//   第 1 字节：高 4 位帧类型（1 关键帧 / 2 普通帧）+ 低 4 位编码 ID（7 = AVC）→ 0x17 / 0x27
//   第 2 字节：AVCPacketType（0 sequence header / 1 NALU / 2 end of sequence）
//   第 3～5 字节：CompositionTime（PTS - DTS，毫秒；没有 B 帧时为 0）
std::vector<uint8_t> buildAvcSequenceHeaderTagData(const std::vector<uint8_t> &avcDecoderConfigurationRecord);
std::vector<uint8_t> buildAvcFrameTagData(bool isKeyFrame, const std::vector<uint8_t> &avccFrameBytes,
                                          int32_t compositionTimeMs);
std::vector<uint8_t> buildAvcEndOfSequenceTagData();

// 自定义 script tag（AMF0）："onBoardClock" + { boardTimeMs, streamTimeMs }。
// 浏览器（mpegts.js 的 SCRIPTDATA_ARRIVED 事件）拿它把"播放到第几毫秒"换算成"这一帧在板子上是几点出来的"，算延迟。
// FFmpeg 不认识这个名字，会把它当成一路 data 流（flvdec.c TYPE_UNKNOWN），不影响视频
std::vector<uint8_t> buildBoardClockScriptTagData(int64_t boardTimeMs, int64_t streamTimeMs);
