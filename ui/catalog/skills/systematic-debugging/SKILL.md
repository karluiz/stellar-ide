---
name: systematic-debugging
description: Find the root cause with evidence before changing code
category: Quality
---

# Systematic debugging

Use this when something fails, hangs, or gives the wrong result.

1. Reproduce it. Write down the exact command, input, and what happens against what should.
2. Read the whole error and stack trace before forming a theory.
3. Find where reality first departs from expectation: add logging or use a debugger, and halve
   the search space each step (input, middle, output).
4. State one hypothesis and the observation that would disprove it. Test only that.
5. When the cause is confirmed, fix the cause, not the symptom.
6. Add a test that fails without the fix. Run the full suite.
7. Remove temporary logging.

Rules
- Do not change code to "see if it helps". One change, one reason.
- If three fixes have failed, stop and question the assumption they share.
- Say plainly what is verified and what is still a guess.
