---
name: lean-context
description: Read only what the task needs, so the context window lasts
category: Token economy
---

# Lean context

Use this on every task in a large codebase. Input tokens are spent on everything you read.

1. Search before reading: find the symbol or string, then open only those files.
2. Read a range, not the whole file, when you know where to look.
3. Never read the same file twice. Note what you need the first time.
4. Limit command output: filter, count, or take the first and last lines. Do not print whole logs,
   lock files, build output, or generated code.
5. Skip what cannot matter: dependencies, build folders, binaries, minified files.
6. When output is long, keep the three lines that matter and drop the rest from your reasoning.

Rules
- If you need a whole large file, say why first.
- Prefer one precise search to several broad ones.
- Do not paste file contents back to the user; point to the path and line.
