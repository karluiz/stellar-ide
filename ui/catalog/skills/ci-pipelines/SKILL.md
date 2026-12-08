---
name: ci-pipelines
description: Build a pipeline that is fast, repeatable, and fails for real reasons
category: Operations
---

# Ci pipelines

Use this when creating or fixing continuous integration and delivery.

1. Order stages from cheapest to dearest: lint, build, unit tests, integration, deploy.
2. Pin tool and image versions so a run is repeatable.
3. Cache dependencies by lock-file hash.
4. Run independent jobs in parallel. Fail fast.
5. Keep secrets in the platform's secret store, scoped to the jobs that need them.
6. Make deploys reversible and gated on the checks.

Rules
- A flaky test is a failing test: fix or quarantine it, never retry until green.
- The pipeline runs the same commands a developer runs locally.
- Never print secrets in logs.
