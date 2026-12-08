---
name: pull-requests
description: Open a pull request a reviewer can understand in two minutes
category: Workflow
---

# Pull requests

Use this when a branch is ready for review.

1. Rebase or merge the target branch and run the full checks locally.
2. Title: what changes for the user or the system, not the file names.
3. Description, in this order: the problem, the approach, how it was tested, what to look at
   first, and anything deliberately left out.
4. Keep the diff focused. Move unrelated cleanups to another pull request.
5. Add screenshots or output for anything visible.

Rules
- State plainly what was not tested.
- Link the issue or ticket if there is one.
- Answer review comments with a change or a reason, never silence.
