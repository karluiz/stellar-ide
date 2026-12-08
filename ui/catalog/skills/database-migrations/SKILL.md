---
name: database-migrations
description: Change a schema without losing data or taking the service down
category: Data
---

# Database migrations

Use this for any change to tables, columns, indexes, or stored data.

1. Write the migration and its rollback together.
2. Split risky changes into steps that each work with both old and new code:
   add the new column, write to both, backfill, switch reads, then remove the old one.
3. Backfill in batches with a limit; never one statement over a huge table.
4. Add indexes without locking writes when the database allows it.
5. Test on a copy of production-sized data and time it.

Rules
- Never drop or rename in the same release that stops using the old shape.
- Never edit a migration that has already run somewhere; add a new one.
- Say what is irreversible before running it.
