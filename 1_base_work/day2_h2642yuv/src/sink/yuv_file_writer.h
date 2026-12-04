#pragma once

#include <rockchip/rk_mpi.h>
#include <string>

#include "common/handle_ptrs.h"

/**
 * 把解码出来的 NV12 帧去掉 stride 填充，紧凑地写进 .yuv 文件（每帧 width × height × 1.5 字节）。
 *
 * 只支持 NV12（MPP_FMT_YUV420SP）和 NV21（MPP_FMT_YUV420SP_VU）：
 * 8 bit 的 H.264 / H.265 解出来都是这两种。原来 dump_mpp_frame_to_file 里其他十几种格式这里用不到，删掉了。
 */
class YuvFileWriter {
public:
    YuvFileWriter() = default;
    YuvFileWriter(const YuvFileWriter &) = delete;
    YuvFileWriter &operator=(const YuvFileWriter &) = delete;

    /**
     * @brief 创建（或清空）输出文件
     * @param[in] requestedFilePath 输出 .yuv 文件路径
     * @return true = 成功；false = 打不开（已打印原因）
     * @note 文件由成员 outputFilePtr 持有，对象析构时自动 fclose
     */
    bool open(const std::string &requestedFilePath);

    /**
     * @brief 把一帧的 Y 平面和 UV 平面按行写进文件，每行只写 width 字节，跳过 stride 多出来的部分
     * @param[in] decodedFrame 解码出来的帧（只读，不负责释放）
     * @return true = 写入成功；false = 帧没有 buffer、格式不支持或写文件失败
     * @note 调用前必须 open() 成功
     */
    bool writeFrame(MppFrame decodedFrame);

private:
    FilePtr outputFilePtr; ///< 输出文件，析构时自动关闭
};
