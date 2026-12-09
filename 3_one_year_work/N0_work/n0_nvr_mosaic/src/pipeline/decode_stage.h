//
// Created by DEV on 2026/11/26.
//
#pragma once

#include "common/mpp_utils.h" // MppFramePtr
#include "decoder/mpp_decoder.h"
#include "source/stream_file_reader.h"
#include <cstdint> // uint8_t、int64_t
#include <string>
#include <vector>

/** decodeNextFrame 的结果 */
enum class DecodeFrameResult {
    Frame, // 解出一帧带画面的帧
    EndOfStream, // 码流解完了，后面不会再有帧
    Error, // 读文件或解码出错（已打印原因）
};

/**
 * 解码段：一路码流文件 → 一帧帧 NV12 画面。
 * 把"读文件（StreamFileReader）"和"送码流、取帧（MppDecoder）"组合起来，
 * 调用者只管一帧一帧要，不用关心什么时候该读文件、解码器满了怎么办
 */
class DecodeStage {
public:
    /**
     * @brief 打开码流文件，创建这一路的解码器
     * @param[in] streamPath        码流文件路径，例如 "/userdata/av/aaa.264"
     * @param[in] codingType        码流格式，MPP_VIDEO_CodingAVC = H.264，MPP_VIDEO_CodingHEVC = H.265
     * @param[in] requestedLogName  日志里区分是哪一路，例如 "ch0"
     * @return true = 都成功；false = 打开文件或创建解码器失败（已打印原因）
     * @note 只能调用一次
     */
    bool open(const char* streamPath, MppCodingType codingType, const char* requestedLogName);

    /**
     * @brief 设置打时间戳用的帧率（M5 起）：第 N 帧的 pts = N × 1000000 / fps 微秒
     * @param[in] fps  这一路码流的帧率；0 = 不打时间戳（M1～M4）
     * @return 无
     * @note 裸码流文件里没有时间戳，只能按帧率算出来。要在 decodeNextFrame 之前设置
     */
    void setPtsFrameRate(int fps) {
        ptsFrameRate = fps;
    }

    /**
     * @brief 解出下一帧带画面的帧：需要时读文件、送进解码器，直到取到一帧或者结束
     * @param[out] decodedFramePtr  解出来的帧，所有权交给调用者；只有返回 Frame 时才有效
     * @return Frame = 解出一帧；EndOfStream = 解完了；Error = 出错
     * @note 会阻塞（内部每次没进展就睡 1 ms）。有错误标志的帧会被跳过，计入 getErrorFrameCount
     */
    DecodeFrameResult decodeNextFrame(MppFramePtr& decodedFramePtr);

    /**
     * @brief 一共交出去了几帧（不算跳过的错误帧）
     * @return 帧数
     * @note 用来验收
     */
    int getDecodedFrameCount() const {
        return decodedFrameCount;
    }

    /**
     * @brief 一共跳过了几帧错误帧（errinfo 或 discard 不为 0）
     * @return 帧数；正常码流应该是 0
     * @note 用来验收
     */
    int getErrorFrameCount() const {
        return errorFrameCount;
    }

    /**
     * @brief 从码流文件里一共读了多少字节
     * @return 字节数；解完时等于文件大小
     * @note 用来验收：和 ls -l 看到的文件大小比
     */
    int64_t getReadBytes() const {
        return reader.getReadBytes();
    }

private:
    std::string logName; // 日志里区分是哪一路，例如 "ch0"
    StreamFileReader reader; // 读码流文件
    MppDecoder decoder; // MPP 硬件解码器
    std::vector<uint8_t> pendingChunk; // 读出来、还没被解码器收下的一块码流
    bool hasPendingChunk  = false; // pendingChunk 里有没有还没送出去的数据
    bool isInputEos       = false; // 文件读完了（最后一块已经读出来）
    bool isOutputEos      = false; // 解码器给出了带 EOS 标志的帧，后面不会再有帧
    int decodedFrameCount = 0; // 交出去了几帧
    int errorFrameCount   = 0; // 跳过了几帧错误帧
    int ptsFrameRate      = 0; // 按这个帧率打时间戳，单位帧/秒；0 = 不打
};
