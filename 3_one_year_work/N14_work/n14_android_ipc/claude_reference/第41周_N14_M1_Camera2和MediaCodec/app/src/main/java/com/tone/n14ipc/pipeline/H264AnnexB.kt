package com.tone.n14ipc.pipeline

// Annex-B 码流的小工具（纯 Kotlin，不依赖 android.*，JVM 单测能跑）
object H264AnnexB {
    const val kNalTypeIdr = 5
    const val kNalTypeSps = 7
    const val kNalTypePps = 8

    // 按 00 00 01 / 00 00 00 01 切开，返回每个 NAL（不带起始码）
    fun splitNalUnits(data: ByteArray): List<ByteArray> {
        val nalStarts = mutableListOf<Int>()
        var index = 0
        while (index + 3 <= data.size) {
            if (data[index].toInt() == 0 && data[index + 1].toInt() == 0 && data[index + 2].toInt() == 1) {
                nalStarts.add(index + 3)
                index += 3
            } else {
                index++
            }
        }
        return nalStarts.mapIndexed { startIndex, nalStart ->
            var nalEnd = if (startIndex + 1 < nalStarts.size) nalStarts[startIndex + 1] - 3 else data.size
            while (nalEnd > nalStart && data[nalEnd - 1].toInt() == 0 && startIndex + 1 < nalStarts.size) nalEnd--
            data.copyOfRange(nalStart, nalEnd)
        }.filter { it.isNotEmpty() }
    }

    fun getNalType(nal: ByteArray): Int = nal[0].toInt() and 0x1F

    // 开头是不是 Annex-B 起始码（回答第 41 周问题 4：MediaCodec 输出 Annex-B 还是 AVCC）
    fun startsWithStartCode(data: ByteArray): Boolean =
        (data.size >= 4 && data[0].toInt() == 0 && data[1].toInt() == 0 && data[2].toInt() == 0 && data[3].toInt() == 1) ||
            (data.size >= 3 && data[0].toInt() == 0 && data[1].toInt() == 0 && data[2].toInt() == 1)
}
