package com.tone.n14ipc.encoder

import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaCodecList
import android.media.MediaFormat
import android.os.Bundle
import android.os.Handler
import android.util.Log
import android.view.Surface
import com.tone.n14ipc.pipeline.EncodedFrame
import com.tone.n14ipc.sink.EncodedFrameSink
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

// MediaCodec 硬编 H.264，输入是 Surface：相机直接把画面画进 inputSurface，我们拿不到也不用管原始 YUV（和 MPP 对照：
// MPP 是我们自己把 dma-buf 包成 MppFrame 送进去；这里是 GPU/相机往 Surface 里画，编码器自己从 Surface 取）。
// 输出走异步回调（setCallback），回调在 callbackHandler 的线程里
class H264SurfaceEncoder(
    private val config: EncoderConfig,
    private val sink: EncodedFrameSink,
    private val callbackHandler: Handler,
    private val onEncoderError: (String) -> Unit,
) {
    private var codec: MediaCodec? = null
    private val endOfStreamLatch = CountDownLatch(1)
    lateinit var inputSurface: Surface
        private set
    var codecName = ""
        private set
    var actualBitrateModeText = ""
        private set

    // 建编码器、配置、拿输入 Surface、开始。失败返回 false（错误信息已经交给 onEncoderError）
    fun start(): Boolean {
        val format = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC, config.width, config.height).apply {
            // COLOR_FormatSurface：输入来自 Surface，不是我们填的 ByteBuffer
            setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface)
            setInteger(MediaFormat.KEY_BIT_RATE, config.bitRateBps)
            setInteger(MediaFormat.KEY_FRAME_RATE, config.frameRate)
            setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, config.iFrameIntervalSeconds)
        }
        // 第 1 步 找一个能编这个格式的编码器，看它支不支持要的码控模式（不支持就不设，用编码器默认的）
        val codecList = MediaCodecList(MediaCodecList.REGULAR_CODECS)
        codecName = codecList.findEncoderForFormat(format) ?: run {
            onEncoderError("没有编码器支持 ${config.width}x${config.height} H.264")
            return false
        }
        val capabilities = codecList.codecInfos.first { it.name == codecName }
            .getCapabilitiesForType(MediaFormat.MIMETYPE_VIDEO_AVC).encoderCapabilities
        if (capabilities?.isBitrateModeSupported(config.bitrateMode) == true) {
            format.setInteger(MediaFormat.KEY_BITRATE_MODE, config.bitrateMode)
            actualBitrateModeText = describeBitrateMode(config.bitrateMode)
        } else {
            actualBitrateModeText = "${describeBitrateMode(config.bitrateMode)} 不支持，用编码器默认"
        }
        Log.i(kTag, "编码器 $codecName，$format，码控 $actualBitrateModeText")

        // 第 2 步 configure → createInputSurface → start。createInputSurface 必须在 configure 之后、start 之前
        return try {
            val newCodec = MediaCodec.createByCodecName(codecName)
            newCodec.setCallback(codecCallback, callbackHandler)
            newCodec.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
            inputSurface = newCodec.createInputSurface()
            newCodec.start()
            codec = newCodec
            true
        } catch (error: Exception) { // CodecException（不支持的分辨率等）、IllegalStateException、IOException
            onEncoderError("编码器启动失败：$error")
            codec?.release()
            codec = null
            false
        }
    }

    // 下一帧编成 I 帧（PARAMETER_KEY_REQUEST_SYNC_FRAME）：等于 MPP 的 MPP_ENC_SET_IDR_FRAME
    fun requestKeyFrame() {
        codec?.setParameters(Bundle().apply { putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME, 0) })
    }

    // 停止：告诉编码器“输入结束了”，等它把手里的帧都吐完（END_OF_STREAM），再 stop / release。
    // 和 MPP 对照：MPP 是送一个带 EOS 标志的空帧，再 get_packet 直到拿到 EOS 包
    fun stopAndDrain() {
        val currentCodec = codec ?: return
        try {
            currentCodec.signalEndOfInputStream()
            if (!endOfStreamLatch.await(kDrainTimeoutMs, TimeUnit.MILLISECONDS)) {
                Log.w(kTag, "$kDrainTimeoutMs ms 内没等到 END_OF_STREAM，直接停")
            }
            currentCodec.stop()
        } catch (error: IllegalStateException) {
            Log.w(kTag, "停止时出错：$error")
        }
        currentCodec.release()
        inputSurface.release()
        codec = null
    }

    private val codecCallback = object : MediaCodec.Callback() {
        override fun onInputBufferAvailable(mediaCodec: MediaCodec, index: Int) {
            // Surface 输入时不会回调这个
        }

        override fun onOutputFormatChanged(mediaCodec: MediaCodec, format: MediaFormat) {
            Log.i(kTag, "输出格式：$format")
            sink.onOutputFormat(format)
        }

        override fun onOutputBufferAvailable(mediaCodec: MediaCodec, index: Int, info: MediaCodec.BufferInfo) {
            // 拷出来马上还给编码器：编码器的输出 buffer 只有几个，占着不还它就停下来等
            val outputBuffer = mediaCodec.getOutputBuffer(index)
            if (outputBuffer != null && info.size > 0) {
                val frameBytes = ByteArray(info.size)
                outputBuffer.position(info.offset)
                outputBuffer.get(frameBytes, 0, info.size)
                sink.onEncodedFrame(
                    EncodedFrame(
                        data = frameBytes,
                        presentationTimeUs = info.presentationTimeUs,
                        isKeyFrame = info.flags and MediaCodec.BUFFER_FLAG_KEY_FRAME != 0,
                        isCodecConfig = info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG != 0,
                    )
                )
            }
            mediaCodec.releaseOutputBuffer(index, false)
            if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) {
                endOfStreamLatch.countDown()
            }
        }

        override fun onError(mediaCodec: MediaCodec, error: MediaCodec.CodecException) {
            onEncoderError("编码器出错：${error.diagnosticInfo}，isRecoverable=${error.isRecoverable}，isTransient=${error.isTransient}")
        }
    }

    companion object {
        private const val kTag = "H264SurfaceEncoder"
        private const val kDrainTimeoutMs = 2000L

        fun describeBitrateMode(bitrateMode: Int): String = when (bitrateMode) {
            MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR -> "CBR"
            MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_VBR -> "VBR"
            MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CQ -> "CQ"
            else -> "模式 $bitrateMode"
        }
    }
}
