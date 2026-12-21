# Stellar enhancements plan, round 5 (X)

A fifth critique of the whole app on 2026-12-21, after round 4 (Phases 16–20) and Nebula's plan (N1–N11).
Rounds 1 to 4 looked at the work side at rest and in motion, on a large window. This one puts the work side and
the game studio next to each other, and looks at both in the windows people have: 42 captures, every page at
1700×1000, a light theme, and the same pages at 1280×800 and 900×700.

Method: design review only. The web detector reads HTML and does not apply to a native Raven app.

Score: **28 / 40 (Good, at the bottom of the band)**.

| Heuristic | Score | Note |
| --- | --- | --- |
| Visibility of system status | 3 | Header status lines are cut in the middle of a word |
| Match with the real world | 3 | Sprite tools are letters; a chat is "landed" in the list and "Finished" in its own line |
| User control and freedom | 3 | Undo, Keep, Stop, steer |
| Consistency and standards | 2 | Two composers in the studio; three marks for a failing check; the Design canvas has a title face of its own |
| Error prevention | 3 | Good |
| Recognition over recall | 2 | Letter tools; four icons without words on Sound |
| Flexibility and efficiency | 3 | Keys everywhere, but the layout holds only on a large window |
| Aesthetic and minimalist design | 3 | Calm; "Ready to show" is said three times on one page |
| Error recovery | 3 | The failure card names the cause and what happened to the files |
| Help and documentation | 3 | Empty states teach |

**Strengths to keep:** the failure card; Review's Keep and Undo on each change with the keys named under it; the
Stage's right rail, which always says the next move; the drawings of the empty states, which belong to no other app.

The studio pages were each built on their own, and that is where most of this round's findings are: at the seams
between them, and at the window sizes none of them was drawn for.

---

## Phase X1: A studio that fits a laptop · done

**Found.** At 1280×800 the Stage's "The game is not running" is drawn over the builds and the how-to-play line,
and the Levels title is cut to "Fir". At 900×700 the Stage and Sprites draw their panels over each other. The
studio's three columns (a list, the work, a rail) keep their widths whatever the window is.

**Do.**
- Below a width the rail on the right folds away, and a button in the page's header brings it back over the work.
- The list on the left narrows before the work does.
- The Stage's centre scrolls when it is shorter than what it holds; nothing is drawn over anything else.
- A page's title is never cut before its actions lose their words: the actions become signs first.

## Phase X2: The work side at 900 pixels · done

**Found.** At 900×700 the Agents title wraps in the middle of a word over seven lines, the Missions tabs sit
under the count of steps, and Review's "Undo everything" covers "Nothing was built or tested".

**Do.**
- Agents: the description takes the width it needs and wraps on words; the tabs' row scrolls or drops words.
- Missions: the count of steps goes before Fit and Auto layout lose their words.
- Review: the run's line wraps under its title instead of going under the buttons.

## Phase X3: One composer in the studio · done

**Found.** Stage, Sprites and Sound have the composer of the chat: who answers, which harness, a round send.
Levels, Story and Ship have a plain field and a button that says Send, and no way to choose who answers.

**Do.** Levels, Story and Ship take the same composer as the other three.

## Phase X4: Tools that say what they are · done

**Found.** The sprite editor's tools are a pencil, an eraser, a dropper and then L, X, R, H, S, O, G, M and 2.
Sound's header has Play and then four signs without a word; Sprites and Levels write theirs.

**Do.**
- Each sprite tool is drawn (a line, a box, a filled box, a mirror, a move), with its letter small in the corner
  as the key it is.
- Sound's actions carry their words while there is room, as the other pages' do.

## Phase X5: A failing check has a shape · done

**Found.** On Sprites, Levels, Sound and Story a failing check is a yellow dot and a passing one a green dot.
On Ship a failing one is a filled dot and one not measured yet a hollow one. Someone who cannot tell yellow from
green reads every list as passing.

**Do.** One mark everywhere: a check for passing, a warning triangle for failing, a hollow ring for not measured
yet. Colour stays, as a second way to tell.

## Phase X6: The level fills its canvas · done

**Found.** A level of 40 by 12 cells is drawn 645 pixels wide in a canvas of 740 by 700, and the line "Press a
cell to point at it" is under the numbered marks of its failing checks.

**Do.** The level is drawn as large as the canvas allows, and the line sits under the canvas, not on it.

## Phase X7: Lines that can be read to the end · done

**Found.** "3 checks fail · Packed as moss.png and moss.js…" and "levels/first-lights.level · the game's data
i…": the line under a studio page's title is cut, and nothing shows the rest.

**Do.** The line wraps to a second line when it does not fit, and shows all of itself on hover.

## Phase X8: Say it once, with one word · done

**Found.** Ship says "Ready to show" in its list, its header and again as a heading. A finished chat is "landed"
in the list of chats and "Finished" in its own line.

**Do.**
- Ship's page drops the heading that repeats its header.
- The list of chats says "finished", the word the run itself uses.

## Phase X9: The Design canvas joins the system · done

**Found.** "Describe an interface" is set in the code editor's sans, heavier than any other empty state's title,
which are all in the display face.

**Do.** The same face and size as "No file open" and "No knowledge yet".

## Phase X10: A branch map whose words are not struck through · done

**Found.** On Story's map the words on a way ("Refuse", "Pay him") sit on the line they name, which runs through
them.

**Do.** Each word gets a small plate of the canvas's colour behind it, so the line stops at the word.

---

## Order and size

| Phase | Size | Why here |
| --- | --- | --- |
| X1 | large | The only finding that stops someone from using a page |
| X3 | small | Six pages, one composer |
| X4 | medium | The first thing a new person meets in Sprites |
| X5 | medium | Reaches five pages; an access matter |
| X2 | medium | Small windows on the work side |
| X6, X7 | small | Levels and the headers |
| X8, X9, X10 | small | Words, one face, one map |

## As built (2026-12-21)

- **X1:** under 1000 pixels of page the column beside the work folds away, and a button in the page's header
  (Studio on the Stage, Checks elsewhere) brings it back in the list's place. Under 700 the list keeps 184, the
  button keeps its sign, and the opened column stands in the work's place with "Back to the work" at its top. The
  Stage at rest drops its drawing when its frame is shorter than 430, and the frame clips (`App::fit_studio`,
  src/ui/app_fit.cpp). Under 700 the buttons Levels, Story and Ship make for themselves keep their signs and
  lose their words, Sprites drops As text and Skill, and the sprite editor's line of keys goes when the canvas
  is shorter than the tools.
- **X2:** a list column gives way down to 180 (it stopped at 250), so an agent's description wraps on words.
  Agents: the list's heading is cut with an ellipsis and no longer runs under New agent, the row over the
  definition drops the guide, then the line about skills, and Card and Markdown keep their signs under 390; the
  card's line about skills wraps. Missions drops the count of steps under 760 and Schedule's word under 700.
  Review's actions say "Undo all", "Build" and "Keep all" under 760, the run's line is clipped and the line of
  keys wraps.
- **X3:** Levels, Story and Ship have the composer's two chips and the round send, and send with Enter like the
  other three (Shift+Enter is a new line, Enter with nothing written does nothing). They have no Recall button.
- **X4:** nine tools drawn with painter calls in `App::setup_sprites`. Sound keeps the words of Play, Skill and
  Delete at 1700 and drops the other three first.
- **X5:** `App::check_mark` (src/ui/app_rooms.cpp), used by Sprites, Sound, Levels, Story and Ship.
- **X6:** the finding was half wrong. The level already takes the width it can (40 cells in 740 pixels is 17
  each), so there was no size to gain; the canvas is only taller than the level needs. The line now sits at the
  foot of the canvas, off the marks.
- **X7:** the line under a studio page's title wraps, and shows all of itself on hover.
- **X8:** Ship's heading is gone. A chat that just ended says "finished" in the list, the word of the run's own
  line. The state inside is still called landed, as it is in the Captain, Settings and Worktrees, where it means
  work that is in.
- **X9, X10:** as planned.

Seen in container captures at 1700×1000, 1280×800 and 900×700 in the dark theme, and Sprites and Sound (with
the column opened) in Earth Light. Not seen: Enter sending from Levels, Story or Ship, because the container
does not type into the app; the rule is the same code path the other composers use. A chat showing "finished"
was not captured either, since it shows for five seconds after a run.

## Phase X11: Work handed over says where it is · done

From use, after the round: on the Stage, "Fix this" gave no sign of having been taken, a second press with a
run at work was refused in the status bar, and builds with no photograph were two grey boxes saying "not seen
yet".

- A job handed over with a run at work waits in the studio's line and starts when the run lands. The button
  says Working on it, Queued (press to take it out) or Fix again; the strip over the composer says how many
  wait and what is next, with Cancel. A second follow-up typed in a game joins the same line. The pane's step
  (Playtest again, Balance, Lock) queues behind a run from Chat instead of being refused.
- In Chat the strip over the composer says the same line: "2 queued · Next: Fix problem 1 · and 1 more", every
  waiting job in order on hover, and Clear queue.
- Close the gate hands its move to the crew instead of writing it in the line: it starts, or queues behind the
  work in hand, and its button says Working on it or Queued (press to take it out).
- A command or skill named in the middle of a sentence ("…, then /playtest") is a chip, as one at the start is.
- One at a time, by decision: jobs in parallel would write the same files. Running them in separate worktrees
  is the way to do that, and it is not built.
- A build with no photograph is a plate with a crossed frame; opened, it says "No photograph of build N" and
  how to get one.
- Seen in the container with the fake agent: one job at work and one queued, the second starting by itself,
  both done. Not seen: a failed run holding the line, and the line across two workspaces.

## Questions this critique leaves open

- A game's sidebar has no Missions, Compare runs, Worktrees or Design canvas. Is that meant?
- Should the right rail be a drawer at every width, as Activity is?
