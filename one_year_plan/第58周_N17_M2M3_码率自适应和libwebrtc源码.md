# 第 58 周（2027-12-27 ～ 2028-01-02）：N17 WebRTC 专项 · M2 码率自适应 + M3 读 libwebrtc 源码（收尾）

> **所属**：延伸（第 53 周起，2026-12-22 新增） · [N17 WebRTC 专项](../2_nvr_work/README.md) ｜ [← 第 57 周](第57周_N17_M1_WHIP推流和SFU.md) ｜ [概览](../one_year_plan.md)
> **投入**：主线约 15 小时，并行约 5 小时（20 小时是上限，不是指标）
> **细化程度**：草案（开始本周前，按前面的实际进度再细化）
> **状态**：⬜

## 本周目标

网络变差时，WebRTC 不是靠重传硬扛，而是让发送端**降码率**。本周先自己写一个最简单的版本：根据接收端反馈的丢包率，运行时改 MPP 的目标码率。再读 libwebrtc 的源码，看 GCC 是怎么做的，以及 NACK 从发现缺包到重发走了哪几个类。

## 学完能回答的问题

1. 接收端通过哪些 RTCP 报文告诉发送端网络情况（RR 的丢包率、REMB、TWCC）？
2. MPP 编码中途怎么改码率？改了以后多久生效？
3. 自己写的“按丢包率降码率”和 GCC 差在哪？为什么 GCC 能在丢包之前就降码率？
4. libwebrtc 里，从 TWCC 反馈到编码器改码率，经过哪几个类？
5. NACK、PLI、FEC 三种抗丢包手段，各自付出什么代价（延迟、带宽、画质）？

## 开始前要准备好

- 上周的 WHIP 推流程序。
- Mac 上 Network Link Conditioner（N12 已经装过）。
- 本地 libwebrtc 源码 `/Users/dev/Documents/AV/third_lib/webRtc/src`（m140），`out/mac_arm64_debug` 已经编过；CLion 调试方法见 `third_lib/webRtc/clion_debug_webrtc.md`，单元测试见 `webrtc_test_guide.md`。
- 代码分工：“RTCP 反馈 → 目标码率 → MPP 改码率”是业务（和 N6 码控直接相关），用户手敲；RTCP 报文解析的辅助函数由 Claude 写。

## 主线任务

| # | 任务 | 预计 | 做完得到什么 |
|:---:|---|:---:|---|
| 1 | 从 libdatachannel 拿到 RTCP RR（丢包率）和 REMB；打印出来，限带宽时看它们怎么变 | 2 h | 反馈的日志 |
| 2 | 简单码控：丢包率 > 10% 降 15%，< 2% 慢慢升；用 `mpp_enc_cfg_set_s32(cfg, "rc:bps_target", ...)` + `MPP_ENC_SET_CFG` 运行时改码率（`mpi_enc_test.c` 第 342 行是设置的写法，2026-12-22 核对） | 4 h | 限带宽 1 Mbps 时码率自动降下来 |
| 3 | 对比：固定 4 Mbps 和自适应，在限带宽下的画面、延迟；画码率随时间的曲线 | 2 h | 对比截图 + 曲线 |
| 4 | 读 libwebrtc 码率路径：在 CLion 里跑 `GoogCcNetworkControllerTest.ReactsToChangedNetworkConditions`（`goog_cc_network_control_unittest.cc` 第 295 行）下断点，从 `GoogCcNetworkController::OnTransportPacketsFeedback`（`goog_cc_network_control.cc` 第 406 行）走到 `delay_based_bwe.cc`、`loss_based_bwe_v2.cc`；再看目标码率怎么到 `VideoStreamEncoder::OnBitrateUpdated`（`video/video_stream_encoder.cc` 第 2458 行） | 3 h | 码率路径调用链图 |
| 5 | 读 libwebrtc NACK 路径：跑 `TestNackRequester.NackOnePacket`（`nack_requester_unittest.cc` 第 108 行），看 `NackRequester::OnReceivedPacket`（`nack_requester.cc` 第 153 行）怎么发现缺包；发送端看 `RTPSender::OnReceivedNack`（`rtp_sender.h` 第 92 行） | 2 h | NACK 路径调用链图 |
| 6 | N17 收尾：“理解 M1～M3”文档 + **模拟面试** | 2 h | 文档 + 打分 |

行号都是 2026-12-22 在本地源码里核对的，换版本后以实际为准。

## 并行任务

- **E**：把 N6 的码控结论（CBR / VBR 在网络受限时的表现）和本周的自适应码率放在一起，写一段“IPC 在弱网下怎么保流畅”的面试回答。

## 资料

- libwebrtc `modules/congestion_controller/goog_cc/`、`modules/video_coding/nack_requester.*`
- GCC 论文：*Analysis and Design of the Google Congestion Control for WebRTC*（只看结构图和结论）
- RFC 3550（RR）、REMB 草案、TWCC 草案

## 验收

- 限带宽时码率自动降下来，有对比截图和曲线
- 两张 libwebrtc 调用链图
- 能脱稿回答上面 5 个问题

## 本周不学

- GCC 里 trendline 滤波 / 卡尔曼滤波的数学细节
- 自己实现 TWCC 发送端估计（只用丢包率 + REMB）
- libwebrtc 的其他模块（音频、Jitter Buffer 内部、渲染）

## 本周记录（周末填）

- 实际用时：
- 碰到的问题（写进问题案例库）：
- 下周要调整的：
