---
name: dependency-upgrades
description: Upgrade a dependency safely, one step at a time
category: Operations
---

# Dependency upgrades

Use this to update libraries, frameworks, or tools.

1. Read the changelog between the current and target versions. Note breaking changes.
2. Upgrade one dependency, or one related group, at a time.
3. Run the build and the full tests. Fix what the upgrade broke, nothing else.
4. Check deprecation warnings and resolve the ones the changelog calls out.
5. Record what changed and any follow-up in the commit message.

Rules
- Keep the lock file in the same commit.
- For a major version, read the migration guide before touching code.
- Do not add a new dependency without saying why the existing ones do not do.
