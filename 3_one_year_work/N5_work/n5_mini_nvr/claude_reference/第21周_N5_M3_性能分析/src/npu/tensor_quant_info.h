// 来源：3_one_year_work/N10_work/n10_ai_event/claude_reference/第18周_N10_M3_YOLOv8和NPU多核/src/npu/tensor_quant_info.h
#pragma once

#include <cstdint>

// 单独放一个头文件：后处理（Mac 单测也编）要用它，但不能 include rknn_api.h（Mac 上没有）
struct TensorQuantInfo {
    int32_t zeroPoint = 0;  // rknn_tensor_attr.zp
    float scale = 0.0f;     // rknn_tensor_attr.scale；float 值 = (int8 值 - zeroPoint) * scale
};
