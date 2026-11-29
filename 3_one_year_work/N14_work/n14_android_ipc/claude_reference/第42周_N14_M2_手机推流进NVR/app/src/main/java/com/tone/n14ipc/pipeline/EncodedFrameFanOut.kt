package com.tone.n14ipc.pipeline

import android.media.MediaFormat
import com.tone.n14ipc.sink.EncodedFrameSink
import java.util.concurrent.CopyOnWriteArrayList

// 一路编码输出同时分给多个 sink（录像 + 推流）。编码器只认这一个 sink。
// 中途加进来的 sink：先补发一次 output format（它要 SPS/PPS），之后的帧照常分发；从第几帧开始要关键帧由 sink 自己管
class EncodedFrameFanOut : EncodedFrameSink {
    private val sinks = CopyOnWriteArrayList<EncodedFrameSink>() // 编码线程遍历、主线程增删
    @Volatile private var latestFormat: MediaFormat? = null
    @Volatile var frameCount = 0L
        private set
    @Volatile var keyFrameCount = 0L
        private set
    @Volatile var totalBytes = 0L
        private set

    val sinkCount: Int get() = sinks.size

    fun addSink(sink: EncodedFrameSink) {
        latestFormat?.let { sink.onOutputFormat(it) }
        sinks.add(sink)
    }

    // 拿掉并关闭。返回 false = 本来就不在
    fun removeSink(sink: EncodedFrameSink): Boolean {
        val isRemoved = sinks.remove(sink)
        if (isRemoved) sink.close()
        return isRemoved
    }

    override fun onOutputFormat(format: MediaFormat) {
        latestFormat = format
        sinks.forEach { it.onOutputFormat(format) }
    }

    override fun onEncodedFrame(frame: EncodedFrame) {
        if (!frame.isCodecConfig) {
            frameCount++
            if (frame.isKeyFrame) keyFrameCount++
        }
        totalBytes += frame.data.size
        sinks.forEach { it.onEncodedFrame(frame) }
    }

    override fun close() {
        sinks.forEach { it.close() }
        sinks.clear()
        latestFormat = null
    }
}
