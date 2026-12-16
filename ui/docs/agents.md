An agent is one Markdown file in `.stellar/agents/`. The lines between the two `---` are its attributes; everything after is the instruction the agent follows on every run.

```
---
name: bug-hunter
description: Finds and fixes defects
tools: Read, Grep, Glob, Edit, Bash
orchestrator: false
---
You fix defects. Reproduce first…
```

### Attributes

**name** —
How the agent is called in the chat picker, in workflows, and when another agent delegates to it. Lowercase with hyphens.

**description** —
One line saying when to use it. An orchestrator reads this to decide who gets a task, so say what the agent is for, not how it works.

**tools** —
What the agent may use, separated by commas. Leave it out to allow everything.
`Read` `Grep` `Glob` read and search files · `Edit` `Write` change them · `Bash` runs commands · `WebFetch` `WebSearch` reach the web · `Task` delegates.

**disallowedTools** —
The opposite list: everything is allowed except these.

**orchestrator** —
`true` makes the agent a team lead. In chat it is given every other agent in this workspace and may hand them work. `false`, or no line at all, means it works alone with only its own instructions.

### Skills

A skill is a method kept in `.stellar/skills/NAME/SKILL.md`. Attach skills opens the list; attached skills are written as a block at the end of the file, and the agent reads them before it starts. Edit that block through Attach skills, not by hand.

### Who runs when

- **Chat** talks to the agent named in the composer. Click the name to change it.
- **Workflows** name an agent for each step.
- **Review** uses `code-reviewer`; knowledge updates use `wiki-curator`.

### While typing

Inside the attributes, Ctrl+Space lists the attributes still missing and the values each one accepts.
