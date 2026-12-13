# Roadmap

What is done, what is next. Newest first in each section.

## Done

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
