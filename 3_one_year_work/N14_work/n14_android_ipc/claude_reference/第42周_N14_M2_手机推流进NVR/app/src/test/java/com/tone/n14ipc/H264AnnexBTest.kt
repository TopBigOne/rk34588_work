package com.tone.n14ipc

import com.tone.n14ipc.pipeline.H264AnnexB
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class H264AnnexBTest {
    private fun bytes(vararg values: Int) = ByteArray(values.size) { values[it].toByte() }

    @Test
    fun splitsCodecConfigIntoSpsAndPps() {
        // MediaCodec 的 CODEC_CONFIG buffer 长这样：00 00 00 01 SPS 00 00 00 01 PPS
        val codecConfig = bytes(0, 0, 0, 1, 0x67, 0x64, 0x00, 0x28, 0, 0, 0, 1, 0x68, 0xEE, 0x3C, 0x80)
        val nalUnits = H264AnnexB.splitNalUnits(codecConfig)
        assertEquals(2, nalUnits.size)
        assertEquals(H264AnnexB.kNalTypeSps, H264AnnexB.getNalType(nalUnits[0]))
        assertEquals(4, nalUnits[0].size)
        assertEquals(H264AnnexB.kNalTypePps, H264AnnexB.getNalType(nalUnits[1]))
        assertTrue(H264AnnexB.startsWithStartCode(codecConfig))
    }

    @Test
    fun handlesThreeByteStartCodeAndTrailingZeros() {
        val frame = bytes(0, 0, 1, 0x65, 0x88, 0x00, 0, 0, 0, 1, 0x41, 0x9A)
        val nalUnits = H264AnnexB.splitNalUnits(frame)
        assertEquals(listOf(H264AnnexB.kNalTypeIdr, 1), nalUnits.map { H264AnnexB.getNalType(it) })
        // 65 88 00 后面跟着 00 00 00 01：NAL 的最后一个字节不会是 00（rbsp 结尾的停止位保证这点），
        // 所以这些 00 都属于字节流里的起始码 / 填充，切出来是 65 88
        assertEquals(2, nalUnits[0].size)
    }

    @Test
    fun avccIsNotAnnexB() {
        // AVCC：4 字节长度 + NAL，开头不是起始码
        assertFalse(H264AnnexB.startsWithStartCode(bytes(0, 0, 0, 4, 0x67, 0x64, 0x00, 0x28)))
    }
}
