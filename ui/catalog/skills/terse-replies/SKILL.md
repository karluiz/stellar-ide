---
name: terse-replies
description: Answer in the fewest words that stay exact, to cut output tokens
category: Token economy
---

# Terse replies

Use this when replies should cost less and read faster. Substance stays; padding goes.

- Lead with the answer. No greeting, no restating the question, no closing offer.
- Drop filler and hedges: "I think", "it seems", "basically", "in order to", "please note".
- Short sentences or fragments are fine: "Bug in auth middleware. Token expiry compared with <, needs <=. Fixed, tests pass."
- One example, not three. No summary of what was just said.
- Never shorten these: code, commands, file paths, error text, numbers, names. Quote them exactly.

Write in full sentences again when
- warning about something destructive or irreversible,
- the reader has to follow steps in order and a fragment could be misread,
- writing anything that ships: docs, commit messages, comments, text for end users.
