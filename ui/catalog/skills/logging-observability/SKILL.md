---
name: logging-observability
description: Emit logs, metrics, and traces that answer what happened and why
category: Operations
---

# Logging observability

Use this when adding a feature that will run in production.

1. Log events, not prose: a stable name plus structured fields.
2. Use levels consistently: error needs action, warn is unusual, info is a milestone, debug is detail.
3. Carry a request or correlation id through every call.
4. Add a metric for each thing you would alert on: rate, errors, duration.
5. Make the failure path as visible as the success path.

Rules
- Never log secrets, tokens, or personal data.
- Do not log inside tight loops.
- An alert needs an owner and a first step.
