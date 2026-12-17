# Roadmap

What is done, what is next. Newest first in each section.

## Done

- **2026-12-16 · Updates.** Stellar has versions and releases: a tag builds, signs and publishes
  one, and installed copies fetch it in the background and show *Update ready* in the status bar.
  Restarting waits for running agents; `stellar-ide update` does the same from a terminal and
  `--rollback` goes back. Linux x86-64 first; macOS needs a notarized bundle.
- **2026-12-13 · Flight log and cargo hold.** Missions record a flight log (every tool call, landing,
  docking and approval), shown live under the flight plan and filterable by waypoint. Waypoints
  carry cargo chips, and Flights is now a cargo hold: each step's report, findings or changes as a
  card, the knowledge staged, the flight's fuel and its full log. The Live tab is gone; the Crew map
  has its own page.
- **2026-12-13 · Workflows are now Missions.** Launch a mission, watch its flight on the flight
  plan, find past flights under Flights. A chat's agent graph is the Crew map and handed-off work
  is a delegated task, so "mission" means one thing. Files stay in `endurance/`.
- **2026-12-13 · Workflows as a flight plan.** Steps are waypoints on a starfield (dashed ahead,
  a moon circling the one in flight, filled once landed, a docking ring at a gate that needs you,
  broken on lost signal); legs turn solid once flown and pulse into the running step. A mission
  clock and chatter line sit under the canvas, `T+` in the header, and a docked gate opens Approve /
  Send back in the step drawer. Raven's NodeGraph gained waypoint nodes, dashed and flowing links
  and a starfield in our fork.
- **2026-12-13 · GitHub Copilot harness.** A third harness beside Claude Code and Kimi Code,
  driven over ACP (`copilot --acp --stdio`, a preview on GitHub's side): chat, Compare, Endurance
  steps (`harness: copilot`), the knowledge curator and `--harness copilot`. Read-only modes deny
  writes and shell at launch, since Copilot's ACP mode approves tools itself. Checked against a real
  Copilot CLI 1.0.125 (read-only denials hold, Build writes, follow-ups keep context); the
  container uses a fake ACP Copilot.
- **2026-12-13 · Fonts.** Settings › Appearance picks the interface font (Figtree by default, Inter,
  Geist, IBM Plex Sans, Roboto) and the code font (JetBrains Mono, Geist Mono, IBM Plex Mono,
  Roboto Mono), live. Scrollbars now show only while scrolling.
- **2026-12-13 · Endurance tiles like a multiplexer.** Places fill the room with 6px gutters and
  small corners, the text keeps 24px of air inside, the live place's header is tinted, and each
  place's composer is docked at its foot instead of floating as a card.
- **2026-12-13 · Endurance place header.** Each place's header holds its key on a badge (accent
  on the live place), the chat's title, who it is with, and its state in plain words (Running ·
  02:13, ● Landed, ● Needs you, ● Lost signal). The conversation scrolls under a line, not under
  the header.
- **2026-12-13 · Compare redesigned.** One brief card like the chat composer (task, A vs B,
  repository, Compare); before a run, a three-step plan and the earlier comparisons; while one is
  open, its task pinned above two solid lanes, each with its own mission chatter line, an
  Answer | Diff switch, and Review / Keep at its foot.
- **2026-12-13 · Activity panel redesigned.** Ready for you first (code changes and knowledge,
  each with its Review), then the crew with their signs, a Now card with the mission chatter,
  and the run's receipt. Live | Alerts is one switch; an idle panel says Quiet orbit.
- **2026-12-13 · Back and forward.** The mouse's side buttons, a three-finger trackpad swipe or
  Alt+← / Alt+→ step through the places visited: destinations, their tabs, chats and files.
- **2026-12-13 · Theme switching fixed; Dark → Light → Glass.** Light themes no longer apply
  halfway (a pinned window theme left the sidebar dark). The header's appearance button steps
  the current world through Dark, Light and Glass.
- **2026-12-13 · Zoom indicator.** While the interface or editor zoom is not its default, the
  status bar shows it at the right ("Interface 125%", "Editor 110%"); a click resets it.
- **2026-12-13 · Mission chatter.** While a run works, a live line names what the crew is doing
  in its own words, true to the current step ("Surveying the terrain…", "Firing thrusters…"),
  with the mission clock and the literal action. Settings › Mission chatter turns it off. A
  finished turn folds Work activity and the Crew log onto one row under the answer.
- **2026-12-13 · Agent kinds.** Nine signs, one per `category:` (Build, Data, Design,
  Operations, Quality, Research, Security, Workflow, Writing), in the marketplace, the definitions
  list and the agent picker. Agents added from the marketplace keep their category. Existing
  workspaces: add `category:` to an agent's frontmatter to give it its sign.
- **2026-12-13 · Stellar's own icons, the Orbital line.** Sixteen icons for the sidebar, the
  header (with labels), the crew and Recall, drawn for Stellar: a tilted orbit, one solid body,
  checked at 16px. `ui/icons/README.md` has the rules and how to add one.
- **2026-12-13 · Wayland first.** On a Wayland session Stellar runs natively on Wayland, image
  paste included (Raven's Wayland clipboard now reads pictures). The header shows only Close on
  Linux: the compositor owns maximizing and minimizing. `RAVEN_WINDOW_SYSTEM=x11` asks for XWayland.
- **2026-12-13 · Raven updated to upstream 0.3.1.** The GUI library (`third_party/Raven`, fork
  `karluiz/raven-engine`, branch `stellar-upstream-sync`) now carries the 814 upstream commits
  since 2026-10-28 under Stellar's own changes. New in reach: native Wayland, Vulkan device-loss
  recovery, DiffView, find/replace, multiple cursors, folding and spell checking in the text
  editor, Mermaid in Markdown, system notifications, dialogs that return once closed, large X11
  clipboard transfers, and hardened font/image/SVG decoding. The Vulkan headers are fetched at
  configure time when the system has none. After pulling, run
  `git submodule update --init third_party/Raven`, then rebuild.

## Next

- **Use what Raven 0.3.1 brings:** DiffView for Review, Worktrees and Compare; the find bar,
  folding and spell checking in Files and Notes; system notifications for finished runs and
  Endurance approvals; `Rpopup_open` for the Run setup popover and Recall.
