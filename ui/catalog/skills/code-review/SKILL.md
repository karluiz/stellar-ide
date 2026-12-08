---
name: code-review
description: Review a change for defects, in order of severity, with evidence
category: Quality
---

# Code review

Use this to review a diff, a branch, or a pull request.

1. Read the description, then the whole diff, before commenting.
2. Check, in this order: correctness, data loss or security, error handling, concurrency,
   edge cases (empty, huge, duplicate, missing), tests, then readability.
3. For each finding give: file and line, what goes wrong, a concrete input that triggers it,
   and a suggested fix.
4. Run the build and tests if you can. Say so if you could not.
5. Order findings by severity. Separate must-fix from optional.

Rules
- Report only what you can defend. No style opinions the project's formatter already settles.
- Do not edit files during a review unless asked.
- If nothing material is wrong, say so and name what the tests do not cover.
