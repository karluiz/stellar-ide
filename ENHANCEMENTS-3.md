# Stellar enhancements plan, round 3

A third critique of the whole app on 2026-12-20, after round 2 (`ENHANCEMENTS-2.md`, Phases 6–10 built, up to
`6767eba`). It looked at 31 captures in the test container, in Earth Dark and Miller's Planet Light:
- the opening;
- Chat: empty, with a finished run, during a knowledge review, and with six chats in the list;
- the `/` menu, the Captain and the command palette;
- Settings, Files, Review, Knowledge, Agents, Worktrees, Remote, Compare runs, Design canvas and Missions;
- the game studio: Stage, Sprites, Music, and Chat in a game workspace.

Method: design review only. The web detector reads HTML, so it doesn't apply to a native Raven app.

**Status:** all five phases are built: Phase 11 `4bf0b9e`, Phase 14 `a124970` (with Raven `6f19f3ca`), Phase 12
`d749346`, Phase 13 `0d09e4a`, and Phase 15 in the commit that marks it done.

Score: **29 / 40 (Good)**, up from 28. Round 2 settled where things sit: one composer place, the studio on the page
system, a `/` menu that reads in full, and a first minute that explains itself. What's left is smaller and
spread out:
- the same news is said in up to three places at once;
- four destinations still have their own page header;
- the header's right side moves when the mode changes;
- older answers carry every button the newest one does.

| Heuristic | Score | Note |
| --- | --- | --- |
| Visibility of system status | 3 | Good strips and verdicts, but the knowledge review is announced three times, once with its name doubled |
| Match with the real world | 2 | "Tesseract" is back under "Design canvas"; Build in capitals is jargon; Endurance, Flights and audio lock remain |
| User control and freedom | 3 | Undo, Back, Stop and Esc everywhere |
| Consistency and standards | 3 | Files, Review, Settings and Agents each head their page differently; the composer is 990px wide in Chat and 1450px elsewhere |
| Error prevention | 3 | Confirmations where they matter |
| Recognition over recall | 3 | The Captain's header button, the Agents view toggles and the canvas composer's chevron are icons without words |
| Flexibility and efficiency | 3 | Keys everywhere, a palette with a way in |
| Aesthetic and minimalist design | 3 | Six buttons under every old answer; the studio's Health lists problems for a game that can't start yet |
| Error recovery | 3 | Retry, Fix it, plain failure words |
| Help and documentation | 3 | Page lines and empty states now explain each place; Settings is one long scroll with no way to find a setting |

**Strengths to keep:**
- The Captain ("All quiet. Nothing needs you.", its keys, and "Changes nothing until you approve") is still the
  best-written surface.
- Empty states share one family of line art that belongs to the product: the comet on Worktrees, the dish on
  Remote, the clock on Review.
- Missions now reads as a document with a Brief and a header action. Launch next to Schedule is right.

---

## Phase 11: Say it once · done

During a knowledge review, Chat says the same thing in three places:

| Where | What it says |
| --- | --- |
| Header pill | Refactor the parser · Reviewing knowledge · 00:09 |
| Composer strip | Reviewing knowledge · Reviewing knowledge · 00:09 |
| Status bar | Run complete · preparing a knowledge review |

(The check mark the capture caught on Send is the landing moment, a check that draws itself for 1.7 s where Stop
was; the container's slow renderer held it on screen. It isn't a control, and it stays.)

- **Bug:** the strip prints "Reviewing knowledge" twice. `app_composer.cpp:617` uses it as the state, and the current
  action is the same string. Drop the action when it repeats the state, everywhere `set_composer_strip` is called
  (the Tesseract and Endurance strips have the same risk).
- **One owner per piece of news:**
  - The strip owns a live run on the page you're on.
  - The header pill appears only when the run is somewhere you aren't (another place, another chat).
  - The status bar speaks only when it has an action to offer, such as "Knowledge review ready › Open it".
- **Run line:** "1 error on the way" is set a size smaller than the rest of the line. "Activity 5 · 1 !" should read
  "Activity · 5 steps · 1 failed". Use one separator style; the mono figures stay mono.

## Phase 12: The last page headers · done

| Page | Before | Now |
| --- | --- | --- |
| Files | 18px title next to a fold button, no line | With no file open: Files at 26 in the display face and "The workspace's files, to read and edit beside the chat". An open file takes the header over (its name at 18, its path in mono), as before |
| Review | 28px title, no line | The line: "What runs changed, to keep or undo, and what they want to add to knowledge." |
| Settings | Back marked with ×; one long scroll | Back with an arrow. **Find a setting** under the header keeps the rows whose label, line or control holds every word typed, the cards that keep one, and Keyboard & shortcuts if it matches; "No setting matches those words." otherwise |
| Agents | The file path in the figures' colour; two unlabeled toggles | The path stays mono but muted; the toggles say **Card** and **Markdown** |

- **Composer width:** Worktrees, Stage (with its command chips), Sprites and Music now keep the composer in Chat's
  860 column, centred, the margins growing with the room. Compare runs keeps full width.
- **Review's Knowledge tab** is now **Proposals**, and the Knowledge page's own empty state says so.

## Phase 13: A header that holds still · done

- **Captain** now carries its word, like Side by side, New chat and Activity; the four words fold together when the
  window is narrow.
- **Studio** (game workspaces) opens the right group, so showing it moves nothing else.
- **The comet** next to the sidebar toggle is the brand mark: not interactive, tooltip "Stellar". It stays as it is.
- **The theme button in Settings** is now the same dark ↔ light switch as the header's sun/moon. Glass is chosen
  under Browse themes, and both tooltips say so.
- **Endurance → Side by side** wherever a person reads it: the header button, the sidebar section, New chat outside
  the side-by-side view, Open side by side, the take-out menu, the status bar, the `/beside` command and the
  default name of a new group. Saved group names are left as their owners named them; the code keeps "encore"
  and the Missions engine keeps "endurance".

## Phase 14: Quieter transcripts · done

The critique's first two items here were wrong, and stay out. Older answers already keep Copy, Fork, Quote and Save
note hidden until the pointer or keyboard focus is on them (`App::refresh_hover_actions`); the captures showed
them because the container's pointer rested on an older answer. The ruler at the left edge is the message rail:
it has an accessible name and a preview on hover.

- **The `/` menu over the empty state:** the menu started at the caret and was narrower than the composer, so
  pieces of the empty-state heading showed at its left edge. With a widget to keep clear of (every composer
  sets its shell), Raven's completion list now opens from that widget's left edge and takes its width, and the
  rows' explanations have the room.
- **Faint icons in light themes** (found while building): the completion list painted one-colour PNG glyphs
  white, so on Miller's Planet Light they nearly vanished. Raven's `Rtext_editor_set_completion_icon_tint` paints
  them in the list's text colour, and every composer turns it on.
- **Palette:** every group heading but the first gets 8px above it, so "Run" belongs to the rows under it. The
  tooltip that repeated the row word for word ("Ask mode · Read-only answers…") is set only when the row cuts
  its line short.

## Phase 15: The studio tells the truth, in both themes · done

- **Health before there's a game:** its verdicts are real (content is read from the game's files, and playtests
  may come from before this setup), so they stay. While the game has no way to start here, a muted line under
  Health says where they come from: "From the game's files and earlier playtests: it has not run here yet."
- **The light Stage picture:** on a light theme the scene is drawn in its own colours: a pale sky in the accent
  that deepens instead of going grey, a hero in a deep tint of the accent with a pale visor, and a sun that stays
  warm.
- **Agents at work** shows each agent's own sign in its ring, as the Agents page does, instead of initials.
- **Design canvas:** its empty state says "Describe an interface · It takes shape here, frame by frame." instead of
  the engine's name; Zoom, Fit and Export are disabled until there's a frame. The composer's chevron already had
  its tooltip ("Hide the prompt panel"), so it stays.
- **Compare runs:** before a run, one empty state across the page ("No comparison yet", what A and B will hold,
  "Keep the better side.") instead of two tall cards with a sentence each.
- **Review:** "No changes to review yet", "When a task changes files…", and **Start a task**; the Proposals tab
  and Memory Universe say it the same way.

---

## Order and size

| Phase | Size | Why this order |
| --- | --- | --- |
| 11 Say it once | Small | Fixes a visible bug and the noisiest moment of every run |
| 14 Quieter transcripts | Small | Chat is where people spend their time |
| 12 Last page headers | Medium | Finishes the page system; Settings search is the largest part |
| 13 Header that holds still | Small | Needs the Endurance name decided |
| 15 Studio truth | Medium | Needs one new light illustration |

## Decisions (2026-12-20)

- Build all five phases, Phase 11 first.
- The Captain's header button carries its word: **Captain**.
- In game workspaces **Studio** takes a fixed first slot in the header's right group, so nothing else moves.

## Questions this critique leaves open

- Is a runs-in-one-place page (Missions, Worktrees and Compare runs together) still wanted? It's been open since
  round 2, and Phase 12's composer rule works either way.

  **Settled by default (2026-12-20), not by the owner:** the three stay three pages, since each has its own list, its
  own composer and its own review, and one page would need a second level of tabs. What the question was really about
  is built instead: the three ways to start work apart from the workspace now sit together in the sidebar's Work
  section, in the order Missions, Compare runs, Worktrees (Worktrees was in Workspace, four rows away). Say so and
  the one page gets built; this is one commit to undo.
