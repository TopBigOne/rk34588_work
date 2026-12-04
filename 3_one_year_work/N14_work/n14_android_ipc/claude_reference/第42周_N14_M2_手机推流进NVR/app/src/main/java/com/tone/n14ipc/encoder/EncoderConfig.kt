package com.tone.n14ipc.encoder

data class EncoderConfig(
    val width: Int,
    val height: Int,
    val bitRateBps: Int,
    val frameRate: Int,
    val iFrameIntervalSeconds: Int,
    val bitrateMode: Int, // MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR / VBR / CQ
)
