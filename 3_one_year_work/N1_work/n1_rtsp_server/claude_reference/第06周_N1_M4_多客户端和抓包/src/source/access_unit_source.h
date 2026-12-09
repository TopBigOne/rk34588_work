#pragma once

#include "media/access_unit.h"
#include "media/parameter_sets.h"
#include "media/video_codec.h"

enum class SourceReadResult { Ok, EndOfStream, Error };

/**
 * “码流从哪来”：一帧一帧地交出 AccessUnit。文件源、摄像头源两种实现，发送线程只认这个接口，
 * 所以打包、发送的代码只有一份。
 */
class AccessUnitSource {
public:
    virtual ~AccessUnitSource() = default;

    virtual VideoCodec getCodec() const = 0;

    /**
     * @brief 参数集，DESCRIBE 生成 SDP 用
     */
    virtual const ParameterSets &getParameterSets() const = 0;

    /**
     * @brief true = 实时源（摄像头）：读帧本身就按采集节奏阻塞，发送端不节流，时间戳用采集时刻；
     *        false = 文件源：发送端按帧率节流，时间戳每帧固定递增
     */
    virtual bool isLiveSource() const = 0;

    /**
     * @brief 读下一帧
     * @param[out] outputUnit 一帧
     * @return Ok / EndOfStream（文件读完且不循环）/ Error
     * @note 摄像头源会阻塞到下一帧编完
     */
    virtual SourceReadResult readNextAccessUnit(AccessUnit &outputUnit) = 0;

    /**
     * @brief 新客户端开始看时调用：实时源让编码器下一帧出 IDR；文件源什么都不做
     */
    virtual void requestKeyFrame() {}

    /**
     * @brief 让阻塞中的 readNextAccessUnit 尽快返回（发送线程 stop 时调）。
     *        文件源、摄像头源不会无限阻塞，什么都不做；M4 的订阅者源会唤醒它的队列
     */
    virtual void interruptRead() {}
};
