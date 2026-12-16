#pragma once

#include <cstddef>
#include <vector>

#include "source/access_unit_source.h"

/**
 * 文件源：打开时把整个 Annex B 文件读进内存、切 NAL、分组成帧；之后按顺序交出。
 */
class FileAccessUnitSource : public AccessUnitSource {
public:
    /**
     * @brief 读文件、分帧、找参数集
     * @param[in] filePath            H.264 / H.265 Annex B 文件
     * @param[in] requestedCodec      编码格式（用 guessVideoCodecFromFileName 猜）
     * @param[in] requestedShouldLoop true = 读完从头再来，永远不返回 EndOfStream
     * @return true = 成功
     */
    bool open(const char *filePath, VideoCodec requestedCodec, bool requestedShouldLoop);

    /**
     * @brief 回到第 0 帧（新客户端从头看）
     */
    void rewindToBeginning();

    VideoCodec getCodec() const override;
    const ParameterSets &getParameterSets() const override;
    bool isLiveSource() const override;
    SourceReadResult readNextAccessUnit(AccessUnit &outputUnit) override;

private:
    /**
     * @brief 打印开头几个 NAL 的类型，并检查“一帧一个 slice”的假设（分帧规则依赖它）
     */
    void printStreamSummary(const std::vector<NalView> &nals) const;

    VideoCodec codec = VideoCodec::H264;
    bool shouldLoop = false;
    ParameterSets parameterSets;
    std::vector<AccessUnit> accessUnits;
    size_t nextFrameIndex = 0;
};

/**
 * @brief 按扩展名猜编码格式
 * @param[in] filePath 文件路径
 * @return .h265 / .265 / .hevc → H265；其他 → H264
 */
VideoCodec guessVideoCodecFromFileName(const char *filePath);
