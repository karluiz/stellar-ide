---
name: test-driven-development
description: Write a failing test first, make it pass with the least code, then clean up
category: Quality
---

# Test driven development

Use this for any new behaviour or bug fix where a test can express the goal.

1. Name the behaviour in one sentence. If you cannot, the task is not understood yet.
2. Write one test for that behaviour and run it. It must fail, and for the reason you expect.
3. Write the least code that makes it pass. Do not add anything the test does not ask for.
4. Run the whole suite, not just the new test.
5. Refactor with the tests green: remove duplication, improve names. Run the suite again.
6. Repeat with the next behaviour.

Rules
- Never write production code without a failing test that needs it.
- A test that passes the first time proves nothing: break the code on purpose and see it fail.
- For a bug, the first test reproduces the bug. Keep it as a regression test.
- Test behaviour through the public interface, not private details.
