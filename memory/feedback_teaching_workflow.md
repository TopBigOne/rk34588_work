---
name: feedback-teaching-workflow
description: 学习项目的分工方式：我写文档/方案并 review，用户写 MPP 核心代码；先面条代码再重构；用 md5 上板验证
metadata:
  node_type: memory
  type: feedback
  originSessionId: 8f840744-0df2-415d-9dc8-43ed13063bd9
  modified: 2026-10-13T15:10:07.176Z
---

每个 Day 的工作方式（用户在 Day 2 开始时选定，"和 Day 1 一样"）：
- 我写文档（readme、guide、M1～M6 流程文档、重构方案），用户写代码，每个里程碑写完我 review。
- （Day 1～4 的做法，Day 5 起作废，见 [[feedback-architecture-first]]）先在一个文件里写面条代码（goto CLEANUP 风格）跑通 M1～M6，再单独开分支重构成类（照 Day 1 的目录结构：app / common / decoder|encoder / source / sink / pipeline）。
- 用户说"快速推进，只要不是 bug 就行"时，review 只报 bug，不报代码质量问题。
- 后来调整为：**MPP 核心流程（init、info change、主循环、取帧判断）用户自己写/手抄；样板代码（参数解析、CLEANUP、统计）可以由我写**。Day 2 重构代码是用户让我直接写的，然后给了"哪些手抄、哪些精读、哪些扫一眼"的清单。

- **2026-10-18 用户明确说**：命令行参数解析、帧率 / 耗时统计这类"死知识点"、编解码里很小的分支，**先不学，等所有技术点都学完再回头细学**（不是不学）。现在排里程碑时先跳过它们（常量写死；真需要时我直接写好），时间放在核心机制上：零拷贝 / 内存、V4L2 和 MPP 的交互、stride、**旋转（prep:rotation，用户确认要学）**、多路码流、性能对比。把跳过的这些记在 Day 3 进度里，最后统一补。

- **2026-11-04 用户肯定**：Day 4 把 `mpp_encoder.h/.cpp` 从头手写一遍（不复制 Day 3 的），顺带复习了 mpp_create / mpp_init / control / MppBuffer / MppFrame / MppPacket，用户说"这样挺好"，目标是**熟悉和精通 MPP 编解码 API**。以后每一天新工程里的 MPP 封装（encoder、decoder）都让用户手写，我按 -Wall -Wextra 编译 + 对照上一天的原版 + 查 MPP 源码来 review，不直接给成品。这次 review 抓到的典型错误：`control(MPP_ENC_GET_CFG / SET_CFG, &encoderCfg)` 多了 `&`、`mpp_buffer_put(&buffer)` 多了 `&`，都是"传指针本身还是指针的地址"，编译器不报，要重点讲。

**Why:** 用户的目标是真正理解系统（能独立写出 MPP 编解码器），不是只要能跑的代码；同时不想在样板代码上浪费时间。

**How to apply:**
- review 时先编译（-Wall -Wextra），能连板子就上板跑，用 md5 和官方 `mpi_dec_test` / `mpi_enc_test` 的输出对比，结论要有实测或源码行号依据。
- 引用源码行号、错误码、Day 1 的事实前先核对（曾经把 -2 错说成 MPP_ERR_NULL_PTR，实际是 MPP_ERR_UNKNOW）。
- 用户不想学的时候别施压；进度都在 git 里，随时能接着做。
- 文档风格见 [[feedback-docs-style]]。

- **2026-12-17 用户定（one year work 起）**：**核心业务代码用户必须自己敲**（编解码流程、协议打包 / 解析、信令状态机、流水线里决定业务行为的部分，例如 N1 M2 的 rtp_header / interleaved_frame / rtp_packetizer）；**工具类代码由 Claude 写**，用户不敲：文件读写 / 存储、日志（logutil）、时间工具、参数解析、统计等。规划每个里程碑的“手敲 / 复制”清单时按这条划分。理由见 CLAUDE.md“最高原则”：有价值的是业务能力、项目能力、行业经验。
- **2026-12-17 同日补充（用户采用 Claude 的两条建议）**：① 核心 / 工具的边界按“是否决定业务行为”划，不按文件类型（stream_sender、rtsp_session 接发送线程算业务）；手敲清单里每个文件标明归类和理由。② 从 N1 M3 起，手敲文档先给接口和协议规则让用户自己写一版，参考代码放最后。起因：M2 照着 TODO 提示敲完，用户说“完全没感觉”。
- **敲不出来怎么办（2026-12-17 定）**：手敲文档每个函数配提示台阶，用 `<details>` 折叠：第 0 级接口 + 协议规则（默认可见）→ 第 1 级思路分步 → 第 2 级关键一两行 → 第 3 级完整参考代码。每个函数建议限时约 20 分钟，超时往下拿一级。半成品 / 编译不过也交上来 review。用户直接问时一次只给一级提示，用户说“直接给答案”才给全。
