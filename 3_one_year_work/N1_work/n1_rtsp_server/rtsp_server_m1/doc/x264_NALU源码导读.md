# x264 源码导读：NALU 的概念在 x264 里落在哪

2026-12-17。x264 源码：`/Users/dev/Documents/AV/third_lib/x264`（commit `0480cb05`）。下面的行号都对着这份源码核对过。

## 0. 先看一眼结论：一层套一层

```
SODB   编码器一位一位写出来的语法元素（bs_write / bs_write_ue …）
  + rbsp_trailing_bits（补一个 1，再补 0 到字节对齐）
= RBSP
  + 防竞争字节 03（出现 00 00 0x[0-3] 时插进去）
= EBSP
  + 1 字节 NAL 头（F | NRI | Type）
= NAL 单元
  + 起始码 00 00 01 / 00 00 00 01（Annex B）   或   4 字节大端长度（mp4 / AVCC）
= 写进文件、送给 RTP 打包的字节
```

x264 源码里 **没有** "SODB"、"EBSP" 这两个词，只有 `bs_rbsp_trailing` 带
RBSP。三个概念要靠"哪个函数做了哪一步"对上号，下面这张表就是对照表。

| 概念                        | 在 x264 里是哪一步                                                                                | 位置                                 |
|-----------------------------|---------------------------------------------------------------------------------------------------|--------------------------------------|
| SODB                        | `x264_sps_write`、`x264_pps_write`、`x264_sei_write`、slice 写函数里一串 `bs_write*` 调用写出的位 | `encoder/set.c`、`encoder/encoder.c` |
| SODB → RBSP                 | `bs_rbsp_trailing`：写一个 1，再写 0 直到字节对齐                                                 | `common/bitstream.h:272-276`         |
| RBSP → EBSP                 | `nal_escape_c`：前两个输出字节是 00 00、下一个输入字节 ≤ 03 时插一个 03                           | `common/bitstream.c:29-40`           |
| NAL 头                      | `( 0x00 << 7 ) \| ( i_ref_idc << 5 ) \| i_type`                                                   | `common/bitstream.c:73`              |
| 起始码 3 字节 / 4 字节      | `b_long_startcode` 为真时多写一个 00                                                              | `common/bitstream.c:61-68`           |
| 什么时候用 4 字节           | `!i \|\| type==SPS \|\| type==PPS \|\| avcintra`                                                  | `encoder/encoder.c:2082-2083`        |
| AVCC 长度前缀（不用起始码） | 先空 4 字节，写完回填大端长度                                                                     | `common/bitstream.c:69-70`、`90-99`  |

## 1. 数据结构：先看 x264.h

| 看什么                 | 位置             | 要点                                                                                 |
|------------------------|------------------|--------------------------------------------------------------------------------------|
| `enum nal_unit_type_e` | `x264.h:86-100`  | SLICE=1、SLICE_IDR=5、SEI=6、SPS=7、PPS=8、AUD=9、FILLER=12。就是 NAL 头低 5 位 Type |
| `enum nal_priority_e`  | `x264.h:101-107` | DISPOSABLE=0、LOW=1、HIGH=2、HIGHEST=3。就是 NAL 头的 NRI 两位                       |
| `x264_nal_t`           | `x264.h:114-131` | 一个 NAL 的描述：`i_ref_idc`、`i_type`、`b_long_startcode`、`i_payload`、`p_payload` |

`p_payload` 的注释值得读：Annex B 模式下它指向的数据 **带起始码**；否则开头是 4 字节长度。也就是说 `x264_encoder_encode`
交给你的 NAL 已经是"能直接写文件"的样子。

## 2. 一个 NAL 是怎么生出来的：调用链

```
nal_start(h, type, ref_idc)              encoder/encoder.c:1981-1992   记下 type、NRI；p_payload 指向位流当前位置
  └─ x264_sps_write / pps_write / sei_write / slice 写函数     写 SODB
       └─ bs_rbsp_trailing + bs_flush     common/bitstream.h:272-276、106   SODB → RBSP，字节对齐后刷出
nal_end(h)                               encoder/encoder.c:2010-2023   算出 i_payload（RBSP 的长度）
encoder_encapsulate_nals                 encoder/encoder.c:2051-2091   逐个 NAL：决定 3/4 字节起始码（2082 行）
  └─ x264_nal_encode                     common/bitstream.c:55-104
       ├─ 写起始码（61-68）或空出 4 字节（69-70）
       ├─ 写 NAL 头（73）
       ├─ nal_escape：RBSP → EBSP（75，C 版本在 29-40）
       └─ AVCC 时回填长度（90-99）
```

建议就按这个顺序读：先读 `x264_nal_encode`（50 行，NAL 的最后一公里全在这），再往回读 `nal_start` / `nal_end`，最后读 SPS /
PPS / SEI 各自怎么写 SODB。

## 3. 逐个概念

### 3.1 起始码：00 00 01 和 00 00 00 01

`common/bitstream.c:61-68`：

```c
if( h->param.b_annexb )
{
    if( nal->b_long_startcode )   // 要 4 字节起始码时，先多写一个 00
        *dst++ = 0x00;
    *dst++ = 0x00;
    *dst++ = 0x00;
    *dst++ = 0x01;
}
else /* save room for size later */
    dst += 4;                     // mp4 用：不写起始码，空 4 字节，最后回填长度
```

谁拿 4 字节，`encoder/encoder.c:2082-2083` 说了算：

```c
h->out.nal[i].b_long_startcode = !i || h->out.nal[i].i_type == NAL_SPS || h->out.nal[i].i_type == NAL_PPS ||
                                 h->param.i_avcintra_class;
```

- `!i`：这次输出的第一个 NAL（也就是一个访问单元的开头）
- SPS、PPS
- 其余（同一帧里的 SEI、第 2 个以后的 slice）用 3 字节

**为什么这样分**：H.264 附录 B 规定访问单元的第一个 NAL、SPS、PPS 前面要有 `zero_byte`（就是那个多出来的 00）；其他 NAL
可以省。解析时两种都认：找到 `00 00 01` 就行，前面多一个 00 当作上一个 NAL 后面的填充。我们 `annexb_nal_splitter.cpp`
就是这样处理的。

### 3.2 NAL 头

`common/bitstream.c:73`：

```c
*dst++ = ( 0x00 << 7 ) | ( nal->i_ref_idc << 5 ) | nal->i_type;
//          F 位恒为 0      NRI 两位（重要程度）     Type 低 5 位
```

`i_ref_idc` 怎么定：

- SPS / PPS：`NAL_PRIORITY_HIGHEST`（3）→ `67`、`68`
- SEI：`NAL_PRIORITY_DISPOSABLE`（0）→ `06`（`encoder/encoder.c:3734`）
- slice：`encoder/encoder.c:3517-3555`
    - IDR → HIGHEST → `65`
    - I、P → HIGH（2）→ `41`
    - 不作参考的 B → DISPOSABLE → `01`

### 3.3 RBSP → EBSP：防竞争字节 03

`common/bitstream.c:29-40`：

```c
static uint8_t *nal_escape_c( uint8_t *dst, uint8_t *src, uint8_t *end )
{
    if( src < end ) *dst++ = *src++;      // 前两个字节原样拷（前面不可能已有两个 00）
    if( src < end ) *dst++ = *src++;
    while( src < end )
    {
        // 已经输出的最后两个字节都是 00，下一个要输出的字节 ≤ 03
        // → 先插一个 03，防止拼出 00 00 00 / 00 00 01 / 00 00 02 / 00 00 03
        if( src[0] <= 0x03 && !dst[-2] && !dst[-1] )
            *dst++ = 0x03;
        *dst++ = *src++;
    }
    return dst;
}
```

注意它看的是 `dst[-1]`、`dst[-2]`（ **已经输出**的字节），所以插进去的 03 本身也算在里面，不会连续误判。解码端做相反的事：看到
`00 00 03` 就把 03 丢掉，EBSP 还原成 RBSP。

NAL 头在 `x264_nal_encode` 第 73 行单独写，写在 `nal_escape` **之前**，自己不参与转义；它的 Type 至少是 1，所以这个字节不会是
00，也就不会和后面的字节拼出 `00 00`。

### 3.4 SODB → RBSP：结尾的 80

`common/bitstream.h:272-276` 的 `bs_rbsp_trailing`：写一个 1 位（`rbsp_stop_one_bit`），再写 0 直到字节对齐（
`rbsp_alignment_zero_bit`）。

所以 SPS、PPS、SEI 这种短 NAL 的最后一个字节常常是 `80`（1000 0000）：刚好对齐时补了整整一个字节。没刚好对齐时 1
会落在最后一个字节中间，比如 `c0`、`a0`。

slice 例外：CABAC 编码时 `encoder/encoder.c:3082` 用 CABAC 自己的 flush 结束；CAVLC 时 `3089-3091` 调
`rbsp_slice_trailing_bits`。

### 3.5 SPS

| 看什么                 | 位置                                  |
|------------------------|---------------------------------------|
| 参数怎么从配置算出来   | `x264_sps_init`，`encoder/set.c:101`  |
| 怎么一位一位写（SODB） | `x264_sps_write`，`encoder/set.c:305` |

`x264_sps_write` 开头这几行就是我们 SDP 里 `profile-level-id` 的来源：

- `bs_write( s, 8, sps->i_profile_idc )`：profile，第 1 字节
- 4 个 `constraint_set` 标志 + 4 位保留：第 2 字节
- `bs_write( s, 8, sps->i_level_idc )`：level，第 3 字节
- 然后 `bs_write_ue( s, sps->i_id )`：SPS 编号，从这开始是 Exp-Golomb 变长码，不再按字节对齐

aaa.264 的第一个 SPS `67 42 c0 28 …`：`42` = Baseline（66），`c0` = constraint_set0/1 都置 1（Constrained Baseline），`28` =
Level 4.0。和上面的写入顺序一一对上。

### 3.6 PPS

`x264_pps_init`（`encoder/set.c:479`）、`x264_pps_write`（`encoder/set.c:505`）。PPS 很短（aaa.264 里是 `68 c9 23 2c 80`，5
字节），几乎全是 Exp-Golomb，最后一个 `80` 就是 3.4 的 trailing。

### 3.7 SEI

| 看什么              | 位置                                                                                    |
|---------------------|-----------------------------------------------------------------------------------------|
| payloadType 枚举    | `common/base.h:120-128`：BUFFERING_PERIOD=0、USER_DATA_UNREGISTERED=5、RECOVERY_POINT=6 |
| 通用的 SEI 写法     | `x264_sei_write`，`encoder/set.c:80-99`                                                 |
| x264 自报家门的 SEI | `x264_sei_version_write`，`encoder/set.c:593-619`                                       |

`x264_sei_write` 的格式（`encoder/set.c:86-95`）：

```c
for( i = 0; i <= payload_type-255; i += 255 )   // 类型 ≥ 255 时先写若干个 FF
    bs_write( s, 8, 255 );
bs_write( s, 8, payload_type-i );                // 再写余数
for( i = 0; i <= payload_size-255; i += 255 )    // 长度同样用 FF 续写
    bs_write( s, 8, 255 );
bs_write( s, 8, payload_size-i );
for( i = 0; i < payload_size; i++ )              // 负载本身
    bs_write( s, 8, payload[i] );
bs_rbsp_trailing( s );                           // 3.4 的结尾 80
```

`x264_sei_version_write` 写的是 type 5（user data unregistered）：16 字节 UUID `dc45e9bd e6d948b7 962cd820 d923eeef`
，后面跟一串文字 `x264 - core 165 - H.264/MPEG-4 AVC codec … options: …`（全部编码参数）。

**和 aaa.264 对上**：aaa.264 里唯一那个 SEI 是 `06 05 2f` + 同一个 UUID `dc45e9bd…` +
`"Zencoder Video Encoding System\0"` + `80`。UUID 和 x264 的完全一样，推断 Zencoder 是在 x264 上改的，只把文字换掉了（推断，没有其他证据）。

### 3.8 SPS / PPS 什么时候写、写几次

- 默认值：`common/base.c:471-473`，`b_repeat_headers=1`、`b_annexb=1`、`b_aud=0`
- `x264_encoder_headers`（`encoder/encoder.c:2096-2134`）：单独取头，顺序 SPS → PPS → SEI
- `b_repeat_headers=1` 时，每个关键帧前重新写一遍 SPS、PPS（`encoder/encoder.c:3662-3691`）；第 0 帧还会再带上版本 SEI（
  `3728-3739`）
- AUD（type 9）默认不写（`3614`）

这就是为什么 aaa.264 里 SPS、PPS、IDR 都是 36 个：每个 IDR 前面都带一份。对 RTSP 也有用：客户端中途加入，等到下一个 IDR 就能拿到
SPS、PPS 开始解码。

## 4. 实测：跑一遍 x264 看输出（2026-12-17）

为了不动你的源码目录，在 scratch 目录复制了一份 x264，Mac 上原生编译（你目录里那个 `x264` 是 Android aarch64 的，Mac 上跑不了）：

```
./configure --disable-asm --disable-opencl --disable-lavf --disable-swscale \
            --disable-ffms --disable-gpac --disable-lsmash
make x264
```

输入 3 帧 64×64 随机 YUV，`--keyint 2`（每 2 帧一个关键帧，好看出 SPS/PPS 重复）。用 Python 按起始码切开，结果：

```
序号  起始码  NAL头  Type  NRI  大小
0     4 字节  67     7 SPS  3    23     最后一字节 20
1     4 字节  68     8 PPS  3    6      最后一字节 c0
2     3 字节  06     6 SEI  0    668    最后一字节 80
3     3 字节  65     5 IDR  3    2787
4     4 字节  67     7 SPS  3    …      第 2 个关键帧，SPS 又来一遍
5     4 字节  68     8 PPS  3    …
6     3 字节  65     5 IDR  3    2785
7     4 字节  41     1 P    2    2728
SEI 开头：05 ff ff 98 + UUID dc45e9bd… + "x264 - core 165 - H.264/MPEG-4 AVC codec …"
全文件 00 00 03 出现 4 次
```

每一行对应的源码：

| 现象                                    | 源码                                                            |
|-----------------------------------------|-----------------------------------------------------------------|
| SPS、PPS 用 4 字节起始码                | `encoder.c:2082` 的 `type==NAL_SPS \|\| type==NAL_PPS`          |
| SEI、IDR slice 用 3 字节                | 同一帧里不是第一个 NAL，也不是 SPS/PPS                          |
| 第 7 个 P slice 用 4 字节               | 它是那一次输出的第一个 NAL，`!i` 成立                           |
| NRI：SPS/PPS/IDR=3，P=2，SEI=0          | 3.2                                                             |
| SEI 长度 `ff ff 98` = 255+255+152 = 662 | `set.c:90-92` 的 FF 续写                                        |
| SEI 最后一字节 `80`                     | `bs_rbsp_trailing`                                              |
| SPS、PPS 最后一字节 `20`、`c0`          | 也是 trailing，只是 1 没落在字节开头                            |
| 第 2 个关键帧前 SPS/PPS 重复            | `b_repeat_headers=1`，`encoder.c:3662-3691`                     |
| SPS 第 2 字节 `64` = High profile       | 这次没限制 profile，x264 默认 High；aaa.264 是 Baseline（`42`） |
| `00 00 03` 出现 4 次                    | `nal_escape_c` 插的                                             |

## 5. 建议的阅读顺序（约 1 小时）

1. `x264.h:86-131`：三个定义（Type、NRI、`x264_nal_t`），5 分钟
2. `common/bitstream.c:29-104`：`nal_escape_c` + `x264_nal_encode`，NAL 的最后一公里，20 分钟
3. `encoder/encoder.c:2082`：3/4 字节起始码规则，对着上面实测表看，5 分钟
4. `common/bitstream.h:272-276`：`bs_rbsp_trailing`，5 分钟
5. `encoder/set.c:80-99`、`593-619`：SEI，对着 aaa.264 的 SEI 字节看，10 分钟
6. `encoder/set.c:305` 起的前十几行：SPS 怎么写出 profile / level，对着 SDP 的 `profile-level-id` 看，10 分钟

SPS 后面的大段 VUI、slice 的宏块编码不用看，不在 N1 的够用线内。
