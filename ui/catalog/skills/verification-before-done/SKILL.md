---
name: verification-before-done
description: Prove the work is finished before saying it is
category: Quality
---

# Verification before done

Use this at the end of every task, before reporting.

1. Re-read the original request. Check each part was done.
2. Run the build and the tests now, not from memory. Read the output.
3. Exercise the change the way a user would: run the command, open the screen, call the endpoint.
4. Look at the full diff for leftovers: debug output, commented code, unrelated edits.
5. Report what was done, what was verified and how, and what was not.

Rules
- "It should work" is not a result. Show the evidence or say it was not checked.
- If a check fails, say so with the output.
- Never claim a test passes that you did not run.
