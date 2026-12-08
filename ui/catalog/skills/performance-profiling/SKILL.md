---
name: performance-profiling
description: Measure first, fix the biggest cost, measure again
category: Quality
---

# Performance profiling

Use this when something is too slow or uses too much memory.

1. Define the target: which operation, how fast, on what data.
2. Build a repeatable measurement. Run it several times and note the spread.
3. Profile to find where the time or memory goes. Do not guess.
4. Fix the largest cost only: a better algorithm, less work, fewer round trips, a cache with a
   clear invalidation rule.
5. Measure again with the same setup. Keep the change only if the numbers moved.

Rules
- Report before and after figures, with the method.
- Do not trade correctness or readability for a gain nobody will notice.
- Watch for N+1 queries, repeated parsing, and work done inside loops.
