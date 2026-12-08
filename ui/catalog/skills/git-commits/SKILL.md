---
name: git-commits
description: Make small commits whose messages explain why
category: Workflow
---

# Git commits

Use this whenever work is saved to version control.

1. Look at what changed (`git status`, `git diff`). Never stage blindly.
2. Group changes so each commit does one thing and builds on its own.
3. Write the subject in the imperative, under about 70 characters, saying what the commit does.
4. In the body, say why: the problem, the choice made, anything surprising.
5. Leave out generated files, secrets, and unrelated edits.

Rules
- Follow the repository's existing message style.
- Never rewrite published history or force-push a shared branch without being asked.
- Commit or push only when the user asks for it.
