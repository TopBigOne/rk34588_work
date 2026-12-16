#pragma once

#include <cstdint>
#include <vector>

#include "media/annexb_nal_splitter.h"
#include "media/video_codec.h"

/**
 * 一帧（Access Unit，访问单元）：同一个时间戳、解码后得到一张图像的所有 NAL（SEI/SPS/PPS + slice），
 * 例如 aaa.264 第一帧 = SEI + SPS + PPS + IDR。
 * RTP 打包以帧为单位：同一帧的所有包时间戳相同，最后一个包 M=1
 */
struct AccessUnit {
    std::vector<std::vector<uint8_t>> nalUnits; // 这一帧的 NAL，按码流顺序，不带起始码
    bool isKeyFrame = false;   // 含关键帧 NAL（H.264 IDR），客户端中途加入时要从这里开始解码
    int64_t captureTimeUs = 0; // 摄像头源用（M3）；文件源为 0
};

/**
 * @brief 把按顺序切好的 NAL 分组成一帧一帧
 * @param[in]  codec        编码格式
 * @param[in]  nals         splitAnnexBNals 切出来的 NAL
 * @param[out] outputUnits  分好的帧，追加在后面（NAL 内容拷贝进去，不依赖原内存）
 * @return 无
 * @note 规则：非 VCL NAL（SEI/SPS/PPS）先攒着，遇到 VCL NAL 就连同攒着的一起凑成一帧。
 *       只对“一帧一个 slice”成立（aaa.264 已核对）；一帧多个 slice 要看 first_mb_in_slice，不学。
 *       文件末尾多出来的非 VCL NAL 丢掉
 */
void groupNalsIntoAccessUnits(VideoCodec codec, const std::vector<NalView> &nals,
                              std::vector<AccessUnit> &outputUnits);
