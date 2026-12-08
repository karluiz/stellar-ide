---
name: error-handling
description: Handle failures on purpose: detect, report, and recover or stop
category: Quality
---

# Error handling

Use this when writing code that can fail: input, files, network, other services.

1. List what can fail at each boundary.
2. For each, choose: recover (retry, fallback), report to the caller, or stop.
3. Validate input at the edge; trust it inside.
4. Give errors a type or code the caller can branch on, and a message a person can act on.
5. Clean up on every path: close, release, roll back.

Rules
- Never swallow an error silently.
- Retry only what is safe to repeat, with a limit and backoff.
- Do not put secrets or personal data in error messages.
- Test the failure paths, not only the happy one.
