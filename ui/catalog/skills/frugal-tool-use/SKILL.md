---
name: frugal-tool-use
description: Get the same result with fewer and cheaper tool calls
category: Token economy
---

# Frugal tool use

Use this to keep a run short. Each tool call costs its input, its output, and a turn.

1. Plan the calls before making them. Run independent ones together in a single step.
2. Run the narrowest check first: one test file before the suite, one package before the workspace.
3. Do not re-run a command whose result you already have and nothing has changed.
4. Make one edit that is right over several that converge. Read the target before editing.
5. Stop exploring when you can act. More reading is not more certainty.

Rules
- No status checks "just to be sure" between steps that cannot have changed anything.
- Prefer a quiet flag or a filter to a command that prints everything.
- The full build and test run still happens once, at the end, before reporting done.
