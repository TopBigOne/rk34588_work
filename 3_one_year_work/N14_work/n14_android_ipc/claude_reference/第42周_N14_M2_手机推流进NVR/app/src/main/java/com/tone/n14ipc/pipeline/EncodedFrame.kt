package com.tone.n14ipc.pipeline

// 一个编码输出 buffer 的拷贝。MediaCodec 的输出 ByteBuffer 要尽快 release 还给编码器，所以拷成 ByteArray 再往下传
class EncodedFrame(
    val data: ByteArray,          // Annex-B（每个 NAL 前面 00 00 00 01）：M1 用 xxd 实测确认
    val presentationTimeUs: Long, // 编码器输出的 PTS（Surface 输入时是相机给的时间戳，系统开机以来的微秒数）
    val isKeyFrame: Boolean,      // BUFFER_FLAG_KEY_FRAME
    val isCodecConfig: Boolean,   // BUFFER_FLAG_CODEC_CONFIG：这个 buffer 里只有 SPS + PPS，不是一帧画面
)
