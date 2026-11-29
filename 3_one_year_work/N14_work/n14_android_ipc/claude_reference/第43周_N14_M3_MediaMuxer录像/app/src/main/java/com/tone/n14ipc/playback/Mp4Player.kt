package com.tone.n14ipc.playback

import android.media.MediaCodec
import android.media.MediaExtractor
import android.media.MediaFormat
import android.os.Handler
import android.util.Log
import android.view.Surface
import java.io.File

// M3：MediaExtractor 读 MP4 → MediaCodec 解码 → 直接渲染到 Surface。所有操作都在 playerHandler 的线程里做（解码器回调也在这里）。
// 和 FFmpeg / MPP 对照：MediaExtractor ≈ avformat_open_input + av_read_frame；解码到 Surface ≈ MPP 解码 + DRM/GPU 显示。
// 按 PTS 节流：releaseOutputBuffer(index, 渲染时刻) 让系统在指定时刻显示这一帧，不用自己 sleep。
// seek：extractor.seekTo(位置, SEEK_TO_PREVIOUS_SYNC) 落到前一个关键帧 + codec.flush()（丢掉解码器里的旧数据）+ start()
class Mp4Player(
    private val outputSurface: Surface,
    private val playerHandler: Handler,
    private val onStatus: (String) -> Unit,
) {
    private var extractor: MediaExtractor? = null
    private var codec: MediaCodec? = null
    private var isPlaying = false
    private var hasReachedInputEnd = false
    private val pausedOutputIndexes = ArrayDeque<Pair<Int, Long>>() // 暂停时解出来的帧先压着：(index, pts)
    private var anchorSystemTimeNs = 0L  // 节流的锚点：这个系统时刻显示 anchorPresentationTimeUs 那一帧
    private var anchorPresentationTimeUs = -1L
    @Volatile var currentPositionUs = 0L
        private set
    var durationUs = 0L
        private set

    // 打开文件、选视频轨、建解码器。返回时长（微秒），失败返回 -1
    fun open(inputFile: File): Long {
        val newExtractor = MediaExtractor()
        return try {
            newExtractor.setDataSource(inputFile.absolutePath)
            val trackIndex = (0 until newExtractor.trackCount).firstOrNull { trackIndex ->
                newExtractor.getTrackFormat(trackIndex).getString(MediaFormat.KEY_MIME)?.startsWith("video/") == true
            } ?: throw IllegalArgumentException("没有视频轨")
            newExtractor.selectTrack(trackIndex)
            val format = newExtractor.getTrackFormat(trackIndex)
            durationUs = if (format.containsKey(MediaFormat.KEY_DURATION)) format.getLong(MediaFormat.KEY_DURATION) else 0L
            val newCodec = MediaCodec.createDecoderByType(format.getString(MediaFormat.KEY_MIME)!!)
            newCodec.setCallback(decoderCallback, playerHandler)
            newCodec.configure(format, outputSurface, null, 0) // 轨道 format 里的 csd-0/csd-1 就是 avcC 里的 SPS/PPS
            extractor = newExtractor
            codec = newCodec
            onStatus("打开 ${inputFile.name}：${format.getInteger(MediaFormat.KEY_WIDTH)}x${format.getInteger(MediaFormat.KEY_HEIGHT)}，" +
                "时长 ${durationUs / 1000} ms，解码器 ${newCodec.name}")
            durationUs
        } catch (error: Exception) { // 文件不是 MP4、没有 moov（录到一半被杀）等
            onStatus("打不开 ${inputFile.name}：$error")
            newExtractor.release()
            -1L
        }
    }

    fun play() = playerHandler.post {
        val currentCodec = codec ?: return@post
        if (isPlaying) return@post
        startCodecOnce(currentCodec)
        isPlaying = true
        resetAnchor()
        while (pausedOutputIndexes.isNotEmpty()) {
            val (index, presentationTimeUs) = pausedOutputIndexes.removeFirst()
            renderAt(currentCodec, index, presentationTimeUs)
        }
    }

    fun pause() = playerHandler.post { isPlaying = false }

    // 落到 positionUs 之前最近的关键帧（SEEK_TO_PREVIOUS_SYNC）。实际落点打到状态里
    fun seekTo(positionUs: Long) = playerHandler.post {
        val currentCodec = codec ?: return@post
        val currentExtractor = extractor ?: return@post
        currentExtractor.seekTo(positionUs, MediaExtractor.SEEK_TO_PREVIOUS_SYNC)
        val landedUs = currentExtractor.sampleTime
        pausedOutputIndexes.clear()     // flush 之后这些 index 都作废了
        hasReachedInputEnd = false
        if (hasCodecStarted) {
            currentCodec.flush()
            currentCodec.start()        // 异步模式下 flush 之后要再 start，解码器才会重新回调 onInputBufferAvailable
        }
        resetAnchor()
        currentPositionUs = landedUs
        onStatus("seek 到 ${positionUs / 1000} ms，实际落在关键帧 ${landedUs / 1000} ms")
    }

    fun release() = playerHandler.post {
        isPlaying = false
        try {
            codec?.stop()
        } catch (error: IllegalStateException) {
            Log.w(kTag, "stop 失败：$error")
        }
        codec?.release()
        extractor?.release()
        codec = null
        extractor = null
    }

    private var hasCodecStarted = false

    private fun startCodecOnce(currentCodec: MediaCodec) {
        if (hasCodecStarted) return
        currentCodec.start()
        hasCodecStarted = true
    }

    private fun resetAnchor() {
        anchorPresentationTimeUs = -1L
    }

    private fun renderAt(currentCodec: MediaCodec, index: Int, presentationTimeUs: Long) {
        if (anchorPresentationTimeUs < 0) {
            anchorPresentationTimeUs = presentationTimeUs
            anchorSystemTimeNs = System.nanoTime()
        }
        val renderTimeNs = anchorSystemTimeNs + (presentationTimeUs - anchorPresentationTimeUs) * 1000
        currentCodec.releaseOutputBuffer(index, renderTimeNs)
        currentPositionUs = presentationTimeUs
    }

    private val decoderCallback = object : MediaCodec.Callback() {
        override fun onInputBufferAvailable(mediaCodec: MediaCodec, index: Int) {
            val currentExtractor = extractor ?: return
            if (hasReachedInputEnd) return
            try {
                val inputBuffer = mediaCodec.getInputBuffer(index) ?: return
                val sampleSize = currentExtractor.readSampleData(inputBuffer, 0)
                if (sampleSize < 0) {
                    mediaCodec.queueInputBuffer(index, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM)
                    hasReachedInputEnd = true
                } else {
                    mediaCodec.queueInputBuffer(index, 0, sampleSize, currentExtractor.sampleTime, 0)
                    currentExtractor.advance()
                }
            } catch (error: IllegalStateException) {
                // seek 时 flush 之前已经排进消息队列的旧回调：index 已经作废，忽略
                Log.w(kTag, "忽略作废的输入 buffer $index：$error")
            }
        }

        override fun onOutputBufferAvailable(mediaCodec: MediaCodec, index: Int, info: MediaCodec.BufferInfo) {
            try {
                if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) {
                    mediaCodec.releaseOutputBuffer(index, false)
                    onStatus("播完了（最后一帧 ${currentPositionUs / 1000} ms）")
                    return
                }
                if (isPlaying) renderAt(mediaCodec, index, info.presentationTimeUs)
                else pausedOutputIndexes.addLast(index to info.presentationTimeUs)
            } catch (error: IllegalStateException) {
                Log.w(kTag, "忽略作废的输出 buffer $index：$error")
            }
        }

        override fun onOutputFormatChanged(mediaCodec: MediaCodec, format: MediaFormat) {
            Log.i(kTag, "解码输出格式：$format")
        }

        override fun onError(mediaCodec: MediaCodec, error: MediaCodec.CodecException) {
            onStatus("解码器出错：${error.diagnosticInfo}")
        }
    }

    companion object {
        private const val kTag = "Mp4Player"
    }
}
