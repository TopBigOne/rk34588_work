package com.tone.n14ipc.sink

import android.media.MediaCodec
import android.media.MediaFormat
import android.media.MediaMuxer
import android.util.Log
import com.tone.n14ipc.pipeline.EncodedFrame
import java.io.File
import java.nio.ByteBuffer

// M3：MediaMuxer 写 MP4。和 FFmpeg 对照：addTrack ≈ avformat_new_stream + 填 codecpar，start ≈ avformat_write_header，
// writeSampleData ≈ av_write_frame，stop ≈ av_write_trailer。
// 编码器输出的 MediaFormat 里带 csd-0 / csd-1，MediaMuxer 用它们生成 MP4 的 avcC；所以 CODEC_CONFIG 那个 buffer 不写。
// 普通 MP4：moov（索引）在 stop() 时才写到文件末尾，录到一半进程被杀，文件没有 moov，播不了（推断，M3 故障注入实测）。N3 用 fMP4 解决这个问题
class Mp4MuxerSink(val outputFile: File) : EncodedFrameSink {
    private val muxer = MediaMuxer(outputFile.absolutePath, MediaMuxer.OutputFormat.MUXER_OUTPUT_MPEG_4)
    private var trackIndex = -1
    private var isMuxerStarted = false
    private var firstPresentationTimeUs = -1L
    var writtenFrameCount = 0L
        private set

    override fun onOutputFormat(format: MediaFormat) {
        if (isMuxerStarted) return // MediaMuxer start 之后不能再加轨道；编码器中途格式变化在这里不处理
        trackIndex = muxer.addTrack(format)
        muxer.start()
        isMuxerStarted = true
        Log.i(kTag, "MP4 开始：${outputFile.absolutePath}")
    }

    override fun onEncodedFrame(frame: EncodedFrame) {
        if (!isMuxerStarted || frame.isCodecConfig) return
        // 从关键帧开始写：MP4 的第一个样本必须能独立解码
        if (writtenFrameCount == 0L && !frame.isKeyFrame) return
        if (firstPresentationTimeUs < 0) firstPresentationTimeUs = frame.presentationTimeUs
        val bufferInfo = MediaCodec.BufferInfo().apply {
            set(0, frame.data.size, frame.presentationTimeUs - firstPresentationTimeUs,
                if (frame.isKeyFrame) MediaCodec.BUFFER_FLAG_KEY_FRAME else 0) // 关键帧标志 → MP4 的 stss（同步样本表）
        }
        muxer.writeSampleData(trackIndex, ByteBuffer.wrap(frame.data), bufferInfo)
        writtenFrameCount++
    }

    override fun close() {
        try {
            // 一帧都没写时 stop() 会抛异常
            if (isMuxerStarted && writtenFrameCount > 0) muxer.stop()
        } catch (error: IllegalStateException) {
            Log.w(kTag, "MediaMuxer.stop 失败：$error")
        }
        muxer.release()
    }

    companion object {
        private const val kTag = "Mp4MuxerSink"
    }
}
