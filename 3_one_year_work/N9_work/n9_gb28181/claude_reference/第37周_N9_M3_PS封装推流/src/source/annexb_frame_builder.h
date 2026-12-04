#pragma once

#include <cstdint>
#include <vector>

#include "source/access_unit_source.h"

// AccessUnit（NAL 不带起始码）→ 一帧 Annex-B（每个 NAL 前 00 00 00 01），覆盖写 annexBBytes。
// 关键帧里没有 SPS/PPS 时从 parameterSets 补到最前面：PS 流里每个 I 帧都要能单独开始解码
void buildAnnexBFrame(const AccessUnit &unit, const ParameterSets &parameterSets, std::vector<uint8_t> &annexBBytes);
