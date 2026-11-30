# 题 07：WebRTC 从打开网页到出画面，经过了哪几步？ICE、DTLS、SRTP 各干什么？

> 线：3 传输 ｜ 出自：N12 M1、M2（板上回环通过，**没连过 Chrome**） ｜ 难度：★★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

五步：

1. **信令**：双方交换 SDP 和 candidate。WebRTC 标准**不规定**信令怎么传，WebSocket、HTTP、甚至复制粘贴都行。N12 的 m1 支持复制粘贴和 WebSocket 两种，m2、m3 用 WebSocket。
2. **offer / answer**：一方发 offer（我有什么：编码、PT、方向、DTLS 指纹、ICE 用户名密码），另一方回 answer。N12 是**板子发 offer**、浏览器回 answer。
3. **ICE**：收集自己的候选地址（candidate），和对方的候选两两配对，用 STUN 包做**连通检查**，选出一条能通的路。
   - host：本机网卡地址
   - srflx：经 STUN 服务器看到的公网地址
   - relay：TURN 中转
4. **DTLS 握手**：在选好的那条 UDP 路上做 TLS 握手，用 SDP 里的 `a=fingerprint` 核对对方证书，防止中间人。
5. **SRTP**：用 DTLS 协商出的密钥加密 RTP（DTLS-SRTP），开始发视频。DataChannel 则是 SCTP 跑在 DTLS 上。

N12 板上回环实测：从交换完 SDP 到 **connected 13.3 ms**；DataChannel 收到 30 个 pong，平均往返 **1.01 ms**。

</details>

## 追问三层

<details>
<summary>第 1 层：为什么板子不能用 USB 和 Chrome 连 WebRTC？</summary>

WebRTC 的媒体默认走 **UDP**（ICE 检查、DTLS、SRTP 都在 UDP 上），而 adb 只能转发 **TCP**。

N12 计划里比较过几种办法：
- ICE-TCP + `adb forward`：能连，但媒体走 TCP，丢包变成重传，NACK/PLI 实验就没意义了；
- TURN over TCP：同样的问题，还多一跳。

所以选的是**插网线**，板子和 Mac 在同一个局域网，双方的 host candidate 直接互通，不需要 STUN/TURN。网线还没接，所以只做了回环（发送端和测试接收端都在板子上）。没网卡时 m0 收集到 **0 个 candidate**，这也印证了 candidate 来自网卡地址。

</details>

<details>
<summary>第 2 层：SDP 里的 profile-level-id 为什么要改？</summary>

浏览器要从 SDP 判断自己能不能解这路 H.264。MPP 编出来的 SPS 前三个字节是 `64 10 28`：
- `64` = High profile
- `10` = constraint_set3 = 1
- `28` = level 4.0

但 Chrome 只认 High 配 `00` 或 `0c` 的写法（本地 webrtc 源码 `h264_profile_level_id.cc` 第 84～89 行），所以 SDP 里规范化成 `640028`。

**Chrome 到底接不接受，还没验证**。不接受就改用 `--baseline`（Constrained Baseline，回环里测过 176 帧、PLI → IDR 32.2 ms）。

</details>

<details>
<summary>第 3 层：Chrome 给的 candidate 是 xxxx.local，板子解析不了，能连上吗？</summary>

Chrome 为了隐私，默认用 **mDNS 名字**代替本机 IP。板子这边（libjuice）解析不了也**可能没关系**：
- 板子的 host candidate 是真实 IP，Chrome 会往这个地址发连通检查；
- 板子收到检查包，就知道了对方的真实地址（peer-reflexive candidate），反向也能通。

这是**推断**，没和真 Chrome 测过。退路：在 `chrome://flags` 里关掉 "Anonymize local IPs exposed by WebRTC" 再试。

</details>

## 我的实测数据（板上回环；和 Chrome 的都没测）

| 数据 | 值 | 出处 |
|---|---|---|
| m0（没网卡） | 0 个 candidate | N12 `1_实现记录.md` 第 9 行 |
| m1 回环 | connected 13.3 ms；DataChannel 30 个 pong，平均往返 1.01 ms | 同上 |
| m2 回环 | 296 帧 High 1080×1920，解码 0 报错 | 同上 第 10 行 |
| 和 Chrome 连通、首帧时间、端到端延迟 | **都没测**（板子没网线） | 同上 第 30～41 行 |

## 依据

- [N12 1_实现记录.md](../../../../N12_work/n12_webrtc/claude_reference/1_实现记录.md) 第 3～27 行
- [N12 0_计划.md](../../../../N12_work/n12_webrtc/claude_reference/0_计划.md) 第 22～38 行（为什么要网线）、第 161 行（mDNS）

## 容易答错的地方

- 说"WebRTC 规定了信令协议"。没有规定。
- 顺序说反：先 ICE 找到路，**再在这条路上**做 DTLS，最后用 DTLS 的密钥做 SRTP。
- 说"局域网也必须要 STUN/TURN"。同一局域网里 host candidate 就够了。
