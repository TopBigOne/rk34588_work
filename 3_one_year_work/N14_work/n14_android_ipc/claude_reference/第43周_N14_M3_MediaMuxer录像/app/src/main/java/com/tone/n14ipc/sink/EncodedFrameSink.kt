package com.tone.n14ipc.sink

import android.media.MediaFormat
import com.tone.n14ipc.pipeline.EncodedFrame

// 编码器的下游：写文件（M1）、推 RTMP（M2）、写 MP4（M3）。三个方法都在编码器的回调线程里调
interface EncodedFrameSink {
    // 编码器开始输出前调一次：format 里有 csd-0（SPS）、csd-1（PPS）、宽高
    fun onOutputFormat(format: MediaFormat)
    fun onEncodedFrame(frame: EncodedFrame)
    fun close()
}
