# Stellar enhancements plan, round 3

A third critique of the whole app on 2026-12-20, after round 2 (`ENHANCEMENTS-2.md`, Phases 6–10 built, up to
`6767eba`). It looked at 31 captures in the test container, in Earth Dark and Miller's Planet Light:
- the opening;
- Chat: empty, with a finished run, during a knowledge review, and with six chats in the list;
- the `/` menu, the Captain and the command palette;
- Settings, Files, Review, Knowledge, Agents, Worktrees, Remote, Compare runs, Design canvas and Missions;
- the game studio: Stage, Sprites, Music, and Chat in a game workspace.

Method: design review only. The web detector reads HTML, so it doesn't apply to a native Raven app.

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

## Phase 12: The last page headers

`PageHeader` is the rule, but four destinations still head their page their own way:

| Page | Today | Change |
| --- | --- | --- |
| Files | 18px title next to a fold button, no line | `PageHeader`: Files, a line ("The workspace's files; Ctrl+Shift+O finds one by name"), fold in the actions |
| Review | 28px title, no line | Add the line: "What runs changed, to keep or undo" |
| Settings | Its own narrow column, and Back marked with × | `PageHeader` with Back (arrow-left) on the right; keep the cards. Add a search field that filters rows by label and description |
| Agents | The file path, in teal mono, as the line; two unlabeled toggles | Line: the role ("Quality · read-only"); the path goes quiet under the title or into a tooltip; label the toggles "Form" and "Markdown" |

- **Composer width:** Chat's composer is capped at the reading width (about 990px) and centred. Worktrees,
  Compare runs, Sprites and Music stretch it to the full 1450px under a centred empty state. Rule: the composer
  matches the column above it. Centred content gets the capped composer; Compare runs keeps full width because its
  two sides span it.
- **Review's Knowledge tab** has the same name as the Knowledge destination. Call it **Proposals** ("what runs want
  to add to knowledge"), so that "Knowledge" always means the place.

## Phase 13: A header that holds still

- **The Captain's button** is the only icon without a word among Endurance, New chat and Activity. Give it the word
  ("Captain"), or move it into the same icon-only group as the theme toggle and Close. Mixing the two reads as a
  mistake.
- **The right side moves with the mode.** In a game workspace, Studio is inserted between New chat and Activity,
  and the Captain and Endurance slide left by 110px. Give Studio a fixed slot at the start of the group, or leave
  it out of the header (the sidebar's Game section already gets you there).
- **The comet next to the sidebar toggle** has no label and no obvious job. Either it's the workspace menu (then
  attach it to the tab) or it's the mark (then make it non-interactive and quieter).
- **The theme button in Settings** says "Switch to light" in dark and "Switch to glass" in light, while the header's
  sun/moon goes dark ↔ light. Make Settings' button the same toggle as the header (dark ↔ light), and leave glass to
  Browse themes.
- **Endurance** (open since round 2): rename the header button **Side by side**; the status bar already explains
  it in those words.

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

## Phase 15: The studio tells the truth, in both themes

- **Health before there's a game.** Stage says "No way to start the game yet", while Health beside it says
  "Content ✕ 2 problems" and "Playtest ⚠ 2 problems". Until the game has started once, Health rows say "Not
  checked yet" in the muted tone, and the counts appear after the first playtest.
- **The light Stage picture** is muddy: grey banding, a dark figure on grey, and orange that reads as brown. Draw
  the empty-state art in a light variant, as Review's clock and Knowledge's stars already are.
- **Agents at work** shows initials in circles ("O", "CR"); the sidebar and Agents page use each agent's icon. Use
  the icon everywhere.
- **Design canvas:** the empty state's big word is "Tesseract" under a page titled "Design canvas"
  (`tesseract.cpp:397`). Make it say the page's name, or nothing. Zoom, Fit and Export are enabled with no frames:
  disable them until there's a frame. The composer's extra chevron needs a word or a tooltip.
- **Compare runs:** two tall empty cards with one sentence each fill the page before a run. Show one empty state
  across both (A and B, what keeping a side does), and draw the cards only once a run starts.
- **Review:** "No Build results to review" and "New Build task": Build in capitals is the mode's internal name.
  Say "No changes to review yet" and "Start a task".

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
