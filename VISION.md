# Stellar Product Vision

Use this document when planning features, evaluating trade-offs, writing implementation plans, or reviewing whether work advances Stellar's product objective. `PRODUCT.md` describes the current product; this document describes the direction.

## Objective

**Maximize verified, accepted software changes per hour of human supervision.**

Stellar should let a developer define what “done” means, delegate execution to agents, work on something else, return for consequential decisions, and review trustworthy evidence before integrating the result.

Optimize for useful outcomes and reduced human attention. Agent count, generated lines, token volume, and elapsed autonomous time are secondary measurements.

## Target user

The primary user is a **human AI orchestrator**: a developer working across one or more repositories who directs one or several coding agents.

The human owns:

- Intent and product judgment.
- Architecture and consequential trade-offs.
- Constraints, permissions, and risk tolerance.
- Acceptance criteria.
- Review and integration decisions.

Agents own bounded execution:

- Repository exploration within the supplied context.
- Implementation and routine technical choices.
- Running checks and correcting failures.
- Producing evidence and reviewable changes.
- Returning questions, blockers, and results to the human.

## Product promise

> **Define the outcome. Let agents execute. Intervene only where human judgment matters. Review proof and integrate with confidence.**

The primary product surfaces are decisions, attention, evidence, review, and delivery. Chat is the instruction channel that connects them.

## Research findings

These findings come from developer surveys, real agent-session analysis, official product documentation and issues, and practitioner reports from 2025–2026.

### Verification creates trust

The [2026 Stack Overflow Developer Survey](https://survey.stackoverflow.co/2026/ai/data) found:

- 48% trust AI when they can easily verify its output; only 7% trust it for important decisions.
- 76.5% validate answers by running them locally.
- 63.9% compare output against the codebase.
- 53% inspect tests or security implications.
- Only 9.6% use answers as-is.

Completion must therefore include evidence, not only an agent's summary.

### Humans retain planning control

Anthropic's analysis of approximately [400,000 Claude Code sessions](https://www.anthropic.com/research/claude-code-expertise) found that people make about 70% of planning decisions while agents make about 80% of execution decisions.

Stellar should make intent, constraints, trade-offs, and acceptance criteria explicit and editable while allowing execution to remain highly autonomous.

### Parallelism moves the bottleneck to review

A practitioner running [15 parallel coding agents](https://www.alexdunlop.com/writing/claude-code-worktrees) reported that review and overlapping merge conflicts consumed more time than the preceding work. Smaller tasks, frequent review, and shared ticket/worktree context improved the workflow.

Additional concurrency must be accompanied by review-size control, dependency awareness, and integration support.

### Supervision should happen by exception

[VS Code Agent Sessions](https://code.visualstudio.com/blogs/2026/02/05/multi-agent-development) and [Orchestrator.inc](https://github.com/AgentWrapper/agent-orchestrator) both consolidate sessions and emphasize work that needs human attention.

Running agents should remain quiet unless they need a decision, encounter a consequential failure, require permission, or produce work ready for review.

### Steering and execution-state clarity are essential

[VS Code's agent controls](https://code.visualstudio.com/blogs/2026/03/05/making-agents-practical-for-real-world-development) include mid-response guidance, queued follow-ups, deterministic hooks, and browser validation.

A detailed [VS Code worktree issue](https://github.com/microsoft/vscode/issues/336620) demonstrates the trust problems caused by unclear repository, branch, isolation, commit, push, and cleanup state.

Execution location and the effect of every consequential action must be persistent and understandable.

## Product principles

1. **Evidence before confidence.** Every completed coding task should expose its acceptance criteria, checks, outputs, changed files, and unresolved risks.
2. **Human control at decision boundaries.** Plans, permissions, remote actions, knowledge writes, and integration remain explicit where their consequences warrant human judgment.
3. **Attention by exception.** Consolidate work into one queue ordered by what needs the human next.
4. **Immediate, reversible steering.** A person can correct drift, pause safely, stop, restore, or fork without losing useful context.
5. **Small, frequent review.** Prefer coherent task-sized changes and incremental feedback over large end-of-run diffs.
6. **Isolation with transparent state.** Repository, worktree, branch, execution location, lifecycle, and recovery state must agree across the interface.
7. **Delivery is part of the task.** Verification, PR creation, CI, review comments, conflicts, and integration belong to the same ownership loop.
8. **Controlled, durable knowledge.** Memory remains local, inspectable, portable, and subject to human review.
9. **Harness independence.** Task contracts, evidence, review, and knowledge should outlive any individual model or agent harness.
10. **Calm execution.** Show readable status and meaningful events without requiring the human to watch tool streams.

## Existing strengths to preserve

Stellar already provides:

- Parallel chats, reusable workflows, comparisons, and isolated Git worktree tasks.
- Persistent checkpoints, hunk-level restoration, and verification records.
- Token and cost receipts.
- Multi-repository workspaces.
- Shared, editable agent definitions and skills.
- Local, human-reviewed knowledge and episodic memory.
- A calm activity model that summarizes implementation noise.

Build the roadmap by connecting these strengths into a continuous supervision → evidence → feedback → delivery workflow.

# Roadmap backlog

Priority reflects user value, dependencies, and fit with the objective. Effort labels are relative: **M** = moderate, **L** = large.

## P0 — Core orchestrator experience

### P0-1 · Living task contract and Plan → Build handoff — M

Capture each task as editable Markdown containing:

- Goal.
- Relevant context.
- Constraints and prohibited changes.
- Permitted repositories and write scope.
- Acceptance criteria: “Done when…”.
- Required verification.

Ask mode researches and refines the contract. Approval starts a fresh Build session using it. Relevant sections flow to subagents and reviewers.

**Outcome:** every requirement can be traced to a diff and evidence, and complex work cannot mutate files before plan approval.

### P0-2 · Evidence-backed completion — M

Extend Verification into a completion bundle containing:

- Acceptance criteria with pass/fail/not-verified status.
- Commands, exit states, and bounded outputs.
- Before/after behavior.
- Screenshots or browser artifacts for UI work.
- Independent review findings.
- Files changed outside the declared scope.
- Remaining risks and unverified assumptions.

**Outcome:** a reviewer can assess completion without rerunning the whole task, and failed or missing required checks prevent a verified state.

### P0-3 · Unified Attention Inbox — M

Create one queue across chats, workflows, isolated tasks, and comparisons with states such as:

- Needs a decision.
- Permission or approval waiting.
- Verification failed.
- Review ready.
- Conflict or integration blocked.
- Running.
- Completed.

Each row provides one clear next action: Answer, Steer, Review, Retry, Resolve, or Open PR. Support repository, agent, and urgency filters. Connect system notifications with digest and quiet-running options.

**Outcome:** the user can identify where attention is needed without scanning transcripts or agent graphs.

### P0-4 · Mid-run steering and safe pause — M

Provide three distinct controls:

- **Steer now:** deliver a correction at the next safe tool boundary while preserving context.
- **Pause:** prevent further actions while preserving a recoverable session and workspace.
- **Stop:** terminate the run using existing checkpoint behavior.

Allow queued instructions to be reordered or cancelled. Preserve run-scoped constraints such as “only modify this component.”

**Outcome:** a user can redirect drift without waiting for completion or losing the current session.

### P0-5 · Review comments routed to the owning agent — M

Allow comments on a diff line, file, requirement, or verification result and route them into the originating session.

Support requesting changes, accepting individual hunks, asking for explanations, converting corrections into task constraints, and rerunning affected checks after revision.

**Outcome:** review feedback produces a revised diff and updated evidence in the same task without manual prompt transfer.

## P1 — Complete the delivery loop

### P1-1 · Branch, PR, CI, and review ownership loop — L

Provide an explicit delivery workflow:

1. Preview the branch and editable commit message.
2. Commit locally.
3. Push with separate confirmation.
4. Create a PR with an editable title and body.
5. Display PR, CI, review, and merge state in the Attention Inbox.
6. Route failed checks and review comments to the agent that owns the branch.

Keep local commit, push, PR creation, and merge as separately named actions.

**Outcome:** a task moves from approved diff to approved PR while retaining its session, evidence, and ownership.

### P1-2 · Reproducible worktree environments — M

Add repository environment profiles for base branch selection, setup commands, dependencies, required ignored configuration, shared caches, development servers, port allocation, readiness checks, cleanup, and restoration.

**Outcome:** two isolated tasks can install, run, and verify themselves without manual setup or port collisions.

### P1-3 · Cross-task dependency and conflict planning — L

Use task contracts and changed-file data to:

- Warn when tasks target the same files or related interfaces.
- Show ticket/worktree dependencies during planning.
- Recommend sequential execution for coupled work.
- Suggest smaller task boundaries before dispatch.
- Preview integration order and likely conflicts.
- Refresh completed work against the latest target before final review.

**Outcome:** users see overlap before integration, and dependent tasks carry relevant decisions and interface changes.

### P1-4 · Autonomy budgets and deterministic guardrails — M

Build on existing receipts with per-run cost and turn limits, workspace budget totals, retry and concurrency policies, protected paths, required approvals, and separate confirmation for remote or destructive actions.

**Outcome:** unattended work stops at configured limits and reports exactly why it stopped.

### P1-5 · Additional harness support — L

Introduce a stable harness adapter contract, then evaluate Codex followed by OpenCode. Keep shared agent definitions, skills, task contracts, evidence, review, and knowledge independent of the harness.

**Outcome:** the same orchestration workflow works across at least three harnesses without harness-specific product behavior.

## P2 — Extend supervision and organizational use

### P2-1 · Remote and mobile steering — L

Allow status review, answers, bounded approvals, steering, and evidence inspection from a browser or phone while execution remains on the user's machine.

### P2-2 · Review-derived knowledge improvements — M

Turn repeated review corrections into proposed updates to agent definitions, skills, or workspace guidance. Route every proposal through human knowledge review.

### P2-3 · Team policy and audit views — L

Add organization-approved harnesses, permission profiles, retention policies, provenance exports, and an audit trail covering prompts, approvals, checks, remote actions, and merges.

## Recommended release sequence

1. **Supervision:** Attention Inbox, mid-run steering, and notification rules.
2. **Trusted review:** task contracts, evidence-backed completion, and inline review feedback.
3. **Delivery:** PR/CI ownership, reproducible environments, and conflict planning.
4. **Scale:** budgets, additional harnesses, remote supervision, and team controls.

## Success metrics

The north-star metric is:

> **Verified, accepted changes per hour of human supervision.**

Supporting metrics:

- Active human minutes per accepted task.
- Percentage of completed tasks with all declared acceptance checks evidenced.
- Time from agent completion to human acceptance.
- First-pass review and CI acceptance rates.
- Number of steering interventions per task.
- Integration conflict rate.
- Cost per accepted task.
- Percentage of notifications that lead to a necessary human action.

## Agent decision guide

When evaluating a proposed feature or implementation, ask:

1. Does it reduce the human attention required to reach an accepted result?
2. Does it make intent, execution state, evidence, or consequences clearer?
3. Does it shorten review and integration rather than only accelerating generation?
4. Can the human steer, recover, and understand what happened?
5. Does it preserve local control of code, knowledge, permissions, and cost?
6. Does it work coherently across multiple tasks and repositories?

Prioritize work that produces verified outcomes with less supervision, smaller reviews, and safer integration.
