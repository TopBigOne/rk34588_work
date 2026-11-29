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
}
