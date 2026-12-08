---
name: codebase-exploration
description: Learn an unfamiliar codebase quickly and report what matters
category: Workflow
---

# Codebase exploration

Use this before working in code you have not seen.

1. Read the README, the build file, and the top-level layout.
2. Find the entry points: main, routes, handlers, commands.
3. Trace one real request or command from entry to storage and back.
4. Note the conventions: naming, error handling, tests, where configuration lives.
5. Search for the terms of the task and read the callers as well as the definitions.

Report
- What the system does and its main parts, in a short list.
- The files that matter for the task, with paths.
- What you checked and what you did not.
Do not change files while exploring.
