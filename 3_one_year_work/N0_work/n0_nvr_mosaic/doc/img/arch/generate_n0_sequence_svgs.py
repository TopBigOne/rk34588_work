#!/usr/bin/env python3
"""生成 n0_nvr_mosaic 的 M1～M5 五张时序图 SVG（n0_m1_sequence.svg ～ n0_m5_sequence.svg）。

用法（在 n0_nvr_mosaic 目录下）：
    python3 doc/img/arch/generate_n0_sequence_svgs.py doc/img/arch

改图：每张图的内容在 build_m1 ～ build_m5 里，按时间顺序写，一行一个动作：
    s.section(文字)                      浅蓝横条，把过程分段
    s.msg(从哪列, 到哪列, 文字, ret=True) 箭头；ret=True 是返回值（灰色虚线）
    s.self_note(哪列, 文字, side="left")  黄色便签，这一列自己做的事；默认放在生命线右边
    s.gap(文字)                          灰色小字，表示省略了几圈
    s.loop_start(文字) / s.loop_end()   循环框，可以嵌套
列名、副标题、颜色在 Seq(...) 的 lanes 里；名字按 coding_style.md 3.14 用 Chunk / Packet / Frame / Mosaic。

改完要渲染检查有没有文字重叠、出框（Mac 上用 Chrome，宽高写 SVG 第一行里的 width、height）：
    "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" --headless --disable-gpu \\
        --hide-scrollbars --window-size=宽,高 --screenshot=out.png "file://$PWD/doc/img/arch/n0_m1_sequence.svg"
"""
import sys
from html import escape

FONT = "PingFang SC, Hiragino Sans GB, Microsoft YaHei, sans-serif"


def text_width(text, size):
    return sum(size if ord(ch) > 127 else size * 0.6 for ch in text)


class Seq:
    def __init__(self, title, subtitle, dataflow, lanes, width, lane_gap):
        self.title, self.subtitle, self.dataflow = title, subtitle, dataflow
        self.width = width
        self.lanes = {}
        self.lane_names = []
        for index, (key, line1, line2, color) in enumerate(lanes):
            x = 110 + index * lane_gap
            self.lanes[key] = (x, line1, line2, color)
            self.lane_names.append(key)
        self.body = []
        self.back = []  # 画在最底层：区段底色、循环框
        self.y = 174
        self.loop_stack = []

    def lx(self, key):
        return self.lanes[key][0]

    def label(self, x, y, text, size=13, color="#222", anchor="start", bold=False, bg=True):
        w = text_width(text, size)
        left = x if anchor == "start" else (x - w / 2 if anchor == "middle" else x - w)
        if bg:
            self.body.append(f'<rect x="{left - 3:.0f}" y="{y - size:.0f}" width="{w + 6:.0f}" height="{size + 5}" fill="#ffffff"/>')
        weight = ' font-weight="bold"' if bold else ""
        self.body.append(f'<text x="{x:.0f}" y="{y:.0f}" font-size="{size}" text-anchor="{anchor}" fill="{color}"{weight}>{escape(text)}</text>')

    def msg(self, src, dst, text, ret=False):
        self.y += 34
        x1, x2 = self.lx(src), self.lx(dst)
        color = "#888" if ret else "#2c6fb0"
        dash = ' stroke-dasharray="6,4"' if ret else ""
        marker = "arrowGray" if ret else "arrow"
        end = x2
        self.body.append(f'<line x1="{x1}" y1="{self.y}" x2="{end}" y2="{self.y}" stroke="{color}" stroke-width="1.6"{dash} marker-end="url(#{marker})"/>')
        left = min(x1, x2)
        self.label(left + 8, self.y - 6, text, color="#555" if ret else "#222")

    def self_note(self, key, text, side="right"):
        self.y += 30
        x = self.lx(key)
        w = text_width(text, 12) + 12
        left = x + 10 if side == "right" else x - 10 - w
        self.body.append(f'<rect x="{left:.0f}" y="{self.y - 15}" width="{w:.0f}" height="22" rx="3" fill="#fff8dc" stroke="#d9b84a"/>')
        self.body.append(f'<text x="{left + 6:.0f}" y="{self.y + 1}" font-size="12" fill="#5a4500">{escape(text)}</text>')

    def gap(self, text):
        self.y += 30
        self.label(self.width / 2, self.y, text, size=12, color="#888", anchor="middle")

    def section(self, text):
        self.y += 44
        self.back.append(f'<rect x="10" y="{self.y - 20}" width="{self.width - 20}" height="28" fill="#eef3f9"/>')
        self.body.append(f'<text x="22" y="{self.y}" font-size="14" font-weight="bold" fill="#1f4e79">{escape(text)}</text>')

    def loop_start(self, text, color="#7a5ea8"):
        self.y += 36
        self.loop_stack.append((self.y - 18, text, color))

    def loop_end(self):
        self.y += 14
        top, text, color = self.loop_stack.pop()
        depth = len(self.loop_stack)
        left, right = 24 + depth * 10, self.width - 24 - depth * 10
        self.back.append(f'<rect x="{left}" y="{top}" width="{right - left}" height="{self.y - top}" fill="none" stroke="{color}" stroke-width="1.4" rx="4"/>')
        w = text_width(text, 12) + 14
        self.back.append(f'<path d="M{left},{top} h{w:.0f} v16 l-8,8 h-{w - 8:.0f} z" fill="{color}"/>')
        self.back.append(f'<text x="{left + 6}" y="{top + 16}" font-size="12" fill="#ffffff" font-weight="bold">{escape(text)}</text>')

    def render(self, path):
        height = self.y + 40
        out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{self.width}" height="{height}" viewBox="0 0 {self.width} {height}" font-family="{FONT}">',
               f'<rect x="0" y="0" width="{self.width}" height="{height}" fill="#ffffff"/>',
               '<defs>',
               '<marker id="arrow" markerWidth="10" markerHeight="10" refX="10" refY="5" orient="auto" markerUnits="userSpaceOnUse"><path d="M0,0 L10,5 L0,10 z" fill="#2c6fb0"/></marker>',
               '<marker id="arrowGray" markerWidth="10" markerHeight="10" refX="10" refY="5" orient="auto" markerUnits="userSpaceOnUse"><path d="M0,0 L10,5 L0,10 z" fill="#888"/></marker>',
               '</defs>',
               f'<text x="{self.width / 2}" y="32" font-size="20" font-weight="bold" text-anchor="middle" fill="#222">{escape(self.title)}</text>',
               f'<text x="{self.width / 2}" y="56" font-size="13" text-anchor="middle" fill="#555">{escape(self.subtitle)}</text>',
               f'<text x="{self.width / 2}" y="80" font-size="13" font-weight="bold" text-anchor="middle" fill="#a0522d">{escape(self.dataflow)}</text>']
        out += self.back
        for key in self.lane_names:
            x, line1, line2, color = self.lanes[key]
            out.append(f'<line x1="{x}" y1="148" x2="{x}" y2="{height - 20}" stroke="#bbb" stroke-width="1.2" stroke-dasharray="4,4"/>')
            out.append(f'<rect x="{x - 95}" y="100" width="190" height="48" rx="6" fill="{color}" stroke="#666"/>')
            out.append(f'<text x="{x}" y="120" font-size="14" font-weight="bold" text-anchor="middle" fill="#222">{escape(line1)}</text>')
            out.append(f'<text x="{x}" y="139" font-size="10.5" text-anchor="middle" fill="#444">{escape(line2)}</text>')
        out += self.body
        out.append('</svg>')
        with open(path, "w", encoding="utf-8") as f:
            f.write("\n".join(out) + "\n")


def build_m1(path):
    s = Seq("M1 时序图：一路解码从 open 到结束",
            "4 路各走一遍这张图，互不相干；源码 app/m1_decode_channels.cpp、pipeline/decode_stage.cpp、decoder/mpp_decoder.cpp、source/stream_file_reader.cpp",
            "数据：文件 →（read）Chunk：64 KB 字节，不管帧边界 →（put）Packet：压缩码流 MppPacket →（解码器吐出）Frame：解码后的画面 MppFrame",
            [("A", "主线程", "runM1DecodeChannels", "#e8e8e8"),
             ("B", "chN 解码线程", "decodeChannelToEnd", "#eef6ee"),
             ("C", "DecodeStage", "decodeNextFrame：交出一个 Frame", "#e3eefa"),
             ("D", "StreamFileReader", "readChunk：读出 Chunk", "#f3ecf9"),
             ("E", "MppDecoder", "收 Packet，吐 Frame", "#fdf0e0"),
             ("F", "MPP 库", "硬件解码器", "#f6e3e3")],
            width=1360, lane_gap=200)
    s.section("① 打开（主线程里，ch0～ch3 依次做）")
    s.self_note("A", "4 路输入（app_config.h 的 kChannelInputs）：")
    s.self_note("A", "ch0 /userdata/av/aaa.264、ch2 /userdata/av/main_1080p.h264：MPP_VIDEO_CodingAVC（H.264）")
    s.self_note("A", "ch1 /userdata/av/out_720p.h265、ch3 /userdata/av/out.h265：MPP_VIDEO_CodingHEVC（H.265）")
    s.self_note("A", "make_unique<DecodeStage>()")
    s.msg("A", "C", "open(streamPath, codingType, \"chN\")")
    s.msg("C", "D", "reader.open(streamPath)")
    s.self_note("D", "fopen(streamPath, \"rb\")；chunkSizeBytes = 64 * 1024（默认参数）")
    s.msg("D", "C", "true / false（打不开：LOGE 原因）", ret=True)
    s.self_note("C", "&& 短路：文件打不开就不建解码器，直接返回 false")
    s.msg("C", "E", "decoder.open(codingType, \"chN\")")
    s.msg("E", "F", "mpp_create(&decoderCtx, &decoderApi)")
    s.msg("E", "F", "mpp_init(decoderCtx, MPP_CTX_DEC, codingType)")
    s.msg("E", "F", "mpp_dec_cfg_init、control MPP_DEC_GET_CFG")
    s.self_note("E", "mpp_dec_cfg_set_u32(decoderCfg, \"base:split_parse\", 1)", side="left")
    s.msg("E", "F", "control MPP_DEC_SET_CFG")
    s.self_note("F", "split_parse：解码器自己找帧边界", side="left")
    s.msg("E", "C", "true / false（哪一步不是 MPP_OK 就 false）", ret=True)
    s.msg("C", "A", "true / false", ret=True)
    s.self_note("A", "false：return 1（已建好的 DecodeStage 随 vector 析构）；true：push_back，开下一路")

    s.section("② 起线程（主线程）")
    s.msg("A", "B", "decodeThreads.emplace_back × 4：每个线程跑 decodeChannelToEnd")
    s.self_note("B", "startMs = getNowMs()")
    s.self_note("A", "for 每个线程 join：等 4 个线程都结束（这期间什么都不做）")

    s.section("③ 解码（在 chN 线程里）：decodeNextFrame 每调用一次交出一帧")
    s.loop_start("loop：decodeChannelToEnd 的 while(true)，直到 EndOfStream 或 Error")
    s.msg("B", "C", "decodeNextFrame(decodedFramePtr)")
    s.loop_start("loop：decodeNextFrame 的 while(true)，每圈先看 isOutputEos，再 (a) 取 → (b) 读 → (c) 送", color="#b0662c")
    s.msg("C", "E", "(a) takeFrame(takenFramePtr)")
    s.msg("E", "F", "decode_get_frame（不阻塞）")
    s.msg("F", "E", "MPP_OK，rawFrame = nullptr", ret=True)
    s.msg("E", "C", "NoFrameYet", ret=True)
    s.self_note("C", "(b) hasPendingChunk 和 isInputEos 都是 false 才读")
    s.msg("C", "D", "readChunk(pendingChunk, isLastChunk)")
    s.self_note("D", "fread 一块 64 KB：可能是半帧，也可能有好几帧")
    s.msg("D", "C", "true，isLastChunk = false", ret=True)
    s.self_note("C", "hasPendingChunk = true")
    s.msg("C", "E", "(c) putPacket(pendingChunk, isEos = false)")
    s.self_note("E", "mpp_packet_init：把 Chunk 包成 MppPacket（只记地址和长度，不拷贝）", side="left")
    s.msg("E", "F", "decode_put_packet（收下时 MPP 拷一份）")
    s.msg("F", "E", "MPP_OK / MPP_ERR_BUFFER_FULL", ret=True)
    s.msg("E", "C", "Accepted / Full", ret=True)
    s.self_note("C", "Accepted：hasPendingChunk = false，continue 马上下一圈")
    s.self_note("C", "Full：pendingChunk 留着，usleep(1000) 睡 1 ms，下一圈重送同一块")
    s.gap("…… (a)(b)(c) 转几圈，MPP 解析到 SPS ……")
    s.msg("C", "E", "(a) takeFrame")
    s.msg("E", "F", "decode_get_frame")
    s.msg("F", "E", "info change 帧：宽高、stride、buf_size，没有画面", ret=True)
    s.self_note("E", "prepareBufferGroupForInfoChange：LOGI 宽高、stride、buf_size", side="left")
    s.self_note("E", "mpp_buffer_group_get_internal(DRM)；limit_config：每块 buf_size，最多 24 块", side="left")
    s.msg("E", "F", "control MPP_DEC_SET_EXT_BUF_GROUP")
    s.msg("E", "F", "control MPP_DEC_SET_INFO_CHANGE_READY")
    s.self_note("E", "continue：info change 帧释放，接着取", side="left")
    s.msg("E", "F", "decode_get_frame")
    s.msg("F", "E", "rawFrame = nullptr", ret=True)
    s.msg("E", "C", "NoFrameYet", ret=True)
    s.gap("…… 继续 (b)(c) 送码流，硬件开始真正解码 ……")
    s.msg("C", "E", "(a) takeFrame")
    s.msg("E", "F", "decode_get_frame")
    s.msg("F", "E", "MppFrame：解码后的画面（buffer 在 DRM 组里）", ret=True)
    s.msg("E", "C", "GotFrame（Frame 在 takenFramePtr 里）", ret=True)
    s.self_note("C", "mpp_frame_get_eos：有 eos 标志就 isOutputEos = true")
    s.self_note("C", "errinfo 或 discard 不为 0：errorFrameCount++，LOGW，continue 跳过这帧")
    s.self_note("C", "有 buffer：decodedFrameCount++，decodedFramePtr = move(takenFramePtr)")
    s.loop_end()
    s.msg("C", "B", "Frame（在 decodedFramePtr 里）", ret=True)
    s.self_note("B", "这帧不保存：decodedFramePtr 这一圈结束就析构 → buffer 还回解码器的组（最多 24 块）")
    s.loop_end()

    s.section("④ 码流结束（正常结束）")
    s.msg("C", "D", "readChunk(pendingChunk, isLastChunk)")
    s.msg("D", "C", "读不满 64 KB（可能 0 字节）→ isLastChunk = true", ret=True)
    s.self_note("C", "isInputEos = true：以后不再读文件")
    s.msg("C", "E", "putPacket(pendingChunk, isEos = true)")
    s.self_note("E", "mpp_packet_set_eos，再 decode_put_packet", side="left")
    s.gap("…… 解码器把缓存的帧全部吐出来，最后一帧带 eos 标志 ……")
    s.msg("E", "C", "GotFrame（带 eos 标志）", ret=True)
    s.self_note("C", "isOutputEos = true；这帧有 buffer 就照常 return Frame")
    s.self_note("C", "没有 buffer：没东西可读可送，usleep 1 ms，这次调用里直接进下一圈")
    s.msg("B", "C", "decodeNextFrame（上一帧交出去了，再调一次）")
    s.self_note("C", "while 开头 isOutputEos 为 true → return EndOfStream")
    s.msg("C", "B", "EndOfStream", ret=True)
    s.self_note("B", "isDecodeEndedOk = true，break；elapsedMs = getNowMs() - startMs")
    s.msg("B", "A", "线程函数返回（join 返回）", ret=True)

    s.section("⑤ 出错（不正常结束，任何一圈都可能）")
    s.self_note("C", "takeFrame 返回 Error / readChunk 返回 false / putPacket 返回 Error（原因已打印）")
    s.msg("C", "B", "Error", ret=True)
    s.self_note("B", "isDecodeEndedOk = false，break；elapsedMs 照样记下")
    s.msg("B", "A", "线程函数返回（join 返回）", ret=True)

    s.section("⑥ 打印、析构（主线程，4 个线程都 join 完）")
    s.self_note("A", "elapsedMs = 4 路的总用时")
    s.msg("A", "C", "getDecodedFrameCount / getErrorFrameCount / getReadBytes")
    s.msg("C", "A", "正常帧数、错误帧数、读入字节数", ret=True)
    s.self_note("A", "每路一行 LOGI：文件路径、解完 / 出错、正常帧、错误帧、读入字节、用时 ms")
    s.self_note("A", "LOGI \"4 路全部结束，总用时\"；有一路出错或错误帧 > 0 就 return 1，否则 return 0")
    s.msg("A", "C", "函数返回：decodeStagePtrs 析构，每个 DecodeStage 跟着析构")
    s.msg("C", "E", "~MppDecoder")
    s.msg("E", "F", "mpp_dec_cfg_deinit、mpp_destroy")
    s.self_note("E", "析构函数体执行完，成员 bufferGroupPtr 析构 → mpp_buffer_group_put", side="left")
    s.msg("C", "D", "~StreamFileReader：filePtr 析构 → fclose")
    s.render(path)


def build_m2(path):
    """M2 自己画全：不引用别的里程碑的图（2026-12-10 用户定，见 memory/feedback_svg_single_milestone.md）"""
    s = Seq("M2 时序图：4 个解码线程放帧，主线程用 RGA 拼 2×2 大图，第 30、300 张存成 .yuv",
            "源码 app/m2_compose_mosaic.cpp、app/channel_helpers.cpp、pipeline/decode_channel.cpp、pipeline/mosaic_compose_stage.cpp、rga/rga_compositor.cpp、sink/nv12_file_writer.cpp",
            "数据：文件 →（读 64 KB）Chunk → 解码成 Frame → 排进 FrameQueue → RGA 贴成 Mosaic（2×2 大图，NV12）→ 第 30、300 张写进 mosaic_m2_snapshots.yuv",
            [("A", "chN 解码线程", "DecodeChannel::runDecodeLoop", "#eef6ee"),
             ("B", "FrameQueue", "排的是 Frame，每路最多 4 个", "#e3eefa"),
             ("C", "主线程", "runM2ComposeMosaic", "#e8e8e8"),
             ("D", "MosaicComposeStage", "每次交出一张 Mosaic", "#f3ecf9"),
             ("E", "RGA", "resizeNv12IntoRectByRga", "#fdf0e0"),
             ("F", "Nv12FileWriter", "writePicture：存 NV12 原始数据", "#f6e3e3")],
            width=1420, lane_gap=200)

    s.section("① 打开（主线程，按代码顺序）")
    s.msg("C", "A", "openAllChannels：new DecodeChannel(i, 4) 再 open(streamPath, codingType)，ch0～ch3")
    s.self_note("A", "ch0 aaa.264（H.264）、ch1 out_720p.h265（H.265）、ch2 main_1080p.h264（H.264）、ch3 out.h265（H.265）")
    s.self_note("A", "fopen(\"rb\")，每次读 64 KB；mpp_create、mpp_init(DEC)、split_parse = 1（解码器自己找帧边界）")
    s.self_note("C", "4 路都 open 成功才往下走；有一路失败就 return 1")
    s.msg("C", "D", "composeStage.open(1920, 1080, 2 列, 2 行, 4 路)")
    s.self_note("D", "从 DRM 组申请一块大图 buffer（stride 1920×1088）；CPU 涂黑：Y 全写 16，UV 全写 128")
    s.self_note("D", "每格 960×540：ch0 左上 (0,0)、ch1 右上 (960,0)、ch2 左下 (0,540)、ch3 右下 (960,540)")
    s.msg("C", "F", "snapshotFileWriter.open(\"/userdata/av/mosaic_m2_snapshots.yuv\")")
    s.self_note("F", "fopen(\"wb\")", side="left")
    s.self_note("C", "startMs = getNowMs()：从这里开始计时")
    s.msg("C", "A", "std::thread × 4：channel.runDecodeLoop()")

    s.section("② 解码线程：生产者（4 个线程同时跑，和主线程也同时跑）")
    s.self_note("A", "pthread_setname_np 给线程起名 chN，打印 TID")
    s.loop_start("loop：runDecodeLoop 里的 while (true)，直到 EndOfStream 或出错")
    s.self_note("A", "decodeStage.decodeNextFrame：每圈 先取帧 decode_get_frame（不阻塞）→ 没有就读 64 KB → decode_put_packet")
    s.self_note("A", "  第一次取到 info change：建 DRM buffer 组（最多 24 块），SET_EXT_BUF_GROUP、INFO_CHANGE_READY")
    s.self_note("A", "  这一圈什么进展都没有：usleep 1 ms 再来；取到一帧画面就交出来")
    s.msg("A", "B", "push(std::move(decodedFramePtr))：帧的所有权交给队列")
    s.self_note("B", "已经排了 4 帧就睡着等（notFull），主线程取走一帧才放得进")
    s.loop_end()

    s.section("③ 主线程：每圈拼一张，抽两张存文件（runComposeSnapshotLoop 里的 while (true)）")
    s.loop_start("loop：直到 AllChannelsEnded")
    s.msg("C", "D", "composeNextMosaic(channelPtrs)")
    s.loop_start("loop：ch0～ch3 依次，已经结束的路跳过（格子停在最后一帧）", color="#b0662c")
    s.msg("D", "B", "pop（队列空了就睡着等 notEmpty）")
    s.msg("B", "D", "Frame（所有权从队列交给拼图段）", ret=True)
    s.self_note("D", "fillNv12Picture：从帧里读出 buffer、宽高、这一帧自己的 stride，不拷像素")
    s.msg("D", "E", "resizeNv12IntoRectByRga(decodedPicture, mosaicPicture, getCellRect(channelIndex))")
    s.self_note("E", "improcess(IM_SYNC)：整帧缩成 960×540，写进大图 buffer 的这一格")
    s.self_note("E", "源图按它自己的 stride 读（ch3 是 2304×1080），格子外的像素不动")
    s.msg("E", "D", "true（返回时已经写完）", ret=True)
    s.self_note("D", "drawnFrameCount++；decodedFramePtr 析构 → buffer 还回那一路解码器的组")
    s.loop_end()
    s.msg("D", "C", "Mosaic（composedMosaicCount++）", ret=True)
    s.self_note("C", "mosaicIndex = getComposedMosaicCount() − 1；isSnapshotMosaic：只有 30、300 两张要存")
    s.msg("C", "F", "writePicture(composeStage.getMosaicPicture())")
    s.self_note("F", "mpp_buffer_get_ptr 拿 CPU 地址；sync_begin（读到 RGA 写进内存的新数据）", side="left")
    s.self_note("F", "Y 写 1080 行；UV 从第 1088 行开始写 540 行；每行 1920 字节", side="left")
    s.self_note("F", "sync_end；writtenFrameCount++；每张 3110400 字节，不带文件头", side="left")
    s.msg("F", "C", "true", ret=True)
    s.self_note("C", "打印“存下第 N 张大图”")
    s.self_note("C", "大图 buffer 只有一块：下一圈接着在它上面贴，这一圈没贴的格子保持原来的画面")
    s.loop_end()

    s.section("④ 结束：4 路都解完")
    s.self_note("A", "decodeNextFrame：读到文件末尾 → 送带 EOS 的包 → 解码器吐完缓存的帧")
    s.msg("A", "B", "EndOfStream → closeInput()（不会再放帧了）")
    s.self_note("A", "isDecodeLoopEndedOk = true，线程函数返回")
    s.msg("D", "B", "pop")
    s.msg("B", "D", "EndOfStream（队列也空了）", ret=True)
    s.self_note("D", "这一路 isChannelEnded = true，格子停在最后一帧（实测 ch2、ch3 只有 60 帧，最先停）")
    s.gap("…… ch0、ch1 贴完第 1803 帧，也 pop 到 EndOfStream ……")
    s.self_note("D", "这一圈一个格子都没贴（hasDrawnAnyCell = false）")
    s.msg("D", "C", "AllChannelsEnded", ret=True)
    s.msg("C", "A", "join 4 个线程")
    s.self_note("C", "checkAndPrintChannelResults：每路 解码正常、错误帧 0、贴进大图的帧数 = 解出的帧数，才算通过")
    s.self_note("C", "打印：拼了几张、用时、几张/秒；存了几张")
    s.self_note("C", "实测 2026-11-17：拼 1803 张，7164 ms（251.7 张/秒）；存 2 张，文件 6220800 字节")
    s.self_note("C", "函数返回，析构和创建顺序相反：Nv12FileWriter（fclose）→ 拼图段（放掉大图 buffer）→ 4 路通道")
    s.gap("出错时：拼图返回 Error / Aborted 或 writePicture 失败 → abortAllChannels：每个队列 abort，叫醒卡在 push / pop 里的线程，join 才不会卡死")
    s.gap("解码出错时：解码线程 abort 自己的队列 → 主线程 pop 到 Aborted → composeNextMosaic 返回 Aborted，走上面这条")
    s.render(path)


def build_m3(path):
    """M3 自己画全：不引用别的里程碑的图（2026-12-10 用户定，见 memory/feedback_svg_single_milestone.md）"""
    s = Seq("M3 时序图：4 个解码线程放帧，主线程拼一张、编一张，写进 mosaic.h265",
            "源码 app/m3_encode_mosaic.cpp、pipeline/decode_channel.cpp、pipeline/mosaic_compose_stage.cpp、pipeline/encode/encode_stage.cpp、encoder/mpp_encoder.cpp",
            "数据：文件 →（读 64 KB）Chunk → 解码成 Frame → 排进 FrameQueue → RGA 贴成 Mosaic（2×2 大图，NV12）→ 编码成 Packet（H.265）→ 写进 mosaic.h265",
            [("A", "chN 解码线程", "DecodeChannel::runDecodeLoop", "#eef6ee"),
             ("B", "FrameQueue", "排的是 Frame，每路最多 4 个", "#e3eefa"),
             ("C", "主线程", "runMosaicEncodePipeline", "#e8e8e8"),
             ("D", "MosaicComposeStage", "每次交出一张 Mosaic", "#f3ecf9"),
             ("E", "RGA", "resizeNv12IntoRectByRga", "#fdf0e0"),
             ("F", "EncodeStage", "编码 + 写文件", "#fde8d8"),
             ("G", "MppEncoder", "收 Mosaic，吐 Packet", "#f6e3e3"),
             ("H", "StreamFileWriter", "writeBytes：写字节", "#e0f4f4")],
            width=1560, lane_gap=190)

    s.section("① 打开（主线程，按代码顺序）")
    s.msg("C", "A", "openAllChannels：new DecodeChannel(i, 4) 再 open(streamPath, codingType)，ch0～ch3")
    s.self_note("A", "fopen(\"rb\")，每次读 64 KB；mpp_create、mpp_init(DEC)、split_parse = 1（解码器自己找帧边界）")
    s.self_note("C", "4 路都 open 成功才往下走；有一路失败就 return 1")
    s.msg("C", "D", "composeStage.open(1920, 1080, 2 列, 2 行, 4 路)")
    s.self_note("D", "从 DRM 组申请一块大图 buffer（stride 1920×1088），整张涂黑")
    s.self_note("C", "encoderConfig 的宽高、stride 直接取大图的（1920×1080，stride 1920×1088）")
    s.msg("C", "F", "encodeStage.open(encoderConfig, \"/userdata/av/mosaic.h265\")")
    s.msg("F", "H", "writer.open(outputPath)")
    s.self_note("H", "fopen(\"wb\")", side="left")
    s.msg("F", "G", "encoder.open(config)")
    s.self_note("G", "mpp_create、mpp_init(ENC, HEVC)；prep 宽高 stride、rc CBR 4 Mbps、30 fps、GOP 60", side="left")
    s.msg("F", "G", "takeStreamHeader")
    s.self_note("G", "control MPP_ENC_GET_HDR_SYNC", side="left")
    s.msg("G", "F", "码流头 Packet（VPS / SPS / PPS）", ret=True)
    s.msg("F", "H", "writeBytes(码流头)：写在文件最前面")
    s.msg("C", "A", "std::thread × 4：channel.runDecodeLoop()")

    s.section("② 解码线程：生产者（4 个线程同时跑，和主线程也同时跑）")
    s.loop_start("loop：runDecodeLoop，直到 EndOfStream 或出错")
    s.self_note("A", "decodeStage.decodeNextFrame：每圈 先取帧 decode_get_frame（不阻塞）→ 没有就读 64 KB → decode_put_packet")
    s.self_note("A", "  第一次取到 info change：建 DRM buffer 组（最多 24 块），SET_EXT_BUF_GROUP、INFO_CHANGE_READY")
    s.self_note("A", "  这一圈什么进展都没有：usleep 1 ms 再来；取到一帧画面就交出来")
    s.msg("A", "B", "push(std::move(decodedFramePtr))")
    s.self_note("B", "已经排了 4 帧就睡着等（notFull），主线程取走一帧才放得进")
    s.loop_end()

    s.section("③ 主线程：每圈拼一张、编一张（runComposeEncodeLoop 里的 while (true)）")
    s.loop_start("loop：直到 AllChannelsEnded")
    s.msg("C", "D", "composeNextMosaic(channelPtrs)")
    s.loop_start("loop：ch0～ch3 依次，已经结束的路跳过（格子停在最后一帧）", color="#b0662c")
    s.msg("D", "B", "pop（队列空了就睡着等 notEmpty）")
    s.msg("B", "D", "Frame（所有权从队列交给拼图段）", ret=True)
    s.self_note("D", "fillNv12Picture：从帧里读出 buffer、宽高、stride，不拷像素")
    s.msg("D", "E", "resize 到格子 getCellRect(channelIndex)")
    s.self_note("E", "improcess(IM_SYNC)：缩成 960×540 写进大图 buffer 的这个格子，返回时已写完")
    s.self_note("D", "drawnFrameCount++；帧析构 → buffer 还回那一路解码器的组")
    s.loop_end()
    s.msg("D", "C", "Mosaic（composedMosaicCount++）", ret=True)
    s.msg("C", "F", "encodePicture(composeStage.getMosaicPicture())")
    s.msg("F", "G", "encode(mosaicPicture.mppBuf, encodedPacket, false)")
    s.self_note("G", "大图 buffer 包成 MppFrame（不拷像素）", side="left")
    s.self_note("G", "encode_put_frame：阻塞到硬件读完大图", side="left")
    s.self_note("G", "encode_get_packet：阻塞到这一帧编完，拷出码流", side="left")
    s.msg("G", "F", "encodedPacket（H.265 压缩码流）", ret=True)
    s.msg("F", "H", "writeBytes(encodedPacket.data)")
    s.msg("F", "C", "true", ret=True)
    s.self_note("C", "大图 buffer 只有一块：encodePicture 返回时编码器已经读完，下一圈才再往里贴")
    s.loop_end()

    s.section("④ 结束：4 路都解完，排空编码器")
    s.self_note("A", "decodeNextFrame：读到文件末尾 → 送带 EOS 的包 → 解码器吐完缓存的帧")
    s.msg("A", "B", "EndOfStream → closeInput()（不会再放帧了）")
    s.self_note("A", "线程函数返回")
    s.msg("D", "B", "pop")
    s.msg("B", "D", "EndOfStream（队列也空了）", ret=True)
    s.self_note("D", "这一路标记结束；4 路都结束时，这一圈一个格子都没贴")
    s.msg("D", "C", "AllChannelsEnded", ret=True)
    s.msg("C", "F", "drainEncoder")
    s.loop_start("loop：最多 kDrainTryCount = 30 次，拿到带 EOS 标志的包就停", color="#b0662c")
    s.msg("F", "G", "encode(nullptr, encodedPacket, isEos = true)")
    s.msg("G", "F", "剩下的码流；最后一包带 EOS 标志", ret=True)
    s.msg("F", "H", "writeBytes")
    s.loop_end()
    s.msg("C", "A", "join 4 个线程")
    s.self_note("C", "checkAndPrintChannelResults；打印：拼了几张、编了几帧、写了多少字节")
    s.self_note("C", "析构和创建顺序相反：EncodeStage（mpp_destroy、fclose）→ 拼图段 → 4 路通道")
    s.gap("出错时：拼图返回 Error / Aborted 或 encodePicture 失败 → abortAllChannels：每个队列 abort，叫醒卡在 push / pop 里的线程，join 才不会卡死")
    s.render(path)


def build_m4(path):
    """M4 自己画全：不引用别的里程碑的图（2026-12-10 用户定，见 memory/feedback_svg_single_milestone.md）"""
    s = Seq("M4 时序图：程序把大图编成 H.265 写进 FIFO，gst 从另一头读出来硬解、显示到屏幕",
            "源码 app/m4_show_mosaic.cpp：runM4EncodeMosaicToFifo → runMosaicEncodePipeline(kM4FifoPath)；脚本 run_m4_on_board_with_mac.sh；两个进程同时跑",
            "数据：4 路文件 → 解码成 Frame → FrameQueue → RGA 贴成 Mosaic → 编码成 Packet（H.265）→ 字节写进 FIFO → filesrc 读字节 → h265parse 切帧 → mppvideodec 硬解 → 上屏",
            [("A", "运行脚本", "run_m4_on_board_with_mac.sh", "#e8e8e8"),
             ("B", "屏幕", "weston", "#f6e3e3"),
             ("C", "gst-launch-1.0", "读 FIFO、切帧、硬解、上屏", "#eef6ee"),
             ("D", "FIFO", "/tmp/n0_mosaic.fifo", "#e3eefa"),
             ("E", "EncodeStage", "MppEncoder + StreamFileWriter", "#fde8d8"),
             ("F", "主线程", "runMosaicEncodePipeline", "#e8e8e8"),
             ("G", "MosaicComposeStage", "每次交出一张 Mosaic（用 RGA）", "#f3ecf9"),
             ("H", "FrameQueue", "排的是 Frame，每路最多 4 个", "#e3eefa"),
             ("I", "chN 解码线程", "DecodeChannel::runDecodeLoop", "#eef6ee")],
            width=1640, lane_gap=178)

    s.section("⓪ Mac 上（脚本前半段）")
    s.self_note("A", "cmake --build 交叉编译 → adb push 到板子 /tmp/CLion/run → adb shell 执行下面这段板子上的脚本")

    s.section("① 板子上准备：建 FIFO，先起 gst，再起我们的程序")
    s.msg("A", "D", "rm -f；mkfifo /tmp/n0_mosaic.fifo")
    s.self_note("D", "命名管道：一个进程写、另一个进程读，数据不落盘")
    s.msg("A", "C", "后台起 gst-launch-1.0 filesrc location=FIFO ! h265parse ! mppvideodec ! waylandsink")
    s.self_note("C", "XDG_RUNTIME_DIR=/var/run、WAYLAND_DISPLAY=wayland-0：找到 weston；日志写进 /tmp/n0_gst.log")
    s.msg("C", "D", "filesrc 以读方式打开 FIFO")
    s.self_note("D", "还没有写的一方：读端卡在 open 里等")
    s.msg("A", "F", "后台起程序：n0_nvr_mosaic m4（LD_LIBRARY_PATH=/userdata/mpp_build/lib）")
    s.self_note("A", "之后每秒查一次两个进程：gst 先退出了，就杀掉程序（不然程序会永远卡在打开 FIFO 上）")

    s.section("② 程序打开（主线程，按代码顺序）")
    s.msg("F", "I", "openAllChannels：4 路各 new DecodeChannel(i, 4) 再 open")
    s.self_note("I", "fopen(\"rb\")，每次读 64 KB；mpp_create、mpp_init(DEC)、split_parse = 1", side="left")
    s.msg("F", "G", "composeStage.open(1920, 1080, 2 列, 2 行, 4 路)")
    s.self_note("G", "从 DRM 组申请一块大图 buffer（stride 1920×1088），整张涂黑")
    s.msg("F", "E", "encodeStage.open(encoderConfig, kM4FifoPath)")
    s.self_note("E", "宽高、stride 取大图的；mpp_create、mpp_init(ENC, HEVC)，CBR 4 Mbps、30 fps、GOP 60")
    s.msg("E", "D", "StreamFileWriter：fopen(\"wb\") 打开 FIFO")
    s.self_note("D", "读、写两头都打开了，双方的 open 才返回")
    s.msg("E", "D", "writeBytes(码流头 VPS / SPS / PPS)")
    s.msg("D", "C", "filesrc 读到码流头", ret=True)
    s.msg("F", "I", "std::thread × 4：channel.runDecodeLoop()")

    s.section("③ 解码线程：生产者（4 个线程同时跑）")
    s.loop_start("loop：runDecodeLoop，直到 EndOfStream 或出错")
    s.self_note("I", "decodeNextFrame：先取帧 decode_get_frame（不阻塞）→ 没有就读 64 KB → decode_put_packet", side="left")
    s.self_note("I", "第一次遇到 info change：建 DRM buffer 组（最多 24 块）；没进展就 usleep 1 ms", side="left")
    s.msg("I", "H", "push(decodedFramePtr)")
    s.self_note("H", "已经排了 4 帧就睡着等（notFull），主线程取走一帧才放得进", side="left")
    s.loop_end()

    s.section("④ 主线程每圈拼一张、编一张、写进 FIFO；gst 同时在另一头读、解、显示")
    s.loop_start("loop：直到 AllChannelsEnded")
    s.msg("F", "G", "composeNextMosaic(channelPtrs)")
    s.loop_start("loop：ch0～ch3 依次，已经结束的路跳过（格子停在最后一帧）", color="#b0662c")
    s.msg("G", "H", "pop（队列空了就睡着等 notEmpty）")
    s.msg("H", "G", "Frame", ret=True)
    s.self_note("G", "fillNv12Picture → RGA improcess(IM_SYNC)：缩成 960×540 写进大图的这个格子 → 帧析构，buffer 还给解码器", side="left")
    s.loop_end()
    s.msg("G", "F", "Mosaic", ret=True)
    s.msg("F", "E", "encodePicture(composeStage.getMosaicPicture())")
    s.self_note("E", "encode_put_frame 阻塞到硬件读完大图；encode_get_packet 阻塞到这一帧编完")
    s.msg("E", "D", "writeBytes：把这一帧的 H.265 码流字节写进 FIFO")
    s.self_note("D", "管道容量 65536 字节（man 7 pipe）；写满了 write 就阻塞，等 gst 读走一些")
    s.msg("D", "C", "filesrc 读出字节（不管帧边界）", ret=True)
    s.self_note("C", "h265parse 按帧边界切成帧 → mppvideodec 硬解成画面", side="left")
    s.msg("C", "B", "waylandsink 把画面交给 weston 显示")
    s.msg("E", "F", "true", ret=True)
    s.self_note("F", "大图 buffer 只有一块：encodePicture 返回时编码器已经读完，下一圈才再往里贴")
    s.loop_end()
    s.gap("背压：gst 按正常速度播 → FIFO 满 → write 阻塞 → 拼图停 → 队列满 → 解码线程停在 push。实测 2026-12-09：1803 帧用时 60048 ms ≈ 1803 ÷ 30 fps")

    s.section("⑤ 结束")
    s.msg("I", "H", "EndOfStream → closeInput()")
    s.msg("G", "H", "pop")
    s.msg("H", "G", "EndOfStream（队列也空了）", ret=True)
    s.msg("G", "F", "4 路都结束：AllChannelsEnded", ret=True)
    s.msg("F", "E", "drainEncoder：送 EOS，最多 30 次，取出剩下的码流")
    s.msg("E", "D", "writeBytes（最后的码流）")
    s.msg("F", "I", "join 4 个线程")
    s.self_note("F", "打印：拼了几张、编了几帧、写了多少字节")
    s.msg("E", "D", "函数返回、EncodeStage 析构：FilePtr 自动 fclose，关掉写端")
    s.msg("D", "C", "filesrc 读到 EOF", ret=True)
    s.self_note("C", "发 EOS：播完最后一帧，gst 退出", side="left")
    s.msg("F", "A", "程序退出（返回码）", ret=True)
    s.msg("C", "A", "gst 退出", ret=True)
    s.self_note("A", "rm -f FIFO；打印程序返回码，gst 日志在 /tmp/n0_gst.log")
    s.gap("出错时：拼图或编码出错 → abortAllChannels 叫醒卡在 push / pop 里的解码线程，join 才不会卡死；gst 起不来 → 脚本杀掉程序")
    s.render(path)


def build_m5(path):
    """M5 自己画全：不引用别的里程碑的图（2026-12-10 用户定，见 memory/feedback_svg_single_milestone.md）"""
    s = Seq("M5 时序图：4 路不同帧率，按主时钟每 1/30 秒拼一张（早了等、晚了丢）",
            "源码 app/m5_mosaic_by_clock.cpp、sync/master_clock.cpp、pipeline/frame_queue.cpp（tryPopIfDue）、pipeline/mosaic_compose_stage.cpp（composeMosaicByClock）",
            "数据：文件 → 解码成 Frame，打上 pts（微秒）→ 排进 FrameQueue → 到点（pts ≤ 主时钟位置）才取出 → RGA 贴成 Mosaic → 编码成 Packet（H.265）→ mosaic_m5.h265",
            [("A", "chN 解码线程", "DecodeChannel::runDecodeLoop", "#eef6ee"),
             ("B", "FrameQueue", "排的是带 pts 的 Frame，最多 4 个", "#e3eefa"),
             ("C", "MosaicComposeStage", "按时钟挑 Frame 拼 Mosaic", "#f3ecf9"),
             ("D", "RGA", "resizeNv12IntoRectByRga", "#fdf0e0"),
             ("E", "主线程", "runMosaicByClockEncodePipeline", "#e8e8e8"),
             ("F", "MasterClock", "start 那一刻 = 0，单位微秒", "#e0f4f4"),
             ("G", "EncodeStage", "MppEncoder + StreamFileWriter", "#fde8d8")],
            width=1420, lane_gap=195)

    s.section("① 打开（主线程，按代码顺序）")
    s.msg("E", "A", "openChannelsWithTimestamps：按 kM5ChannelInputs 建 4 路，new DecodeChannel(i, 4) 再 open")
    s.self_note("A", "fopen(\"rb\")，每次读 64 KB；mpp_create、mpp_init(DEC)、split_parse = 1")
    s.self_note("A", "ch0 aaa.264 30 fps；ch1 15 fps（902 帧）；ch2 60 fps（3606 帧）；ch3 aaa.264 30 fps")
    s.msg("E", "A", "setPtsFrameRate(fps)：以后每解出一帧都打 pts")
    s.msg("E", "A", "setDecodeStall(帧序号, 毫秒)：只有 ch3 是 (300, 2000)，其他路 -1 = 不停")
    s.msg("E", "C", "composeStage.open(1920, 1080, 2 列, 2 行, 4 路)")
    s.self_note("C", "从 DRM 组申请一块大图 buffer（stride 1920×1088），整张涂黑")
    s.msg("E", "G", "encodeStage.open(encoderConfig, \"/userdata/av/mosaic_m5.h265\")")
    s.self_note("G", "宽高、stride 取大图的；H.265，CBR 4 Mbps，fps = 拼图节拍 30，GOP 60；先写码流头", side="left")
    s.msg("E", "A", "std::thread × 4：channel.runDecodeLoop()")

    s.section("② 解码线程：生产者（4 个线程同时跑，和主线程也同时跑）")
    s.loop_start("loop：runDecodeLoop，直到 EndOfStream 或出错")
    s.self_note("A", "decodeNextFrame：先取帧（不阻塞）→ 没有就读 64 KB → 送包；第一次 info change 时建 24 块 buffer 组")
    s.self_note("A", "取到一帧：mpp_frame_set_pts(ptsUs)，ptsUs = 帧序号 × 1000000 / fps（ch1 每帧约 66.7 ms，ch2 约 16.7 ms）")
    s.self_note("A", "ch3：第 300 帧（从 0 数）放进队列之前 usleep 2 秒，模拟这一路卡住")
    s.msg("A", "B", "push(decodedFramePtr)")
    s.self_note("B", "已经排了 4 帧就睡着等（notFull），主线程取走一帧才放得进")
    s.loop_end()

    s.section("③ 第一张：阻塞着拼（等 4 路的第一帧都到），拼完主时钟才开始走")
    s.msg("E", "C", "composeNextMosaic(channelPtrs)")
    s.self_note("C", "4 路各 pop 一帧（队列空就睡着等，等到 4 路都有 pts = 0 的第一帧）")
    s.msg("C", "D", "resize × 4：每路贴进自己的格子")
    s.msg("C", "E", "Mosaic", ret=True)
    s.msg("E", "G", "encodePicture(composeStage.getMosaicPicture())")
    s.msg("E", "F", "masterClock.start()")
    s.self_note("F", "记下 CLOCK_MONOTONIC 的读数，这一刻位置 = 0", side="left")
    s.self_note("E", "为什么第一张单独拼：解码线程刚起，几路的第一帧还没出来；等齐了再开始计时，开头几拍才不会取到 Empty", side="left")

    s.section("④ 第 k 拍（k = 1, 2, 3 …）：每 1/30 秒拼一张、编一张")
    s.loop_start("loop：直到 AllChannelsEnded")
    s.msg("E", "F", "sleepUntilPositionUs(k × 1000000 / 30)")
    s.self_note("F", "还没到就 usleep 剩下的微秒数；目标每次从 0 算，不累加误差", side="left")
    s.msg("E", "F", "getPositionUs()")
    s.msg("F", "E", "clockPositionUs（醒来后的实际位置）", ret=True)
    s.msg("E", "C", "composeMosaicByClock(channelPtrs, clockPositionUs)")
    s.loop_start("loop：ch0～ch3 依次，已经结束的路跳过（格子停在最后一帧）", color="#b0662c")
    s.loop_start("loop：把到点的帧都取出来，只留最新的", color="#4e9a3a")
    s.msg("C", "B", "tryPopIfDue(clockPositionUs)（不等）")
    s.self_note("B", "队列空 → Empty（已 closeInput 就是 EndOfStream）；队首 pts > clockPositionUs → NotDue；否则取出")
    s.msg("B", "C", "Frame / NotDue / Empty / EndOfStream", ret=True)
    s.self_note("C", "又取到一帧：手里那帧作废析构，droppedFrameCount++（晚了就丢）")
    s.loop_end()
    s.msg("C", "D", "有到点的帧：贴进这一路的格子")
    s.self_note("D", "improcess(IM_SYNC)：缩成 960×540 写进大图 buffer，返回时已写完")
    s.self_note("C", "贴了：drawnFrameCount++；一帧都没到点：格子不动（buffer 里还是上一拍），repeatedFrameCount++")
    s.loop_end()
    s.msg("C", "E", "Mosaic", ret=True)
    s.msg("E", "G", "encodePicture(composeStage.getMosaicPicture())")
    s.self_note("G", "encode_put_frame、encode_get_packet 都阻塞；码流写进 mosaic_m5.h265", side="left")
    s.loop_end()
    s.gap("实测 2026-12-09：ch0 显示 1803；ch1 显示 902、重复 901；ch2 显示 1804、丢弃 1802；ch3 重复 55、丢弃 55；拼 1804 张，60185 ms")

    s.section("⑤ 结束")
    s.msg("A", "B", "EndOfStream → closeInput()")
    s.msg("C", "B", "tryPopIfDue")
    s.msg("B", "C", "EndOfStream（队列也空了）", ret=True)
    s.self_note("C", "这一路标记结束；这一拍没有一路还活着时返回 AllChannelsEnded")
    s.msg("C", "E", "AllChannelsEnded", ret=True)
    s.msg("E", "G", "drainEncoder：送 EOS，最多 30 次，写完剩下的码流")
    s.msg("E", "A", "join 4 个线程")
    s.self_note("E", "每路打印：解出 / 显示 / 重复 / 丢弃；解码出错或有错误帧才算失败", side="left")
    s.gap("出错时：拼图或编码出错 → abortAllChannels 叫醒卡在 push / pop 里的解码线程，join 才不会卡死")
    s.gap("m5test：不用码流文件，单独测 MasterClock 和 tryPopIfDue（12 条，2026-12-09 上板全过），先跑它再跑 m5")
    s.gap("m5screen：同一条流水线，输出写进 FIFO /tmp/n0_mosaic.fifo，运行脚本先起 gst 从另一头读出来上屏")
    s.render(path)


if __name__ == "__main__":
    out_dir = sys.argv[1]
    build_m1(f"{out_dir}/n0_m1_sequence.svg")
    build_m2(f"{out_dir}/n0_m2_sequence.svg")
    build_m3(f"{out_dir}/n0_m3_sequence.svg")
    build_m4(f"{out_dir}/n0_m4_sequence.svg")
    build_m5(f"{out_dir}/n0_m5_sequence.svg")
