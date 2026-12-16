### writeRtpHeader 的headerBytes12内存解释

> 这篇文档讲清楚三件事：`headerBytes12` 指向哪块内存；`writeRtpHeader` 往这 12 个字节里各写了什么；每一行为什么那样写。
> 例子用的是 2026-12-16 板子实际发出的**第一个 RTP 包**。数字来自板子日志：初始 seq=311，初始时间戳=2237251069，SSRC=5C61524F。第一个包装的是 SEI，属于单 NAL 包，M=0。

---

## 1. headerBytes12 指向哪里

`writeRtpHeader` 自己不申请内存。它拿到的是一个指针，指向调用方准备好的一块内存，然后往这块内存的**前 12 个字节**里写数据。

调用方是 `RtpPacketizer::appendPacket`：

```cpp
// 第 1 步 申请一整个包的内存：12 字节头 + 前缀 + 负载，vector 构造时全部清成 0
std::vector<uint8_t> packet(kRtpHeaderBytes + prefixSizeBytes + payloadSizeBytes);
// 第 2 步 packet.data() 是这块内存第一个字节的地址，传进去就成了 headerBytes12
writeRtpHeader(packet.data(), isMarker, payloadType, nextSequenceNumber, rtpTimestamp, ssrc);
// 第 3 步 头后面接着拷前缀、负载
memcpy(packet.data() + kRtpHeaderBytes, prefix, prefixSizeBytes);
memcpy(packet.data() + kRtpHeaderBytes + prefixSizeBytes, payload, payloadSizeBytes);
```

以第一个包为例：SEI 有 51 字节，单 NAL 包没有前缀，所以整个包是 12 + 0 + 51 = 63 字节。

```
packet（63 字节，一整块连续内存）
下标:  0  1  2  3  4  5  6  7  8  9  10 11 | 12 13 14 ...                 62
     [------- RTP 头，writeRtpHeader 写 -------][------- SEI，memcpy 拷 -------]
      ↑
      headerBytes12 = packet.data()，指向下标 0
```

- `headerBytes12[0]` 就是 `packet[0]`，`headerBytes12[11]` 就是 `packet[11]`。函数写的就是 packet 本身，不是一份副本，所以返回以后 packet 的前 12 字节已经填好了。
- 参数名里的 `12` 是在提醒调用方：传进来的内存**至少要有 12 字节**。函数不会检查长度，内存不够就会写越界。

---

## 2. 12 个字节各写了什么（第一个包的实际值）

```
字节下标:   0    1    2    3    4    5    6    7    8    9    10   11
实际值:    80   60   01   37   85   59   BD   FD   5C   61   52   4F
          ──   ──   ───────   ───────────────────   ───────────────────
          V等  M+PT seq=311   timestamp=2237251069   SSRC=0x5C61524F
```

| 字节 | 值 | 含义 | 怎么算出来的 |
|---|---|---|---|
| 0 | `80` | V=2、P=0、X=0、CC=0 | 二进制 `10 0 0 0000`，最高 2 位是版本号 2，其余全 0 |
| 1 | `60` | M=0、PT=96 | 二进制 `0 1100000`，最高位是 M，低 7 位是 96（0x60） |
| 2～3 | `01 37` | 序号 311 | 311 = 0x0137，高字节 `01` 在前，低字节 `37` 在后 |
| 4～7 | `85 59 BD FD` | 时间戳 2237251069 | 2237251069 = 0x8559BDFD，从最高字节写到最低字节 |
| 8～11 | `5C 61 52 4F` | SSRC | 0x5C61524F，同样从高字节写到低字节 |

如果是一帧的最后一个包（M=1），字节 1 就是 `0x80 | 96` = **`E0`**。

所有多字节字段都是**大端**（网络字节序）：高字节放在低地址，也就是先发出去。RTP 协议规定线上就是这个顺序（RFC 3550），接收端不管是什么 CPU，都按大端来读。

---

## 3. 代码逐行解释

```cpp
headerBytes12[0] = 0x80;
```
字节 0 的 4 个字段（V、P、X、CC）在本工程里永远是“版本 2，其余为 0”，所以直接写常量 `0x80`。

```cpp
headerBytes12[1] = static_cast<uint8_t>((isMarker ? 0x80 : 0x00) | (payloadType & 0x7F));
```
- `isMarker ? 0x80 : 0x00`：M 位是这个字节的最高位，置 1 就是 `0x80`。
- `payloadType & 0x7F`：PT 只有 7 位，用 `0x7F`（二进制 `0111 1111`）把最高位清掉，免得 PT 把 M 位的位置占了。
- 两部分用 `|`（按位或）合到同一个字节里。

```cpp
headerBytes12[2] = static_cast<uint8_t>(sequenceNumber >> 8);    // 0x0137 >> 8 = 0x01
headerBytes12[3] = static_cast<uint8_t>(sequenceNumber & 0xFF);  // 0x0137 & 0xFF = 0x37
```
16 位的数拆成两个字节：
- `>> 8`：右移 8 位，把高字节移到最低位。
- `& 0xFF`：只保留最低 8 位，也就是低字节。

```cpp
headerBytes12[4] = static_cast<uint8_t>(rtpTimestamp >> 24);  // 0x8559BDFD >> 24 = 0x85
headerBytes12[5] = static_cast<uint8_t>(rtpTimestamp >> 16);  // 0x8559BDFD >> 16 = 0x8559 → 截断成 0x59
headerBytes12[6] = static_cast<uint8_t>(rtpTimestamp >> 8);   // 0x8559BDFD >> 8  = 0x8559BD → 截断成 0xBD
headerBytes12[7] = static_cast<uint8_t>(rtpTimestamp & 0xFF); // 0xFD
```
32 位的数拆成 4 个字节，从最高字节开始依次写：
- **右移**的作用是把想要的那个字节挪到最低 8 位。
- `static_cast<uint8_t>` 转换时只保留最低 8 位，高位直接丢掉。所以 `>> 16` 之后不用再 `& 0xFF`，结果也只剩 `0x59`。
- 最后一行的 `& 0xFF` 和直接 `static_cast` 效果一样，写出来是为了让意思更清楚。

SSRC 的 4 行（字节 8～11）和时间戳完全一样。

---

## 4. 写成 `& 24` 会怎样（你第一版的 bug）

```cpp
headerBytes12[4] = static_cast<uint8_t>(rtpTimestamp & 24);   // ✗
```

`& 24` 是**按位与**，不是移位。24 的二进制是 `0001 1000`，与运算只保留原数的第 3、4 位，其余都清零。拿第一个包的时间戳算一下：

| 写法 | 字节 4～6 写进去的值 |
|---|---|
| ✓ `>> 24`、`>> 16`、`>> 8` | `85 59 BD` |
| ✗ `& 24`、`& 16`、`& 8` | `18 10 08` |

0x8559BDFD 的第 3、4 位刚好都是 1，所以 `& 24` 得到 24（0x18），`& 16` 得到 0x10，`& 8` 得到 0x08。这三个字节和真实的时间戳毫无关系：字节 4 只可能是 0、8、16、24 这 4 个值之一，字节 5 只可能是 0 或 16，字节 6 只可能是 0 或 8。接收端从这样的时间戳里算不出“下一帧比这一帧晚 3000”，检查脚本的“相邻帧差 3000”一项就会失败。

**怎么区分**：`>> n` 是“把第 n 位以上的部分挪下来”，用来**取某个字节**；`& 掩码` 是“只留下掩码里为 1 的那些位”，用来**清掉不要的位**。从多字节数里取第几个字节，用 `>>`；只保留最低字节，用 `& 0xFF`。

---

## 5. 一句话总结

`headerBytes12` 就是 packet 这块内存的开头。`writeRtpHeader` 用“右移 + 截断”的办法，把版本号、M+PT、序号、时间戳、SSRC 按大端顺序填进前 12 个字节；后面的前缀和负载由 `appendPacket` 用 memcpy 接着放。
