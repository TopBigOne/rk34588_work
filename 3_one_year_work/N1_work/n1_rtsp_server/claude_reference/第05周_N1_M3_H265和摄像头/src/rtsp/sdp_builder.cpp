#include "rtsp/sdp_builder.h"

#include <cstdio>

#include "common/base64.h"

std::string buildSdp(VideoCodec codec, const ParameterSets &parameterSets, uint8_t payloadType) {
    if (parameterSets.sps.size() < 4 || parameterSets.pps.empty() ||
        (codec == VideoCodec::H265 && parameterSets.vps.empty())) {
        return std::string();
    }
    const std::string payloadTypeText = std::to_string(payloadType);

    // 会话级（RFC 4566 第 5 节）：v= 版本；o= 谁发起的会话；s= 会话名；c= 连接地址（TCP 下没用，写 0.0.0.0）；t= 时间（0 0 = 一直有效）
    std::string sdpText;
    sdpText += "v=0\r\n";
    sdpText += "o=- 0 0 IN IP4 127.0.0.1\r\n";
    sdpText += "s=n1_rtsp_server\r\n";
    sdpText += "c=IN IP4 0.0.0.0\r\n";
    sdpText += "t=0 0\r\n";
    sdpText += "a=control:*\r\n";

    // 媒体级：m= 媒体类型 端口 传输协议 payload type；端口写 0，因为走 TCP interleaved，端口在 SETUP 里商量
    sdpText += "m=video 0 RTP/AVP " + payloadTypeText + "\r\n";
    if (codec == VideoCodec::H265) {
        // RFC 7798 第 7.1 节：H265/90000；三个参数集分别放在 sprop-vps / sprop-sps / sprop-pps，没有 packetization-mode
        sdpText += "a=rtpmap:" + payloadTypeText + " H265/90000\r\n";
        sdpText += "a=fmtp:" + payloadTypeText +
                   " sprop-vps=" + encodeBase64(parameterSets.vps.data(), parameterSets.vps.size()) +
                   ";sprop-sps=" + encodeBase64(parameterSets.sps.data(), parameterSets.sps.size()) +
                   ";sprop-pps=" + encodeBase64(parameterSets.pps.data(), parameterSets.pps.size()) + "\r\n";
        sdpText += "a=control:track0\r\n";
        return sdpText;
    }

    // a=rtpmap：payload type 96 是 H.264，RTP 时间戳的时钟频率 90000 Hz
    sdpText += "a=rtpmap:" + payloadTypeText + " H264/90000\r\n";

    // a=fmtp（RFC 6184 第 8.1 节）：
    //   packetization-mode=1：允许单 NAL 包和 FU-A 分片
    //   profile-level-id：SPS 第 1～3 字节（profile_idc、constraint 标志、level_idc）的十六进制
    //   sprop-parameter-sets：SPS 和 PPS 的 base64，逗号隔开。客户端不等码流就能知道宽高、初始化解码器
    char profileLevelId[7];
    snprintf(profileLevelId, sizeof(profileLevelId), "%02X%02X%02X", parameterSets.sps[1], parameterSets.sps[2],
             parameterSets.sps[3]);
    sdpText += "a=fmtp:" + payloadTypeText + " packetization-mode=1;profile-level-id=" + profileLevelId +
               ";sprop-parameter-sets=" + encodeBase64(parameterSets.sps.data(), parameterSets.sps.size()) + "," +
               encodeBase64(parameterSets.pps.data(), parameterSets.pps.size()) + "\r\n";
    sdpText += "a=control:track0\r\n";
    return sdpText;
}
