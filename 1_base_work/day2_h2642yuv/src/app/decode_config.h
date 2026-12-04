#pragma once

#include <rockchip/rk_mpi.h>
#include <string>

/**
 * 这次解码的全部参数（原来的 MpiDecTestCmd 只留下真正用到的 4 个字段）。
 * 值写死在这里，和重构前 main() 里写死的一样。
 */
struct DecodeConfig {
    /// 输入：H.264 裸码流文件（板子上的路径）
    std::string inputFilePath = "/userdata/av/aaa.264";

    /// 输出：解码出来的 NV12 文件；空字符串 = 不保存，只解码
    std::string outputYuvPath = "/userdata/av/bbb.yuv";

    /// 码流格式：MPP_VIDEO_CodingAVC 就是 H.264
    MppCodingType codingType = MPP_VIDEO_CodingAVC;

    /**
     * 要解多少帧：
     *   > 0：解够这么多帧就停；文件不够长就回到开头接着读
     *   = 0：解到文件结束（EOS）为止
     *   < 0：无限循环，按 Enter 停
     */
    int targetFrameCount = 60;
};
