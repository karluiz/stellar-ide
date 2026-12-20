# Stellar enhancements plan, round 2

A second critique of the whole app on 2026-12-19, after round 1 (`ENHANCEMENTS.md`, all five phases built,
up to `8b5284e`). It looked at 25 surfaces in the test container, in Earth Dark and Miller's Planet Light: the
opening, empty Chat, a finished run, the `/` menu, the Captain, Activity, Endurance with two chats, Settings,
Review, Knowledge, Files, Agents, Missions, Worktrees, Compare, Remote, Design canvas, and the game studio
(Stage, Sprites with and without a sprite, Music).

Method: design review only. The web detector reads HTML, so it doesn't apply to a native Raven app.

Score: **28 / 40 (Good)**, up from 25. Round 1 fixed the drift *between* pages: one name per feature, one page
header, icons on every button, and status that doesn't rely on colour. What's left is drift *inside* the
patterns: the same composer sits in three places, the game studio's pages still have their own header and
empty-state rules, and the `/` menu still cuts its own explanations off.

| Heuristic | Score | Note |
| --- | --- | --- |
| Visibility of system status | 3 | Flight strips, health shapes, the warning chip. Endurance panes say Landed, but not what landed |
| Match with the real world | 2 | Space words do real work in narration, but some name features: Endurance, Flights, Quiet orbit, audio lock, stinger |
| User control and freedom | 3 | Undo everywhere, Back, Stop, Escape closes overlays |
| Consistency and standards | 3 | One page header, except Missions and the three studio pages; the composer has three homes |
| Error prevention | 3 | Confirmations on Commit and Undo everything; Build first before Build and test |
| Recognition over recall | 3 | Icons per command now, but the `/` menu hides half of each description; the palette has no visible way in |
| Flexibility and efficiency | 3 | J/K in Review, keys in Sprites, Ctrl+J Captain, Ctrl+Shift+P palette |
| Aesthetic and minimalist design | 3 | Calm, but Music says "no cues" three times and "no audio lock" twice |
| Error recovery | 3 | Fix it, Build and test it, plain failure words |
| Help and documentation | 2 | How knowledge works is the only "how does this work"; the studio has none for a first-time game maker |

**Status:** all five phases are built: Phase 6 `34de685`, Phase 7 `17646ca`, Phase 8 `ba9c3f8` (with Raven
`fe105f5e`), Phase 9 `42fe625`, and Phase 10 in the commit that marks it done. The two questions at the end stay open.

**Strengths to keep:** the Captain palette ("All quiet. Nothing needs you." with keys and "Changes nothing
until you approve") is the best-written surface in the app; the run debrief now reads in one pass; empty states
have art that belongs to the product and one clear action.

---

## Phase 6: One place for the composer · done

The composer is one component (`SendButton`, the agent and harness pickers, the run controls), but it lives in
three places:

| Where | Pages |
| --- | --- |
| At the foot, under the work | Chat, Endurance panes, Stage, Sprites, Music |
| At the top, under the page header | Worktrees, Missions |
| Floating in a corner | Design canvas |

People learn "the composer is at the bottom" in Chat and then hunt for it elsewhere. The top placements make sense
for what they do (Worktrees: the task that starts a worktree; Missions: the mission's brief), but they look exactly
like the chat composer, so they read as "the chat moved".

- **Worktrees:** move the task composer to the foot of the page, as in Chat. The worktree list fills the space above
  it, and the empty state sits where the list will be.
- **Missions:** the top box is the mission's brief, not a message. Show it as the mission's **Brief** field (a
  label, the text, an Edit pencil), and move **Run** into the page header next to Schedule. The step editor below
  is unchanged.
- **Design canvas:** keeps its floating composer, since the canvas needs the whole page. Give it the same 120px
  shell and the same flight strip as the others (it already has the strip).
- **Compare runs** (found while building): its brief card also sat under the header; it now sits at the foot, under
  the two sides it will fill.
- DESIGN.md, Composer: write the rule down. The composer sits at the foot of any page whose job is a run; a field
  that edits something saved is a field, not a composer.

**Done when:** every composer with a Send button sits at the foot of its page or floats over a canvas; nothing at
the top of a page looks like one.

---

## Phase 7: The game studio joins the page system · done

Stage, Sprites and Music each have a 56px bar with a 15px title, while every other page opens with `PageHeader`
(a 26px title). Their empty states also break round 1's rule of one statement and one action:

| Surface | Today | Change |
| --- | --- | --- |
| **Header** (all three) | A 56px build or asset bar with a 15px title and its own buttons | `PageHeader Size="18"`, like Files: these are editors of a thing (the build, the sprite, the cue). Title = the thing's name ("Build 14", "slime", "theme-loop"); line = its file in mono; actions on the right |
| **Music, empty** | "No cues yet" in the bar, "No cues yet" in the middle, an empty **Cues** rail with only its heading; "No audio lock yet" in the bar and "None yet" in the Audio lock panel | Hide the rail and the Audio lock panel until there is a cue, as Sprites now does. One statement in the middle, with Add files and a secondary **Set the audio lock** |
| **Stage, no build** | **What changed** shows, disabled, in the bar | Hide it until build 1 (DESIGN.md: an action that can't act isn't shown) |
| **Health words** | "4-colour lock", "2 stretches to look at", "audio lock" | Keep the words, but give each health row and studio tab a one-line tooltip in plain words ("The colours every sprite must use: 4 so far") |
| **First time in the studio** | Nothing says what Stage, Sprites and Music are for | A one-line description under each page title ("Where the game runs and what is wrong with it", "The game's pictures, drawn as text", "The game's sounds and the rules they follow") |

**Done when:** the studio pages use `PageHeader`; no studio page shows a heading with nothing under it or says
the same empty fact twice.

---

## Phase 8: The `/` menu reads in full · done

Round 1 gave each command its own icon (2.5), but the menu still cuts long descriptions with "…", which is the
part a new user needs. Two rows also look the same:

- `task` ("Do it in a worktree of its own…") and `worktree` ("Open one for a task, list them, land one…") share
  the worktree icon and almost the same job. Make `task` an alias of `worktree <task>`, show one row
  (**worktree**), and keep `/task` working.
- The highlighted row wraps its description to two lines; the other rows keep one line. Moving with ↑ ↓ reads
  each one in full.
- The run kind ("Instant", "Runs an agent") becomes a small right-aligned tag, so it isn't the part that gets cut.
- The skills section (impeccable, taste…) shows its argument hint on the highlighted row ("critique · polish ·
  audit…"), as the commands do.

**Done when:** no description in the `/` menu ends in "…" on its highlighted row, and no two rows share an icon
and a job.

---

## Phase 9: The first minute · done

- **Opening:** the poem and the black hole are the brand's best moment, but **Skip** is 12px muted text in the
  bottom-right corner, and nothing says how long it lasts. Make Skip a flat button with its key ("Skip · Esc"),
  and show a thin progress line along the bottom, so waiting is a choice.
- **First run with no workspace:** the opening ends on the empty Chat. Add one line under "What should change in
  alpha?" on the very first run only: "Stellar sends your words to a coding agent on this computer. Nothing leaves
  it unless that agent does." It answers the first question a careful developer asks.
- **The palette has no visible way in:** Ctrl+Shift+P works, but no button opens it. Add **Commands** to the
  Captain's footer keys ("Ctrl+Shift+P commands"), and a search icon in the sidebar's foot next to Settings.
- **Keyboard hints in tooltips:** most header buttons show their key (New chat Ctrl+N, Endurance Ctrl+Alt+E), but
  sidebar destinations don't. Where a destination already has a key (Review Ctrl+Shift+R, Knowledge Ctrl+K,
  Settings Ctrl+,), its sidebar tooltip shows it. (Ctrl+1…9 switch workspace tabs, so they stay out of this.)

---

## Phase 10: Dense views · done

- **Endurance panes:** each pane repeats the full answer footer (figures, Copy, Fork, Quote, Save note, thumbs)
  at a third of the width, so the footers wrap and crowd the panes. Below 520px a pane shows the figures and the
  thumbs only; the rest goes into one **More** button.
- **Endurance pane titles:** "Landed" says the run finished, not what came of it. Show the landed run's verdict
  sign (✓ checks passed, ! not built, ✕ failed) before the word, as the Stage health rows now do.
- **Sidebar:** ten destinations in two groups (Work: 4, Workspace: 6) plus Settings. Six is past what people scan
  at a glance. Order each group by use: Chat, Missions, Compare runs, Design canvas; then Files, Review, Knowledge,
  Agents, Worktrees, Remote. Remote and Worktrees could fold under the Workspace heading when unused (the
  disclosure remembers).
  *Built:* the order. The fold was left out: a space without code already folds Design canvas, Compare runs,
  Review and Worktrees behind "4 more, for code", and a second fold for code workspaces would hide places
  people use there.

---

## Questions this critique leaves open

- **Endurance** names a feature by a ship. The tooltip explains it, but the header word doesn't. Round 1 kept it
  on purpose; is the brand worth the extra second for a new user, or should the header say **Side by side** and
  keep Endurance as the feature's name in Settings and the docs?
- **Missions vs Worktrees vs Compare runs** all start agent work in isolation. Are they three places, or one place
  ("Runs") with three ways to start?

**Both settled (2026-12-20).** The header says **Side by side** (round 3, Phase 13), and Endurance stays the feature's
name in the docs. The three places stay three and sit together in the sidebar: see the end of ENHANCEMENTS-3.md.

## Order and size

| Phase | Effort | Why this order |
| --- | --- | --- |
| 6 Composer | Medium: moves in `ui/main.xml`, Missions brief field | The most visible inconsistency left |
| 7 Studio pages | Medium: `PageHeader` on three pages, Music empty state | Finishes what round 1 started; the user's own studio feedback points here |
| 8 `/` menu | Small to medium: completion row layout | Fixes a round-1 item that shipped half done (2.5) |
| 9 First minute | Small items | Cheap, and every new user meets them |
| 10 Dense views | Medium | Endurance users only; after the rest |

Each item ships the usual way: build, container screenshots in Earth Dark and a Light theme, commit on main.
