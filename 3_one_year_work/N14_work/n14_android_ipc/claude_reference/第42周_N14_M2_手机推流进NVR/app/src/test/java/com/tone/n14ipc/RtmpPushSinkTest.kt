package com.tone.n14ipc

import com.tone.n14ipc.pipeline.EncodedFrame
import com.tone.n14ipc.pipeline.H264AnnexB
import com.tone.n14ipc.sink.RtmpPushSink
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.newSingleThreadContext
import kotlinx.coroutines.test.resetMain
import kotlinx.coroutines.test.setMain
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Test
import java.io.File

class RtmpPushSinkTest {
    @Test
    fun findsParameterSetsInAnnexB() {
        val data = byteArrayOf(0, 0, 0, 1, 0x67, 0x42, 0, 0x1F, 0, 0, 0, 1, 0x68, 0xCE.toByte(), 0, 0, 0, 1, 0x65, 0x11)
        val parameterSets = RtmpPushSink.findParameterSets(data)
        assertNotNull(parameterSets)
        assertEquals(H264AnnexB.kNalTypeSps, H264AnnexB.getNalType(parameterSets!!.first))
        assertEquals(H264AnnexB.kNalTypePps, H264AnnexB.getNalType(parameterSets.second))
    }

    // 集成测试：把 H.264 文件按 30 fps 推 n14.pushSeconds 秒（默认 10）到 SRS（test_on_mac.sh 同时用 ffmpeg 拉流检查）。没给地址就跳过
    @OptIn(ExperimentalCoroutinesApi::class, kotlinx.coroutines.DelicateCoroutinesApi::class)
    @Test
    fun pushesFileToRtmpServer() {
        val rtmpUrl = System.getProperty("n14.rtmpTestUrl").orEmpty()
        assumeTrue("没给 -Pn14RtmpTestUrl，跳过", rtmpUrl.isNotEmpty())
        val inputFile = File(System.getProperty("n14.testH264Path").orEmpty())
        assumeTrue("找不到 $inputFile", inputFile.isFile)
        val mainThreadContext = newSingleThreadContext("fake-main")
        Dispatchers.setMain(mainThreadContext) // RootEncoder 的连接回调走 Dispatchers.Main
        try {
            val data = inputFile.readBytes()
            val pushSeconds = System.getProperty("n14.pushSeconds")?.toIntOrNull() ?: 10
            val accessUnits = splitIntoAccessUnits(data, maxAccessUnitCount = pushSeconds * 30)
            val (sps, pps) = RtmpPushSink.findParameterSets(data)!!
            val statusMessages = mutableListOf<String>()
            var keyFrameRequestCount = 0
            val sink = RtmpPushSink(rtmpUrl, onNeedKeyFrame = { keyFrameRequestCount++ },
                onStatus = { synchronized(statusMessages) { statusMessages.add(it) }; println(it) })
            sink.startWithParameterSets(sps, pps, 1920, 1080)
            val connectDeadlineMs = System.currentTimeMillis() + 5000
            while (!sink.isConnected && System.currentTimeMillis() < connectDeadlineMs) Thread.sleep(20)
            assertTrue("5 秒内没连上 $rtmpUrl：$statusMessages", sink.isConnected)

            val startMs = System.currentTimeMillis()
            accessUnits.forEachIndexed { frameIndex, accessUnit ->
                val dueMs = startMs + frameIndex * 1000L / 30
                Thread.sleep(maxOf(0, dueMs - System.currentTimeMillis()))
                sink.onEncodedFrame(EncodedFrame(accessUnit.first, frameIndex * 1_000_000L / 30, accessUnit.second, false))
            }
            Thread.sleep(500)
            sink.close()
            println("RESULT sent=${sink.sentFrameCount} keyFrameRequests=$keyFrameRequestCount")
            assertEquals(accessUnits.size.toLong(), sink.sentFrameCount)
            assertEquals(1, keyFrameRequestCount) // 连上时要了一次关键帧
        } finally {
            Dispatchers.resetMain()
            mainThreadContext.close()
        }
    }

    // 文件 → 一帧一帧（Annex-B，带起始码），第二个值是“是不是关键帧”。新的一帧从 first_mb_in_slice == 0 的 slice、
    // 或者 slice 后面又出现 SPS/PPS/SEI/AUD 开始
    private fun splitIntoAccessUnits(data: ByteArray, maxAccessUnitCount: Int): List<Pair<ByteArray, Boolean>> {
        val accessUnits = mutableListOf<Pair<ByteArray, Boolean>>()
        val currentNalUnits = mutableListOf<ByteArray>()
        var hasSlice = false
        fun finish() {
            if (hasSlice) {
                val frameBytes = currentNalUnits.flatMap { listOf<Byte>(0, 0, 0, 1) + it.toList() }.toByteArray()
                accessUnits.add(frameBytes to currentNalUnits.any { H264AnnexB.getNalType(it) == H264AnnexB.kNalTypeIdr })
            }
            currentNalUnits.clear()
            hasSlice = false
        }
        for (nal in H264AnnexB.splitNalUnits(data)) {
            val nalType = H264AnnexB.getNalType(nal)
            val isSlice = nalType == 1 || nalType == 5
            val startsNewUnit = if (isSlice) nal.size > 1 && (nal[1].toInt() and 0x80) != 0 else nalType in 6..9
            if (startsNewUnit && hasSlice) {
                finish()
                if (accessUnits.size >= maxAccessUnitCount) return accessUnits
            }
            currentNalUnits.add(nal)
            hasSlice = hasSlice || isSlice
        }
        finish()
        return accessUnits.take(maxAccessUnitCount)
    }
}
