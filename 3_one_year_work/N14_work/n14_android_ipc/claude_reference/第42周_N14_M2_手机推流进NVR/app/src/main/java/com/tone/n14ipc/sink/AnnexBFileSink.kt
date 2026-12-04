package com.tone.n14ipc.sink

import android.media.MediaFormat
import com.tone.n14ipc.pipeline.EncodedFrame
import java.io.BufferedOutputStream
import java.io.File
import java.io.FileOutputStream

// M1：编码器吐什么就原样写什么，得到一个 .h264 裸流（Annex-B），ffplay 能直接播。
// 第一个 buffer 是 CODEC_CONFIG（SPS + PPS），也要写：裸流没有别的地方放它们
class AnnexBFileSink(val outputFile: File) : EncodedFrameSink {
    private val outputStream = BufferedOutputStream(FileOutputStream(outputFile), 1 shl 20)
    private var hasWrittenConfig = false
    var writtenFrameCount = 0L
        private set

    override fun onOutputFormat(format: MediaFormat) {
        // 中途加进来时（M2 推流中再开录像），编码器的 CODEC_CONFIG buffer 早就发过了：用 format 里的 csd 补上
        if (hasWrittenConfig) return
        for (csdKey in listOf("csd-0", "csd-1")) {
            val csdBuffer = format.getByteBuffer(csdKey) ?: return
            val csdBytes = ByteArray(csdBuffer.remaining())
            csdBuffer.duplicate().get(csdBytes)
            outputStream.write(csdBytes)
        }
        hasWrittenConfig = true
    }

    override fun onEncodedFrame(frame: EncodedFrame) {
        if (frame.isCodecConfig) {
            if (!hasWrittenConfig) outputStream.write(frame.data)
            hasWrittenConfig = true
            return
        }
        // 中途加进来时从关键帧开始写，前面的 P 帧没有参考帧，写了也解不出来
        if (writtenFrameCount == 0L && !frame.isKeyFrame) return
        outputStream.write(frame.data)
        writtenFrameCount++
    }

    override fun close() {
        outputStream.flush()
        outputStream.close()
    }
}
