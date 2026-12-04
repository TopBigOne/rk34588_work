# 题 11：NVR 怎么自动发现局域网里的 IPC，并拿到它的 RTSP 地址？

> 线：3 传输 ｜ 出自：N8（**假 IPC** 验证；没有真 IPC、板子没网线） ｜ 难度：★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

用 **ONVIF**：HTTP 上跑 SOAP（XML）的设备接口标准。分两段：

**1. 发现（WS-Discovery）**：NVR 往组播地址 **239.255.255.250:3702**（UDP）发一个 Probe，局域网里的 IPC 回 ProbeMatch，里面的 `XAddrs` 是设备服务地址（以 `/onvif/device_service` 结尾）。

**2. 取流地址**（几个 SOAP 调用）：

| 调用 | 拿到什么 |
|---|---|
| GetSystemDateAndTime | 设备时钟（鉴权要用，见第 2 层） |
| GetCapabilities | Media 服务的地址 |
| GetProfiles | 有哪些码流配置（主码流、子码流） |
| GetStreamUri | 每个配置对应的 RTSP 地址 |

拿到地址后，NVR 用 libavformat 拉流（本线题 01）。

N8 Mac 端到端：组播发现 1 台假 IPC，拿到 2 个码流地址，用 libavformat 拉到 h264 1920x1080 的 60 个包。

</details>

## 追问三层

<details>
<summary>第 1 层：ONVIF 怎么鉴权？</summary>

WS-Security 的 UsernameToken，密码不明文传：

```
PasswordDigest = Base64( SHA1( nonce原始字节 + Created时间字符串 + 密码 ) )
```

请求里带上用户名、PasswordDigest、nonce（Base64）、Created。N8 单测里，对照值是用 Python 标准库（hashlib + base64）算的，和 OpenSSL 的实现无关，避免"同一份代码自己验证自己"。

"nonce 用原始字节、Created 用设备时钟"是按理解写的，**没对照过 WS-Security 原文**。

</details>

<details>
<summary>第 2 层：密码明明对，设备还是说鉴权失败，可能是什么原因？</summary>

**时钟不一致**。设备会检查 Created 时间，和自己的时钟差太多就拒绝（防重放）。

N8 故障注入：
- Created 偏 3600 秒 → 假 IPC 拒绝（允许误差 300 秒）；
- 假 IPC 时钟快 3600 秒 → 先调 **GetSystemDateAndTime** 拿设备时间，用设备时钟算 Created → 成功。

所以第一步先取设备时间。真 IPC 还有可能不用 WS-Security，而是 **HTTP Digest**（回 HTTP 401）：N8 把 401 也报成鉴权失败，但**不会**改走 HTTP Digest，这是已知的缺口。

</details>

<details>
<summary>第 3 层：组播发不出去怎么办？</summary>

板子上实测：只有 `lo`，`sendto` 报 `Network is unreachable`，程序打印原因、退出码 1。

N8 加了**定向 Probe**（`--target IP`）：直接把 Probe 单播发给已知 IP。两个用处：
1. 没网线时，在回环 127.0.0.1 上测（板上回环全过）；
2. 真实环境里组播被路由器、VLAN 挡住时，可以直接问已知 IP 的设备。

收 ProbeMatch 时要检查 `RelatesTo` 是不是本次 Probe 的 MessageID，不是就丢掉，避免把别人的回应当成自己的。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| Mac 端到端 | 发现 1 台；2 个码流；拉到 h264 1920x1080 60 个包 | N8 `1_实现记录.md` 第 11 行 |
| 故障注入 | 密码错 → NotAuthorized；Created 偏 3600 秒被拒（允许 300 秒）；设备时钟快 3600 秒校正后成功 | 同上 |
| 板子回环 | 定向 Probe 发现 1 台，时钟校正后拿到 2 个地址 | 同上 第 12 行 |
| 板子发组播 | `Network is unreachable` | 同上 第 13 行 |
| 真 IPC | **没测**（自己写的假 IPC，有"自己验证自己"的风险） | 同上 第 29 行 |

## 依据

- [N8 1_实现记录.md](../../../../N8_work/n8_onvif/claude_reference/1_实现记录.md)
- [N8 ws_security_token.cpp](../../../../N8_work/n8_onvif/claude_reference/第38周_N8_ONVIF/src/onvif/ws_security_token.cpp) 第 35～43 行

## 容易答错的地方

- 说"ONVIF 传视频"。ONVIF 只管发现和控制，视频还是 RTSP/RTP。
- 忘了时钟问题，鉴权失败只想到密码。
- 把手写 HTTP 当成多此一举：板子上**没有 libcurl.so**（实测），所以 N8 自己写了 `HttpPostClient`。
