// 来源：3_one_year_work/N10_work/n10_ai_event/claude_reference/第18周_N10_M3_YOLOv8和NPU多核/src/npu/rknn_model.h
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <rknn/rknn_api.h>

#include "npu/tensor_quant_info.h"

// 一个 rknn_context 的 RAII 封装。输入固定按 UINT8 + NHWC（RGB 排好的一整块）送进去，输出拿原始 int8（want_float = 0）。
// 不可复制：context 只能 rknn_destroy 一次。
class RknnModel {
public:
    RknnModel() = default;
    ~RknnModel();
    RknnModel(const RknnModel &) = delete;
    RknnModel &operator=(const RknnModel &) = delete;

    bool load(const char *requestedModelPath);
    // rknn_dup_context：和 sourceModel 共用同一份模型权重（推断：比再 load 一次省内存，以 API 文档为准），自己有独立的 context。
    // sourceModel 要活得比这个对象久（推断：权重归源 context 管）
    bool duplicateFrom(RknnModel &sourceModel);
    bool setCoreMask(rknn_core_mask coreMask);  // 只有 RK3588 这种多核 NPU 支持；要在 run 之前调
    bool runWithRgbInput(const uint8_t *rgbData, size_t sizeBytes);
    void releaseOutputs();  // 每次 runWithRgbInput / runWithBoundInput 成功后、下一次 run 之前必须调
    // M3 优化（零拷贝输入）：把一块 dma-buf（RGA 写好的 640×640 RGB）直接绑成模型输入（rknn_create_mem_from_fd +
    // rknn_set_io_mem），之后每帧只调 runWithBoundInput，省掉 rknn_inputs_set 在 CPU 上的拷贝 / 转换。
    // 失败返回 false（例如 size_with_stride 和 宽×高×3 对不上），调用方退回 runWithRgbInput。buffer 要活得比本对象久
    bool bindInputDmaBuffer(int dmaFd, void *virtualAddress, size_t sizeBytes);
    bool runWithBoundInput();
    // 故障注入（m3fault 用）：忘掉这次的输出、不调 rknn_outputs_release，看会发生什么
    void forgetOutputsWithoutReleaseForFaultInjection() { hasPendingOutputs = false; }

    int getInputWidth() const { return inputWidth; }
    int getInputHeight() const { return inputHeight; }
    int getInputChannelCount() const { return inputChannelCount; }
    int getOutputCount() const { return static_cast<int>(outputAttrs.size()); }
    const int8_t *getOutputData(int outputIndex) const;
    TensorQuantInfo getOutputQuantInfo(int outputIndex) const;
    std::vector<int> getOutputDims(int outputIndex) const;  // 例：YOLOv5 第 0 个输出 [1, 255, 80, 80]（NCHW）
    std::string getRuntimeVersion() const;  // RKNN_QUERY_SDK_VERSION 的 api_version
    std::string getDriverVersion() const;   // 同一次查询的 drv_version
    void printTensorAttrs() const;

private:
    bool queryTensorAttrs();
    bool runAndFetchOutputs();
    void destroyContext();

    rknn_context context = 0;
    bool hasContext = false;
    std::vector<uint8_t> modelFileBytes;  // rknn_init 之后官方 demo 仍然留着，这里也留到析构（推断：init 后可以释放，没核对文档）
    std::vector<rknn_tensor_attr> inputAttrs;
    std::vector<rknn_tensor_attr> outputAttrs;
    std::vector<rknn_output> outputs;
    rknn_tensor_mem *boundInputMem = nullptr; // bindInputDmaBuffer 建的（C API 的裸指针），destroyContext 时 rknn_destroy_mem
    bool hasPendingOutputs = false;  // rknn_outputs_get 成功、还没 rknn_outputs_release
    int inputWidth = 0;
    int inputHeight = 0;
    int inputChannelCount = 0;
    std::string runtimeVersion;
    std::string driverVersion;
};
