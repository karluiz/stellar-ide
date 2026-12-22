# Stellar enhancements plan

From a critique of the whole app on 2026-12-19 (build `3bd4242`). The critique looked at 20 surfaces in the
test container, in Earth Dark and Miller's Planet Light: the opening, Chat (empty, finished run, `/` menu),
Settings, Review, Knowledge, Files, Agents, Missions, Compare, Worktrees, Remote, Tesseract UI, and the game
studio (Stage, Sprites, Music).

Score: **25 / 40 (Acceptable)**. The base is strong: one calm working screen, honest run receipts, good
empty-state art, and real keyboard paths in Review. What holds it back isn't any one screen. It's **drift
between screens**: the same thing has two names, the same control has three shapes, and buttons follow
different rules on each page.

The plan runs in five phases. Each phase can ship by itself, and the earlier ones make the later ones cheaper.

---

## Phase 1: One name for each thing (copy and navigation) · done

Users meet the same feature under different names, so they can't build a map of the app.

| Today | Problem | Change |
| --- | --- | --- |
| The Missions page called itself **Endurance** in screen-reader names and its step hint, while the header's **Endurance** is a different feature (up to four chats side by side) | One word, two features | Missions says Missions everywhere; Endurance keeps its own meaning. *(The first draft of this plan wrongly said the header button opened Missions.)* |
| Sidebar **Agents** (code) vs **Crew** (studio) | The same list, renamed when you switch modes | Use **Agents** everywhere. "Crew" can stay as the voice inside run narration |
| Sidebar **Compare** vs page title **Compare runs** | Small mismatch | Rename the sidebar item to **Compare runs**, or the page to **Compare** |
| **Tesseract UI** | A brand word that says nothing about the job | **Design canvas** (keep "Tesseract" as the empty-state title) |
| Settings **Local vector recall**, **Mission chatter**, **Insignia** | Internal words | **Offline memory search**, **Narrate runs**, **Built-in skills** (each keeps its description line) |
| `/wt` in the `/` menu | An abbreviation in a list meant to be read | Show **worktree**, and keep `wt` working as an alias |
| Knowledge empty state: "After a **Build run**…" | "Build run" isn't explained anywhere on screen | "After a run that changes code, review what it learned; what you accept appears here." |
| Header **Studio** button (Playtest, Look, Balance, Content) and the sidebar **Studio** section (Stage, Sprites, Music) | One word for two different places | The sidebar section is now **Game**; **Studio** means only the pane |

**Where:** `ui/main.xml` (nav labels ~153–200, settings ~1184–1202, header 71–103), `src/ui/app.cpp:421–427`
(palette entries), the slash list source, `src/ui/app_knowledge*.cpp` (empty copy).

**Done when:** every feature has exactly one name in the sidebar, the header, the palette, the page title and
the tooltips.

---

## Phase 2: One shape for each control (components) · done

Built: Raven's Button takes `Icon` (and `Rbutton_set_icon`), and about 140 content buttons now carry one; off
switches have an edge and a text-coloured knob; Review has one underline tab row with an icon-only Split /
Unified; the `/` menu, its chips and the Stage's quick chips show one icon per command. Every page opens with
`PageHeader` / `PageTitle` (`ui/widgets.xml`): Settings, Agents, Files, Review, Knowledge, Worktrees, Crew map,
Remote, Design canvas and Compare runs; Settings ends with a flat **Back** instead of the corner ×. Agents' Card /
Source is an icon toggle at the right end of its row. **Kept:** buttons take `Icon` on Raven's own Button rather
than a Stellar `ActionButton` tag, since every button already has it; Files names its open file at 18px.

The same job uses a different control on each page. Phase 2 turns the patterns into reusable `widgets.xml`
tags, the way `SendButton` and `FlightStrip` already are.

### 2.1 Page header (`PageHeader Title Subtitle`)
Today there are three styles: a 32px light title with subtitle (Settings, Knowledge, Review, Worktrees), a 20px
bold title with a sidebar icon (Files), and a 32px title with a mono path (Agents). The Studio pages have none.
- One tag: title, optional subtitle, actions slot on the right, optional "Saved" state.
- The Settings close button (a tiny `×` at the far right) becomes a normal icon button with a tooltip, or goes
  away, since Settings is a sidebar place like the others.

### 2.2 Tabs (`Tabs` = underline, `Segmented` = filled)
Today Review stacks **three** tab rows in three styles (Code changes/Knowledge, then Changes/Checks, then
Split/Unified). Agents stacks underline tabs on top of a segmented control.
- Rule: **underline tabs switch what a page shows; segmented controls switch how one thing is shown.**
- Review: "Code changes · 2 / Knowledge · 1" becomes underline tabs; "Changes / Checks" stays segmented;
  "Split / Unified" moves into the diff's own toolbar as an icon toggle.
- Agents: Definition / Marketplace / Skills stay underline; Card / Source becomes an icon toggle in the
  card's corner.

### 2.3 Buttons always carry an icon (`ActionButton Icon Label Variant`)
This is the user's standing rule, and DESIGN.md says "a button that reads as text only is never a content action."
Text-only buttons are still found in:
- Agents: **New agent**, **Format guide**, **Attach skills**, **Click to edit in Source**
- Missions: **Schedule**, **Fit**, **Auto layout**, **Add step**
- Tesseract UI: **Fit**, **Export**
- Review: **Undo everything**, **Keep everything**, **Open file**, the inline **Comment / Undo / Keep**
- Empty states: **Initialize Git here** (Compare, Worktrees), **New sprite**, **Add files**, **Pair**
- Stage: **What changed**
- Slash suggestion chips on the Stage (`/playtest`, `/lock`, …)

One tag with `Icon`, `Label` and `Variant` (primary / secondary / flat / danger) replaces each of these. The tag
leaves no room for a text-only content button.

### 2.4 Toggles that read when off
The off switch is a dark pill on a dark card (Earth Dark) and grey on grey (Light). It's hard to see that it's a
control at all. Give the off track a visible 1px `CONTROL_BORDER` edge and a lighter thumb in every theme. Check
it against the 3:1 non-text contrast rule.

### 2.5 The `/` menu
Every row uses the same blue icon, so the icon carries no meaning. Give each command family its own icon: memory
(remember/forget/know), note, mission, worktree/task, compare, and skills with their insignia. Show the
description in full on the highlighted row instead of cutting it off.

**Done when:** `grep 'Button.*Text=' ui/main.xml` finds no content button without an icon child, and every page
uses `PageHeader` and the two tab tags.

---

## Phase 3: Empty states that act (onboarding) · done

Built: the Stage offers **Set up how the game starts** (it sends the setup to the studio) and hides Next when there
is no plan; Sprites shows New sprite and Import a PNG once, in the middle, with Play / As text / Delete and the
side column only once a sprite is open (or the asset smith is at work); Music shows Add files once, a two-line
body, a short "No audio lock yet", and no Open / Delete / Checks without a cue; Worktrees and Compare say why
Git in one sentence. **Kept as is:** the empty Chat's planet sits flush with the heading on purpose (DESIGN.md,
Composer). Knowledge's empty page already offered Review proposal when one waits; it now also has a flat **How
knowledge works** that opens three short lines on how a record gets there.

The art is good. But several empty states explain a lot and then offer no next step, or offer the same step
twice.

| Surface | Today | Change |
| --- | --- | --- |
| **Stage** | "No way to start the game yet. The engine engineer gives it one command…", with no button. The Next panel says "Every task of the plan is done", which contradicts "No build yet" | Add a primary **Set up how the game starts** button that sends the setup prompt. Hide **Next** until there is a plan. Show the progress view from the earlier proposal (verdict, sprites, last build) when the game can't run |
| **Sprites** | "New sprite" in the centre **and** "New" + "Import" under an empty list; the right column shows the headings States / Colours / Checks with nothing under them; the top bar shows four buttons, three disabled | One centred primary (New sprite) and a secondary (Import). Collapse the right column until a sprite is open. Hide Play / As text / Delete until there is a sprite, as DESIGN.md asks for primaries |
| **Music** | The same duplicate (Add files twice); the subtitle is cut off ("/score writes one from…"); a five-line paragraph | Two-line body; the subtitle wraps or moves to the Audio lock panel; one Add files |
| **Knowledge** | No action | A secondary **How knowledge works** link, plus **Review knowledge** whenever a review is waiting (the status bar already knows) |
| **Worktrees / Compare** | The page subtitle and the empty-state body say the same thing twice | Keep the subtitle one line; the body explains only "why Git" and the button |
| **Chat (empty)** | The planet floats on the left above the heading, with a large empty band above it | Centre the planet over the heading, or drop it to the heading's left as a 32px mark; pull the block up so it sits in the optical centre |

**Done when:** every empty state has exactly one primary action, shown once, and no panel shows headings with no
content.

---

## Phase 4: Status you can trust (feedback and colour) · done

Built: the Stage's health rows show the verdict as a shape (✓ / ! / ✕, a new `alert` icon) before its words and end
in a chevron; the thumbs close the action row on every answer; "Nothing was built or tested" is a warning (sign and
colour) on the run's line and a warning chip in Review's header with **Build and test it** beside it; the hovered
rail tick lights up and says it scrolls; a status note that leads somewhere ends in a small **Open it** button; the
header's theme button switches Dark ↔ Light only (Glass stays in Settings). **Found already in place:** the rail's
preview card (who, "n of N", first lines), and the Captain compass's tooltip and accessible name; the brand mark is
decoration with its tooltip, not a control.

1. **Health rows (Stage)** say "2 problems" in red, "2 stretches to look at" in amber and "4-colour lock" in green
   using colour alone. Add a status icon (✕ / ! / ✓ shape) before each value and make the whole row a button
   with a chevron, since each one opens a Studio tab.
2. **Message receipts (Chat)**: the thumbs sit on the "Finished in…" line for older answers but on the action
   row for the latest one, so a run shows thumbs twice. Put them in one place, at the right end of the action row,
   on every answer.
3. **"Nothing was built or tested" (Review)** is muted grey, but it's the most important fact on the page. Make it
   a warning chip (amber icon + words) with **Run checks** beside it.
4. **Message rail**: the dashes on the left of the transcript (one per turn) have no label or tooltip. Give each
   a tooltip with the turn's first words, and a hover state, so it reads as navigation.
5. **Status bar link** "Knowledge review ready · open it" is the same weight as plain status. Make "open it" a
   real link style (underline on hover, accent colour) or a small button.
6. **Header theme toggle** shows a sun in dark mode and a glass mark in light mode; it cycles three looks with
   one icon whose meaning changes. Make it a small menu (Dark / Light / Glass) with the current one checked, or
   keep it as a two-way toggle and leave Glass in Settings.
7. **Unlabelled header icons**: the compass mark (left of Endurance) and the ship mark (left of the tabs) have no
   visible label. Give both a tooltip that names what they do and an accessible name.

---

## Phase 5: Polish and power-user paths · done

Built: the Agents card's Instructions block is the control itself (a faint ground and a pencil on hover, no tooltip
under it); Sprites shows its keys in one line under the canvas while a sprite is open; Remote's `stellar-ide serve
--tailscale` and Sprites' `assets/sprites/` take the code face on a line of their own (centred, copy on click).
**Checked, already right:** the palette opens from the `palette.commands` action (Ctrl+Shift+P; `command.palette`
is the overlay's name, which is why the scripted run did nothing); Review's inline bar already picks a place with no
code under it (beside, above or below the change); Missions and the diff already carry their key lines. **Light
theme measured** (Miller's Planet Light): your bubble's text 11.3:1 on its ground, the off switch's knob 6.6:1 on
its card, both above 4.5:1 and 3:1.

- **Command palette**: the `command.palette` action didn't open in the scripted run. Check that the palette is
  reachable from an action as well as Ctrl+K, so menus and tests can open it.
- **Review inline toolbar** (Comment / Undo / Keep) floats over the end of the code line. Anchor it to the
  gutter or above the hunk so it never covers code.
- **Agents**: "Click to edit in Source" sits centred under left-aligned text. Remove it and make the
  Instructions block itself clickable, with a pencil icon on hover.
- **Keyboard hints**: Review's "J K move · Y keep…" line is excellent. Add the same one-line hint to Sprites
  (draw/erase/pick/undo), Missions (Page Up/Down already in its footer) and the diff.
- **Light theme pass**: the user bubble's blue-grey on near-white and the off toggles need a contrast check at
  4.5:1 for text and 3:1 for controls.
- **Inline code in copy**: `stellar-ide serve --tailscale` (Remote) and `assets/sprites/` (Sprites) are set in
  body type. Use the code font with a subtle chip so commands stand out from prose.

---

## Order and size

| Phase | Effort | Why this order |
| --- | --- | --- |
| 1 Names | Small: copy and labels only | Cheapest, and every later screenshot and test reads the new names |
| 2 Components | Medium: new `widgets.xml` tags, then swap callers | Phase 3 and 4 build on `ActionButton`, `PageHeader`, `Tabs` |
| 3 Empty states | Medium | Uses the new buttons; fixes the first impression of every page |
| 4 Status | Medium | Touches run/receipt code; needs container runs with fake agents |
| 5 Polish | Small items, any order | Picked off between larger work |

Each item ships the usual way: build, container screenshots in both Earth Dark and a Light theme, commit on main.
The progress board on the canvas gets one card per phase.

**Status (2026-12-19):** all five phases are built: `9b72b77` (names), `a9f2159` + `40b959f` (components), `5178646`
(empty states), `9e5ce33` (status), and the Phase 5 commit after it.
