# 第 56 周（2027-12-13 ～ 12-19）：N16 ZLMediaKit · M3 嵌进板子程序 + M4 Hook 鉴权

> **所属**：延伸（第 53 周起，2026-12-22 新增） · [N16 ZLMediaKit](../2_nvr_work/README.md) ｜ [← 第 55 周](第55周_N16_M1M2_ZLM转协议路径和线程模型.md) ｜ [第 57 周 →](第57周_N17_M1_WHIP推流和SFU.md) ｜ [概览](../one_year_plan.md)
> **投入**：主线约 15 小时，并行约 5 小时（20 小时是上限，不是指标）
> **细化程度**：草案（开始本周前，按前面的实际进度再细化）
> **状态**：⬜

## 本周目标

不再“板子程序 RTSP 推流 → 另一个 MediaServer 进程”，而是用 ZLM 的 C API 把它当成库链进板子程序：摄像头 → MPP 编码 → 直接交给进程内的 ZLM，一个进程就是一台支持多协议的 IPC。再配上推流、播放的 Hook，做最简单的鉴权。

## 学完能回答的问题

1. `mk_media_create`、`mk_media_init_track`（头文件第 90 行；旧的 `mk_media_init_video` 注释里写了“请改用 mk_media_init_track”）、`mk_media_input_h264` 分别做什么？时间戳的单位是什么？
2. SPS、PPS 要不要单独送？每个 IDR 前要不要带？
3. 嵌进进程和“独立 MediaServer + RTSP 推流”比，少了哪几步、CPU 和延迟差多少？
4. `on_publish`、`on_play` Hook 是谁调谁？Hook 服务挂了会怎样？
5. 真实 IPC 产品里，多协议输出一般怎么做？

## 开始前要准备好

- 板子上已经有交叉编译好的 ZLM（`cam_dual_stream_push` 用的那份，2026-12-07 版本 `44c2b03`）。C API 默认会编（`CMakeLists.txt` 第 38 行 `option(ENABLE_API "Enable C API SDK" ON)`，2026-12-22 核对），确认板子上有 `libmk_api.so`。
- 参考：`api/include/mk_media.h`（`mk_media_create` 在第 47 行，`mk_media_input_h264` 在第 186 行，2026-12-22 核对）；`api/tests/h264_media_server.c` 就是“读 H.264 → 喂给进程内 ZLM”的最小示例，照它改。
- 代码分工：MPP 编码帧 → `mk_media_input_h264`（时间戳、SPS/PPS 怎么处理）是业务，用户手敲；Mac 上的 Hook HTTP 服务、运行脚本由 Claude 写。

## 主线任务

| # | 任务 | 预计 | 做完得到什么 |
|:---:|---|:---:|---|
| 1 | 读 `mk_media.h` 和 `api/tests` 的示例，写出调用顺序：初始化 → 建 media → 加视频轨 → 循环输入帧 → 释放 | 2 h | 调用顺序图 |
| 2 | 板子程序：Day 4 摄像头 + MppEncoder → `mk_media_input_h264`；VLC / 浏览器从 RTSP、RTMP、HTTP-FLV、HLS 都能看 | 5 h | 一个进程的多协议 IPC |
| 3 | 和 `cam_dual_stream_push`（独立 MediaServer）比 CPU、延迟 | 2 h | 对比表 |
| 4 | 配 `on_publish`、`on_play`（`conf/config.ini` 第 311、314 行附近，2026-12-22 核对），Mac 上一个小 HTTP 服务检查 token；带错 token 拉流被拒 | 3 h | 鉴权跑通 |
| 5 | N16 收尾：“理解 M1～M4”文档 + **模拟面试** | 3 h | 文档 + 打分 |

## 并行任务

- **E**：想一想 N5 的 mini NVR 如果要对外提供多协议观看，用本周的嵌入方式还是独立 ZLM 进程，写一段理由。

## 资料

- `api/include/mk_*.h`、`api/tests/`
- ZLM Wiki 的 Hook 说明

## 验收

- 板子一个进程，4 种协议都能看
- 嵌入 vs 独立进程的 CPU、延迟对比表
- 错 token 被拒，日志里能看到 Hook 调用
- 能脱稿回答上面 5 个问题

## 本周不学

- ZLM C++ 内部 API（只用 C API）
- 录像、截图、转码等其他 API
- HTTPS、集群

## 本周记录（周末填）

- 实际用时：
- 碰到的问题（写进问题案例库）：
- 下周要调整的：
