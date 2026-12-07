// RtspPusher：用 libavformat 把一路 H.264 用 RTSP（ANNOUNCE + RECORD）推到流媒体服务器（ZLMediaKit / SRS / mediaMTX）
// 结构参照 N5 的 storage/mp4_file_writer：open / writeFrame / close，区别见 rtsp_pusher.cpp 开头
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "common/ffmpeg_utils.h"
#include "encoder/mpp_encoder.h"

class RtspPusher {
public:
    RtspPusher() = default;
    ~RtspPusher() { close(); }
    RtspPusher(const RtspPusher &) = delete;
    RtspPusher &operator=(const RtspPusher &) = delete;

    /**
     * @brief 连上服务器并发完 RTSP 的 ANNOUNCE / SETUP / RECORD，之后就可以 writeFrame
     * @param[in] requestedUrl  推流地址，例如 "rtsp://127.0.0.1:554/live/main"
     * @param[in] width         画面宽，单位像素。编码器旋转过的话填旋转后的（主码流 1080）
     * @param[in] height        画面高，单位像素（主码流 1920）
     * @param[in] spsPpsAnnexB  MppEncoder::getHeader 拿到的 SPS + PPS（Annex-B，带 00 00 00 01 起始码）。
     *                          RTSP 封装器把它们写进 ANNOUNCE 的 SDP（sprop-parameter-sets），播放端靠它提前知道宽高、profile
     * @return true = 已开始推流；false = 连不上或服务器拒绝（已打印 URL 和原因，已拿到的资源已释放）
     * @note 只能 open 一次；服务器没起来时 connect 会马上返回 Connection refused
     */
    bool open(const std::string &requestedUrl, int width, int height, const std::vector<uint8_t> &spsPpsAnnexB);

    /**
     * @brief 推一帧
     * @param[in] encodedPacket  MppEncoder::encode 拿到的包（Annex-B）；data 为空表示编码器这次没出包，什么都不做
     * @param[in] ptsIn90kHz     这一帧的显示时间，单位 1/90000 秒（H.264 在 RTP 里的时钟就是 90 kHz）
     * @return true = 推出去了，或者是空包 / pts 不递增被丢掉（打 warning）；false = 发送失败（服务器断开等，已打印原因）
     * @note pts 必须严格递增：没有 B 帧时 dts = pts，封装器要求 dts 递增
     */
    bool writeFrame(const EncodedPacket &encodedPacket, int64_t ptsIn90kHz);

    /**
     * @brief 结束推流：写 trailer（RTSP 封装器在这里发 TEARDOWN，服务器随即删掉这路流），然后释放
     * @return true = 正常结束或者本来就没 open；false = trailer 失败（连接已经断了时会这样，资源照样释放）
     * @note 可以重复调用；析构时会自动调用
     */
    bool close();

    /** @brief 是否已经 open 成功、还没 close @return true = 正在推流 */
    bool isOpen() const { return outputContextPtr != nullptr; }
    /** @brief 已经推出去的码流字节数 @return 字节数 */
    int64_t getWrittenBytes() const { return writtenBytes; }

private:
    AvOutputFormatContextPtr outputContextPtr; // RTSP 输出上下文；nullptr = 没在推流
    AVStream *videoStream = nullptr;           // 上下文里唯一的一路视频；归上下文所有，不用单独释放
    AvPacketPtr packetPtr;                     // 每帧复用的 AVPacket
    std::string url;
    int64_t lastPtsIn90kHz = -1;
    int64_t writtenBytes = 0;
    int writtenFrameCount = 0;
};
