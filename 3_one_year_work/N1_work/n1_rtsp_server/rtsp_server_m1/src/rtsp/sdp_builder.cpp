//
// Created by DEV on 2026/12/15.
//

#include "sdp_builder.h"
#include <cstdio>
#include "common/base64.h"


// 参数和返回值的说明见 sdp_builder.h
std::string buildSdp(VideoCodec codec, const ParameterSets &parameterSets, uint8_t payloadType) {
    // SPS 至少 4 字节：H.264 的第 0 字节是 NAL 头，第 1～3 字节是 profile-level-id 要用的三个字节。H.265 还必须有 VPS
    if (parameterSets.sps.size() < 4 || parameterSets.pps.empty() ||
        (codec == VideoCodec::H265 && parameterSets.vps.empty())) {
        return {};
    }
    const std::string payloadTypeText = std::to_string(payloadType);
    // 第 1 步 会话级（RFC 4566 第 5 节），描述整个会话，每行“一个字母=值”：
    //   v=0：SDP 版本，只有 0
    //   o=<用户名> <会话 id> <会话版本> <网络类型> <地址类型> <地址>：谁发起的会话；用户名写 - 表示没有
    //   s=：会话名，随便写，不能空
    //   c=<网络类型> <地址类型> <地址>：媒体数据发到哪个地址。走 TCP interleaved 时数据就在 RTSP 连接里，
    //     这个地址用不上，写 0.0.0.0
    //   t=<开始> <结束>：会话有效时间，0 0 = 一直有效（直播、点播都这么写）
    //   a=control:*：会话级的控制 URL，* 表示“就是 DESCRIBE 的那个 URL（Content-Base）”，PLAY 时用
    std::string sdpText;
    sdpText += "v=0\r\n";
    sdpText += "o=- 0 0 IN IP4 127.0.0.1\r\n";
    sdpText += "s=n1_rtsp_server\r\n";
    sdpText += "c=IN IP4 0.0.0.0\r\n";
    sdpText += "t=0 0\r\n";
    sdpText += "a=control:*\r\n";
    // 第 2 步 媒体级：m=<媒体类型> <端口> <传输协议> <payload type 列表>（RFC 4566 第 5.14 节），一路媒体一个 m= 行，
    //   它后面的 a= 行都属于这一路。
    //   端口写 0：走 TCP interleaved，数据不走单独的端口，通道号在 SETUP 的 Transport 头里商量
    //   RTP/AVP：RTP 的音视频配置（RFC 3551），PT 列表里只有 96 一个
    sdpText += "m=video 0 RTP/AVP " + payloadTypeText + "\r\n";
    if (codec == VideoCodec::H265) {
        sdpText += "a=rtpmap:" + payloadTypeText + " H265/90000\r\n";
        sdpText += "a=fmtp:" + payloadTypeText +
                   " sprop-vps=" + encodeBase64(parameterSets.vps.data(), parameterSets.vps.size()) +
                   ";sprop-sps=" + encodeBase64(parameterSets.sps.data(), parameterSets.sps.size()) +
                   ";sprop-pps=" + encodeBase64(parameterSets.pps.data(), parameterSets.pps.size()) + "\r\n";
        sdpText += "a=control:track0\r\n";
        return sdpText;
    }


    // 第 4 步 H.264
    // a=rtpmap:<PT> <编码名>/<时钟频率>：96 号是 H.264，RTP 时间戳的时钟频率 90000 Hz（视频固定 90 kHz，RFC 6184
    // 第 8.2.1 节）
    //   所以 30 fps 时相邻两帧的时间戳差 90000 / 30 = 3000
    sdpText += "a=rtpmap:" + payloadTypeText + " H264/90000\r\n";
    // a=fmtp:<PT> <参数>：这种编码自己的参数，H.264 的定义在 RFC 6184 第 8.1 节：
    //   packetization-mode=1：非交错模式，允许单 NAL 包、STAP-A、FU-A（本工程只用单 NAL 包和 FU-A）；
    //     0 只允许单 NAL 包，大 NAL 就发不出去了
    //   profile-level-id：SPS 第 1～3 字节（profile_idc、constraint 标志、level_idc）的十六进制，
    //     aaa.264 是 42C028 = Baseline（0x42 = 66）、constraint_set0/1、Level 4.0（0x28 = 40）
    //   sprop-parameter-sets：SPS 和 PPS 的 base64（不带起始码），逗号隔开。客户端不等码流里的 SPS/PPS
    //     就能知道宽高、初始化解码器
    char profileLevelId[7]; // 6 个十六进制字符 + 结尾的 '\0'
    snprintf(profileLevelId, sizeof(profileLevelId), "%02X%02X%02X", parameterSets.sps[1], parameterSets.sps[2],
             parameterSets.sps[3]);
    sdpText += "a=fmtp:" + payloadTypeText + " packetization-mode=1;profile-level-id=" + profileLevelId +
               ";sprop-parameter-sets=" + encodeBase64(parameterSets.sps.data(), parameterSets.sps.size()) + "," +
               encodeBase64(parameterSets.pps.data(), parameterSets.pps.size()) + "\r\n";
    // a=control:track0：这一路媒体的控制 URL（相对 Content-Base），客户端 SETUP 时用
    //   rtsp://.../aaa.264/track0 这个 URL 指明要 SETUP 的是哪一路
    sdpText += "a=control:track0\r\n";
    return sdpText;
}
