---
name: api-design
description: Design an interface that is hard to misuse and easy to evolve
category: Design
---

# Api design

Use this before adding or changing a public function, endpoint, or schema.

1. Write three realistic calls from the caller's side first. Design from those.
2. Name things for what they mean to the caller, consistently with the existing interface.
3. Make invalid states impossible to express: required fields, enums over strings, units in names.
4. Decide errors deliberately: what can fail, how the caller tells failures apart.
5. Plan for change: versioning, optional fields with defaults, no breaking renames.
6. Document each parameter, the result, and one example.

Rules
- Prefer few, composable operations over many special cases.
- Be idempotent where a caller might retry.
- Paginate anything that can grow without bound.
