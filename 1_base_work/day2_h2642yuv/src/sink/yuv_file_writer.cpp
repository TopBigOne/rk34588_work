#include "sink/yuv_file_writer.h"

#include <cstdint>
#include <cstdio>

bool YuvFileWriter::open(const std::string &requestedFilePath) {
    // "wb" = 只写 + 二进制；文件不存在就创建，存在就清空。失败返回 nullptr
    outputFilePtr.reset(fopen(requestedFilePath.c_str(), "wb"));
    if (!outputFilePtr) {
        printf("[writer] 打不开输出文件 %s\n", requestedFilePath.c_str());
        return false;
    }
    printf("[writer] 输出到 %s\n", requestedFilePath.c_str());
    return true;
}

bool YuvFileWriter::writeFrame(MppFrame decodedFrame) {
    // 第 1 步 取出帧的图像 buffer。码流结束时的空 EOS 帧没有 buffer
    MppBuffer frameBuffer = mpp_frame_get_buffer(decodedFrame);
    if (frameBuffer == nullptr) {
        return false;
    }

    // 第 2 步 检查格式。fmt 的高位是附加标志（比如字节序），& MPP_FRAME_FMT_MASK 只留下格式本身
    MppFrameFormat format = static_cast<MppFrameFormat>(mpp_frame_get_fmt(decodedFrame) & MPP_FRAME_FMT_MASK);
    if (format != MPP_FMT_YUV420SP && format != MPP_FMT_YUV420SP_VU) {
        printf("[writer] 不支持的格式 %d，只支持 NV12 / NV21\n", static_cast<int>(format));
        return false;
    }

    RK_U32 width = mpp_frame_get_width(decodedFrame);
    RK_U32 height = mpp_frame_get_height(decodedFrame);
    RK_U32 horStride = mpp_frame_get_hor_stride(decodedFrame);
    RK_U32 verStride = mpp_frame_get_ver_stride(decodedFrame);

    // 第 3 步 算出两个平面的起始地址。
    // mpp_buffer_get_ptr：这块 DMA buffer 映射到 CPU 的虚拟地址，CPU 通过它读像素。
    // NV12 内存布局：先是 verStride 行 Y（每行 horStride 字节），紧接着是 UV 交错的平面
    const uint8_t *frameBase = static_cast<const uint8_t *>(mpp_buffer_get_ptr(frameBuffer));
    const uint8_t *yRow = frameBase;
    const uint8_t *uvRow = frameBase + static_cast<size_t>(horStride) * verStride;

    // 第 4 步 逐行写。每行在内存里占 horStride 字节，但只有前 width 字节是图像，后面是对齐填充，不写
    FILE *outputFile = outputFilePtr.get();
    size_t writtenRowCount = 0;
    // 4.1 Y 平面：height 行
    for (RK_U32 rowIndex = 0; rowIndex < height; rowIndex++, yRow += horStride) {
        writtenRowCount += fwrite(yRow, width, 1, outputFile); // 写 1 个 width 字节的块，成功返回 1
    }
    // 4.2 UV 平面：4:2:0 的色度只有一半的行数；每行 U、V 交错，宽度也是 width 字节
    for (RK_U32 rowIndex = 0; rowIndex < height / 2; rowIndex++, uvRow += horStride) {
        writtenRowCount += fwrite(uvRow, width, 1, outputFile);
    }

    return writtenRowCount == height + height / 2;
}
