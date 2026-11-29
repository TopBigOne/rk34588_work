package com.tone.n14ipc

import android.media.MediaCodecInfo

// 常量都在这里，不做设置页
object AppConfig {
    const val kWidth = 1920
    const val kHeight = 1080
    const val kFrameRate = 30
    const val kBitRateBps = 4_000_000          // 和板子 MPP 编码默认一样（4 Mbps），方便对比
    const val kIFrameIntervalSeconds = 1       // MediaCodec 的 I 帧间隔单位是秒；MPP 的 rc:gop 单位是帧，30 fps 时等于 gop 30
    const val kCbrMode = MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR
    const val kVbrMode = MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_VBR
    const val kStatusRefreshMs = 1000L
    // 推到 Mac 上的 SRS（3_one_year_work/N12_work/.../tools/start_srs_on_mac.sh 起的那个，RTMP 1935 进、RTSP 8554 出）。
    // 默认地址走 USB：Mac 上先 adb reverse tcp:1935 tcp:1935，手机连自己的 127.0.0.1:1935 就到了 Mac。
    // 走 Wi-Fi 时用 intent 参数 --es rtmpUrl rtmp://<Mac IP>:1935/live/phone 换掉
    const val kDefaultRtmpUrl = "rtmp://127.0.0.1:1935/live/phone"
}
