# 第 57 周（2027-12-20 ～ 12-26）：N17 WebRTC 专项 · M1 WHIP 推流 + SFU 多人观看

> **所属**：延伸（第 53 周起，2026-12-22 新增） · [N17 WebRTC 专项](../2_nvr_work/README.md) ｜ [← 第 56 周](第56周_N16_M3M4_ZLM嵌入板子和Hook.md) ｜ [第 58 周 →](第58周_N17_M2M3_码率自适应和libwebrtc源码.md) ｜ [概览](../one_year_plan.md)
> **投入**：主线约 15 小时，并行约 5 小时（20 小时是上限，不是指标）
> **细化程度**：草案（开始本周前，按前面的实际进度再细化）
> **状态**：⬜

## 本周目标

N12 是板子和一个浏览器点对点，信令是自己做的。本周换成产品里的做法：板子用标准的 WHIP 把流推到 SFU（SRS），多个浏览器用 WHEP 从 SFU 拉。看清 SFU 解决了什么问题。

## 学完能回答的问题

1. P2P、SFU、MCU 三种结构各是什么？观看的人变多时，板子的上行带宽和 CPU 在三种结构下分别怎么变？
2. WHIP、WHEP 是什么？和 N12 自己做的信令比，省掉了什么？
3. SFU 收到一个浏览器的 PLI，是自己处理还是转给板子？
4. 为什么 IPC 产品很少让手机直接和摄像头 P2P 看，而要经过服务器？

## 开始前要准备好

- 板子网线接入局域网（同 N12）；N12 的 libdatachannel 交叉编译好的库还在。
- SRS 的 WHIP 地址形如 `http://<Mac IP>:1985/rtc/v1/whip/?app=live&stream=livestream`（`trunk/conf/full.conf` 第 815 行的注释，2026-12-22 核对）。WHEP 页面用 SRS 自带的播放器。
- 代码分工：WHIP 的 HTTP POST 客户端由 Claude 写；把 N12 的视频 track 接到 WHIP 上、PLI → IDR 沿用 N12 用户写的那段。

## 主线任务

| # | 任务 | 预计 | 做完得到什么 |
|:---:|---|:---:|---|
| 1 | 用 curl 手动走一次 WHIP：POST offer，拿回 answer 和 `Location` 头 | 2 h | 一次 WHIP 交互的记录 |
| 2 | 板子程序：libdatachannel 生成 offer → WHIP POST 到 SRS → 设置 answer → 发 H.264 | 5 h | SRS 网页上能看到板子的画面 |
| 3 | 3 个浏览器标签页用 WHEP 拉同一路；`chrome://webrtc-internals` 看每个观众的码率 | 2 h | 3 个观众同时出画面 |
| 4 | 对比：N12 P2P 下 1、3 个观众（3 个时要开 3 个 PeerConnection）vs SFU 下 1、3 个观众，板子的上行码率和 CPU | 3 h | 对比表 |
| 5 | **模拟面试** + **问题案例库** | 2 h | 打分 + 案例条目 |

## 并行任务

- **E**：读 SRS 的 `srs_app_rtc_api.cpp` 里处理 WHIP 请求的那个函数，只看它从 HTTP 请求里取了哪些参数。

## 资料

- RFC 9725（WHIP，**推断**编号，以 IETF 网站为准）；WHEP 草案
- SRS 文档 `trunk/3rdparty/srs-docs` 里 WebRTC 一节

## 验收

- WHIP 推流成功，3 个 WHEP 观众同时出画面
- P2P vs SFU 的上行码率、CPU 对比表
- 能脱稿回答上面 4 个问题

## 本周不学

- 自己写 SFU；Simulcast、SVC
- TURN 服务、公网穿透

## 本周记录（周末填）

- 实际用时：
- 碰到的问题（写进问题案例库）：
- 下周要调整的：
