---
name: feedback-svg-single-milestone
description: 2026-12-10 用户定：画某个里程碑的 SVG 只画这个里程碑自己的全部流程，不出现"同 M2""M3 的……"这类字眼，别的里程碑当作不存在
metadata:
  type: feedback
---

画 Mx 的 SVG 时，只画 Mx 的完整逻辑流程，图里不出现别的里程碑（不写"同 M2""M5 也是这个调用""以 M5 为例"）。别的里程碑当作不存在，前面里程碑做过的部分也要在图里画全。

**Why:** 用户 2026-12-10 看 N0 代码时觉得流程"很绕脑子"；图里一提别的里程碑，就得在几个里程碑之间来回对照。之前 m2 的 rga_paste_into_cell.svg 用了 M5 的 composeMosaicByClock 当例子，就是反例。

**How to apply:**
- 图里的例子、函数名、行号、日志都用这个里程碑自己的代码（M2 的图用 composeNextMosaic、m2_compose_mosaic.cpp，不用 M5 的）
- 图里的"之后会怎样"只画到这个里程碑的终点（M2 到写抓图文件为止，没有编码器）
- 和 [[feedback-milestone-doc-structure]] 一致：里程碑文档独立、直白，不和别的里程碑扯在一起
- 画完用 Chrome 无头渲染检查（见 [[feedback-docs-style]]）
