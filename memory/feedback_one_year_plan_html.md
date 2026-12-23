---
name: feedback-one-year-plan-html
description: one_year_plan/ 周计划、one_year_plan 概览、av_rd_training_plan 总纲都只有 html，没有 md；以后直接改 html
metadata:
  type: feedback
---

2026-12-22 用户让把 `one_year_plan/` 下的周计划全部从 md 转成 html（pandoc `-f gfm -s --toc`，加原来那段内联 style，.md 链接改指 .html），并删掉原来的 md：“以后用 html”。同一天根目录的 `one_year_plan`（概览 + 进度表）和 `av_rd_training_plan`（总纲）也删掉 md、只留 html。

**Why:** 用户在浏览器里看文档（`doc_index.html` 是入口），不想维护 md 和 html 两份。

**How to apply:** 新建或修改周计划时直接写 / 改 `one_year_plan/第NN周_*.html`，不要再建 md；改进度表（`one_year_plan.html` 第 7 节）、总纲、导航链接也都直接改 html。其他目录（2_nvr_work、3_one_year_work）目前还是 md 为主、html 由 md 生成，没说要改。相关：[[project-nvr-phase]]
