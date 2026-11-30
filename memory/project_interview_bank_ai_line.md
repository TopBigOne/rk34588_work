---
name: project_interview_bank_ai_line
description: 第 49 周面试题库「5 AI」线：11 题清单已和用户定好，2026-12-03（周四）开写，分两批
metadata:
  type: project
---

2026-11-30 列好清单，用户说周四（2026-12-03）写。还没动笔。

位置：`3_one_year_work/99_other_work/claude_reference/第49周_面试专项_音视频/5_AI/`（目录还没建）。格式照 `3_传输/05_丢包了怎么办_NACK_PLI_FEC.md`：先自己答 / 30 秒版答案 / 追问三层 / 我的实测数据 / 依据 / 容易答错的地方；数字标出处和行号，没测的写「未实测」或「推断」。

**素材情况（已核对）**
- N10 M0～M3 全部**没上板**、模型转换没跑；N10 的数字都是 Mac 单测造的数据（`N10_work/n10_ai_event/claude_reference/1_实现记录.md`，133 行）
- 板上数字只有 N5 M3（`N5_work/n5_mini_nvr/claude_reference/1_实现记录.md` 第 58～69 行）：detect 23.1%、NPU 47%、RGA 26%、零拷贝 detect 24.2%→9.0%、总 CPU 87.6%→72.9%、最多 12 人、板上 runtime 1.5.2 / 驱动 0.9.2
- Day 6 没有 AI 内容，只在流水线题里引用
- 索引里这条线开头加一句"在哪测的"（同传输线）

**题目（第一批 01～06，第二批 07～11 + 更新索引、检查链接）**
01 模型部署：toolkit / runtime / 驱动版本对齐；难题 v8 模型 toolkit 2.3.2 vs 板上 1.5.2
02 letterbox 和坐标换回原图
03 前处理交给 RGA；CPU 读前 sync（链系统线题 05）
04 int8 量化 zp / scale 及问题（周计划第 5 题）
05 YOLOv5 输出解码、stride 顺序检查
06 NMS；难题 demo NMS 跨类别抑制（`classIds[i]` 应为原始下标，行号要核对）
07 YOLOv8 vs v5 后处理（anchor-free、DFL）
08 NPU 三核：core mask、`rknn_dup_context`（全部未上板）
09 检测接入流水线：只留最新一帧的槽、帧何时还给解码器
10 事件录像：状态机、预录从 IDR 开始、PostRoll、最长时长
11 判断 AI 这一路瓶颈（只解码基准、NPU 负载、perf）；零拷贝细节链系统线题 03

**Why:** 估算约 100～120K token，用户按 [[feedback_token_budget]] 安排到周四做。
**How to apply:** 周四开工直接按清单写第一批，不用再重新调研；行号写之前再核对一遍。
