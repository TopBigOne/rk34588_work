// N11 M2 没有代码（N11 只有计划），本阶段新写，接口按 N11 计划
#pragma once

#include <cstdint>
#include <vector>

#include "common/video_codec.h"
#include "source/access_unit_source.h"

// AVCDecoderConfigurationRecord（ISO 14496-15 5.2.4.1）：FLV 的 AVC sequence header、MP4 的 avcC 都是它
std::vector<uint8_t> buildAvcDecoderConfigurationRecord(const ParameterSets &parameterSets);

// 一帧的 NAL 改成 AVCC 格式：每个 NAL 前面 4 字节大端长度（代替 Annex-B 的起始码）。
// shouldSkipParameterSets = true：不带 SPS/PPS（FLV 里它们已经在 sequence header 里了）
std::vector<uint8_t> convertAccessUnitToAvcc(const AccessUnit &accessUnit, bool shouldSkipParameterSets);
