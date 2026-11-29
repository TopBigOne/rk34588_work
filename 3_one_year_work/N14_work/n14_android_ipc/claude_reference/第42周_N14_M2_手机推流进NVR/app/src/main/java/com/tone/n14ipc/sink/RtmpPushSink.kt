package com.tone.n14ipc.sink

import android.media.MediaCodec
import android.media.MediaFormat
import android.util.Log
import com.pedro.common.ConnectChecker
import com.pedro.common.VideoCodec
import com.pedro.rtmp.rtmp.RtmpClient
import com.tone.n14ipc.pipeline.EncodedFrame
import com.tone.n14ipc.pipeline.H264AnnexB
import java.nio.ByteBuffer

// M2：把编码器的输出用 RTMP 推出去。RTMP 协议（握手、connect、publish、FLV 封装、分块）交给 RootEncoder 的 RtmpClient，
// 我们只负责：① 从 csd-0 / csd-1 拿 SPS / PPS 交给它（它据此发 AVC sequence header）；② 时间戳从 0 开始；
// ③ 连上以后从关键帧开始发；④ 断了自动重连。
// onNeedKeyFrame：连上（或重连上）时调，让编码器马上出 I 帧，NVR 不用等满一个 GOP
class RtmpPushSink(
    private val rtmpUrl: String,
    private val onNeedKeyFrame: () -> Unit,
    private val onStatus: (String) -> Unit,
) : EncodedFrameSink, ConnectChecker {
    private val rtmpClient = RtmpClient(this).apply {
        setVideoCodec(VideoCodec.H264)
        setOnlyVideo(true)
        setReTries(kRetryCount)
    }
    @Volatile var isConnected = false
        private set
    private var hasStartedConnecting = false
    private var isWaitingForKeyFrame = true
    private var firstPresentationTimeUs = -1L
    var sentFrameCount = 0L
        private set

    override fun onOutputFormat(format: MediaFormat) {
        val sps = format.getByteBuffer("csd-0") ?: return
        val pps = format.getByteBuffer("csd-1") ?: return
        startWithParameterSets(sps.toByteArray(), pps.toByteArray(),
            format.getInteger(MediaFormat.KEY_WIDTH), format.getInteger(MediaFormat.KEY_HEIGHT))
    }

    // 拆出来单独一个方法：JVM 单测里没有真的 MediaFormat，直接用文件里的 SPS / PPS 调它。
    // sps / pps 可以带起始码（csd-0 实测带 00 00 00 01，推断），RootEncoder 会自己去掉
    fun startWithParameterSets(sps: ByteArray, pps: ByteArray, width: Int, height: Int, frameRate: Int = 30) {
        rtmpClient.setVideoResolution(width, height)
        rtmpClient.setFps(frameRate)
        rtmpClient.setVideoInfo(ByteBuffer.wrap(sps), ByteBuffer.wrap(pps), null)
        if (!hasStartedConnecting) {
            hasStartedConnecting = true
            rtmpClient.connect(rtmpUrl)
        }
    }

    override fun onEncodedFrame(frame: EncodedFrame) {
        // SPS / PPS 已经通过 setVideoInfo 交过去了；没连上的时候来的帧直接丢（直播不补发）
        if (frame.isCodecConfig || !isConnected) return
        if (isWaitingForKeyFrame) {
            if (!frame.isKeyFrame) return
            isWaitingForKeyFrame = false
        }
        if (firstPresentationTimeUs < 0) firstPresentationTimeUs = frame.presentationTimeUs
        // FLV 时间戳是毫秒（RootEncoder 内部 /1000），从 0 开始；RTSP 那边 SRS 再换成 90 kHz 的 RTP 时间戳
        val bufferInfo = MediaCodec.BufferInfo()
        // 直接给字段赋值，不用 set()：JVM 单测里 android 类的方法都是空实现，字段赋值才真的生效
        bufferInfo.offset = 0
        bufferInfo.size = frame.data.size
        bufferInfo.presentationTimeUs = frame.presentationTimeUs - firstPresentationTimeUs
        bufferInfo.flags = if (frame.isKeyFrame) MediaCodec.BUFFER_FLAG_KEY_FRAME else 0
        rtmpClient.sendVideo(ByteBuffer.wrap(frame.data), bufferInfo)
        sentFrameCount++
    }

    override fun close() {
        rtmpClient.disconnect()
        isConnected = false
    }

    // ===== ConnectChecker：RootEncoder 在主线程回调 =====
    override fun onConnectionStarted(url: String) = onStatus("RTMP 连接中：$url")

    override fun onConnectionSuccess() {
        isConnected = true
        isWaitingForKeyFrame = true
        firstPresentationTimeUs = -1L
        onStatus("RTMP 已连上：$rtmpUrl")
        onNeedKeyFrame()
    }

    override fun onConnectionFailed(reason: String) {
        isConnected = false
        if (rtmpClient.shouldRetry(reason)) {
            onStatus("RTMP 连接失败：$reason，${kRetryDelayMs} ms 后重连")
            rtmpClient.reConnect(kRetryDelayMs)
        } else {
            onStatus("RTMP 连接失败，不再重试：$reason")
        }
    }

    override fun onDisconnect() {
        isConnected = false
        Log.i(kTag, "RTMP 断开")
    }

    override fun onAuthError() = onStatus("RTMP 鉴权失败")
    override fun onAuthSuccess() = Unit

    companion object {
        private const val kTag = "RtmpPushSink"
        private const val kRetryCount = 30
        private const val kRetryDelayMs = 2000L

        private fun ByteBuffer.toByteArray(): ByteArray {
            val bytes = ByteArray(remaining())
            duplicate().get(bytes)
            return bytes
        }

        // 给单测用：把 Annex-B 文件开头的 SPS / PPS 找出来
        fun findParameterSets(annexBData: ByteArray): Pair<ByteArray, ByteArray>? {
            val nalUnits = H264AnnexB.splitNalUnits(annexBData.copyOf(minOf(annexBData.size, 4096)))
            val sps = nalUnits.firstOrNull { H264AnnexB.getNalType(it) == H264AnnexB.kNalTypeSps } ?: return null
            val pps = nalUnits.firstOrNull { H264AnnexB.getNalType(it) == H264AnnexB.kNalTypePps } ?: return null
            return sps to pps
        }
    }
}
