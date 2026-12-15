//
// Created by DEV on 2026/12/15.
//
#pragma once

#include <cstdint>
#include <string>
#include "media/parameter_sets.h"
#include "media/video_codec.h"

std::string buildSdp(VideoCodec codec, const ParameterSets &parameterSets, uint8_t payloadType);
