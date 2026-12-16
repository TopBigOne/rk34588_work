---
name: feedback-read-source-with-read-tool
description: 看源码、改注释前用 Read 工具，不用 cat/head/sed——rtk 过滤会删掉注释行，导致 Edit 匹配失败、注释重复
metadata:
  type: feedback
---

2026-12-17 给 N1 src 加注释时踩的坑：用 Bash 的 `cat -n` / `head` 看文件，输出经过 rtk 过滤，**注释行被删掉了**。照着这个内容写的 Edit 有的匹配失败，有的把已有注释又加了一遍（video_codec.h、access_unit.h、base64.cpp 出现重复，已合并）。

**Why:** rtk 的 cat/head 过滤为省 token 会去掉注释，显示的不是文件原文。

**How to apply:** 看源码、尤其是改注释之前，一律用 Read 工具。“只改注释”的验证：Apple clang 不支持 `-fpreprocessed`（会静默得到空输出，比对假通过），用去注释脚本比对 HEAD 和工作区的代码记号，并确认输出非空。
