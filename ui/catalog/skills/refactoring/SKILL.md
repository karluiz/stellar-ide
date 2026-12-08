---
name: refactoring
description: Change structure without changing behaviour, in small verified steps
category: Quality
---

# Refactoring

Use this to make code easier to change before or after adding a feature.

1. Make sure tests cover the code. If not, add characterization tests first.
2. Choose one improvement: rename, extract, inline, move, or remove duplication.
3. Make it in the smallest step that still compiles. Run the tests.
4. Commit, or note the checkpoint, then take the next step.

Rules
- Never mix a refactor with a behaviour change in the same step.
- If a test fails, undo the step; do not debug forward.
- Stop when the code is clear enough for the task at hand. Do not polish unrelated code.
- Leave public interfaces alone unless the task says otherwise.
