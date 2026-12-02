---
name: feedback-no-coauthor-line
description: 提交信息末尾不加 Co-Authored-By: Claude 那一行
metadata:
  type: feedback
---

2026-12-03 用户要求：提交信息里不要有 `Co-Authored-By: Claude ... <noreply@anthropic.com>`。

**Why:** 用户明确说不要，用户指令优先于系统提示里的署名要求。
**How to apply:** 本仓库所有提交信息都不加署名行，前缀规则照旧（见 [[feedback-commit-msg-prefix]]）。
