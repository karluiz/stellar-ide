# Nebula enhancements plan

A critique of Nebula on 2026-12-20, after the co-director (`ce09183`) and round 4 of the app's plan. Twenty captures of
the built app in the test container: the game's door with What I understand, the steps (Scope, Genre, Core verb, Crew,
Feel), the Stage (with no way to start, and with three looks and two questions waiting), Sprites (empty, and while the
asset smith draws), Music, and the studio pane's four tabs (Playtest, Look, Balance, Content). The fixture's game has no
start command, so the Stage with the game running was read from the code, not seen.

Method: design review only. The web detector reads HTML and does not apply to a native Raven app.

Score: **28 / 40 (Good, at the bottom of its band)**. The score measures what is there. The larger finding is what is
not: Nebula checks a game well and gives few places to make one.

| Heuristic | Score | Note |
| --- | --- | --- |
| Visibility of system status | 3 | The flight strip, "drawing" on the sprite, verdicts in Health. The game's own name appears nowhere |
| Match with the real world | 3 | Plain words in Playtest. "Agents at work", "Orchestrator", "Code reviewer" and `day_length_s 630` are not a studio's |
| User control and freedom | 3 | Back in the steps, Not now, undo, the Trash. No way to play an earlier build |
| Consistency and standards | 2 | The studio lives in three kinds of place that behave three ways |
| Error prevention | 3 | The locks and their checks stop most drift before it ships |
| Recognition over recall | 3 | The five moves over the composer; the guides. The game's verb and feeling are out of sight while working |
| Flexibility and efficiency | 2 | Three drawing tools; a sound cannot be heard; nothing in the Stage has a key |
| Aesthetic and minimalist design | 3 | Calm and consistent. The Stage's centre is empty until the game starts |
| Error recovery | 3 | A failing check writes its fix into the prompt; "No way to start the game yet" offers the one action |
| Help and documentation | 3 | "What this is, How to read it, What you can do" on each tab |

**Strengths to keep:** the door that reads the sentence ("From your words, 'cozy, farm, farming': Indie fits it best");
the genre scenes and verb diagrams, which teach by moving; Playtest's verdict in plain words with Fix this on each
problem; sprites as text with checks the game will meet; choosing a look by eye from three pictures; a run that shows in
the place it was asked from.

---

## Status: built (2026-12-20)

All eleven phases are built on the branch `worktree-nebula-enhancements`, each with an "As built" line under it below.

How it was checked:

- The build, and 22 test programs (levels, story, ship and milestones, builds and the sound map, and the sprite tools
  have their own).
- Captures of each place in the test container.
- The Stage with a real game in it, in a container that has Chromium: the game's page drawn, its frame rate, weight
  and errors read; build 1 played beside the game as it is, each with its own page; a game whose server takes one
  address only, where the earlier build plays alone and Back to the latest brings the game back; a play made with keys
  and kept as yours though the game reported nothing.
- Sound by measure, since the container has no speakers: the app's output written to a file and read. A WAV loop
  sounded 8.00 s at 220 Hz (twice through its 4 s), an OGG loop 4.00 s at 440 Hz at its own level, and the mix played
  three cues together (220, 660 and 990 Hz).
- Select and move in Sprites done with the pointer; the HUD check seen flagging a real game's score line.

What stays as it is, and why:

- An earlier build plays beside the game when its server can take another address (a port the command names is
  replaced, and PORT is set). When it cannot, it plays alone and the game as it is waits.
- The HUD check reads places said in numbers and places worked out from the code's own numbers (`MARGIN`,
  `width - 8`). A place that follows something moving (`hero.x`) is not a HUD's and is left.
- How one of your own plays ended (won, fell) is known when the game says it (`stellar:run {json}`, asked of the crew
  together with `controls.json`); otherwise the play is kept as left.
- A cue that is not a WAV plays through this computer's ffmpeg; without one it opens in the person's own player.
- Playtest, Look, Balance and Content are tabs docked on the Stage, as this plan assumed; Levels, Story and Ship are
  places in the sidebar.

---

## Part 1: what is there

### Phase N1: One studio, one way to move

**As built:** One shape for every studio place (the list, the thing, its checks, the composer); the studio tabs dock on the Stage; the sidebar names the places and the one on screen.

The studio is in three kinds of place. Stage, Sprites and Music are places in the sidebar. Playtest, Look, Balance and
Content are tabs of a pane that opens beside Chat. The feel dial is a panel of the browser pane. Pressing Playtest in
the Stage's Health leaves the Stage and lands on an empty Chat that asks "What should change in alpha?".

- Playtest, Look, Balance and Content open **in the Stage**, beside or over the game, and the Stage stays. The pane
  beside Chat remains for someone working from Chat.
- The feel dial belongs on the Stage, beside the running game. It is the studio's best idea and it is two presses away
  from the place the game plays.
- The sidebar's Game section lists every place the studio has, in the order work goes: Stage, Levels, Sprites, Sound,
  Story (when the game has words), Ship. See Part 2.
- A studio place has one shape: the thing in the centre, its list on the left, its checks on the right, the composer
  at the foot. Sprites already has it. Music and the tabs take it.

### Phase N2: The Stage says where the game is, not only what is wrong

**As built:** The Stage opens on the game's name, its verb and feeling, the milestone it is at and the one move that comes next; Play and Feel sit beside the build.

The Stage's line is "Where the game runs and what is wrong with it". Health is four rows of problems. With no start
command the centre is a drawing and a button. Nothing says the game's name (the tab says "alpha", the project is
"driftlight"), its verb, or how far it has come.

- The title is the game's name. Under it, the pillars from the Studio Bible on one line: verb, feeling, session.
  They stay in sight so a change can be held to them.
- Health keeps its four rows and gains a line above them: the milestone the game is at and what its gate still asks
  (Phase N9). Problems are then read against progress.
- "Where the game runs and what is wrong with it" becomes the build's own line: "Build 14 · 12 minutes ago · the jump
  feels heavier".
- "Agents at work" is **Crew**, as PRODUCT.md says and as the code's comments say; the sidebar's "Agents" too. In a
  game the lead reads **Creative director**, not Orchestrator, and "Code reviewer" does not show among the crew unless
  the game asked for one.
- A game's empty Chat asks "What should change in driftlight?" under "Orchestrator reads the code, makes the change,
  and runs the checks". Say it as a studio: "What should the crew do next?", with the creative director named.
- With three looks to choose and two questions open, the Stage shows two decisions, five moves and a composer at once,
  and Health falls below the fold. Show one decision at a time: the look first, then Your call.

### Phase N3: The steps ask what they say they ask

**As built:** Scope, Crew and Feel ask what their titles say, in studio words, with the default said and the reason for it.

- The door says "Still open: Alone, or with others? · Where will people play it? · How do we see the world? The steps
  ask, or say it in the sentence." None of Scope, Genre, Core verb, Crew or Feel asks them. Ask them in Scope, as three
  small choices under the cards, or drop the promise.
- Crew says "Three always come. Add up to two" while every game also gets an art director and an asset smith. Show the
  five who come, and mark on call the ones this idea needs ("For your idea"), as Genre and Core verb do.
- Feel shows `day_length_s 630 · resource_rate 1.15 · event_frequency 0.20 · pressure 0.50` to someone told "You need
  no experience making games". Say them as the day they make: "A day lasts about ten minutes. Something happens every
  five." The names stay in tuning.json.
- A cozy game opens Feel at "Calm, a little tense" with difficulty near the middle of the slider (the code's 0.45,
  the default for every tone but tense). A profile that says cozy should open calm and gentle.
- The game is never named. Offer a name on the plan page, three from the idea and a field.
- Seven steps come before anything plays. Keep them, and let **Draw the plan** show from Scope on, for someone who
  wants to play first and decide after.

### Phase N4: Sprites, past three tools

**As built:** Fill (G), Line (L), Rectangle (R), Select and move (S), Move the whole frame (M), Mirror (X), Flip (H), Shift and an arrow, Onion skin (O); the life-size view over the lock's grounds with another sprite beside it; `kind tile` with the three by three view and the Joins itself check. Select (S) marks a rectangle; dragged from inside it carries those pixels, Delete empties it, Escape lets it go.

Draw, Erase and Pick are enough to fix a pixel, not to make a sprite.

- Fill, Line, Rectangle, Select and move, Mirror (draw both halves at once), flip and shift by a pixel.
- Onion skin: the frame before and after, faint, while drawing a state.
- The sprite at the size the game shows it, over each ground the lock names, playing, beside the canvas. Today the
  canvas is the only view and it is 36 times life size.
- Tiles are pictures the workshop does not open (`assets/tiles/*.png` are checked in Look and drawn nowhere). A tile is
  a sprite of kind `tile` with one more check: it joins itself on the sides it claims. Show it repeated three by three.
- Two sprites side by side: the hero beside the enemy, to judge size and weight against each other.

### Phase N5: Sound you can hear

**As built:** Space or Play plays the cue in place (a loop twice, a stinger over the first loop), a playhead on the wave; the sound map with its silent moments and the mix heard together. The place is called Sound. WAV directly; OGG, MP3 and FLAC through ffmpeg.

The place is called Music and holds every sound. Stellar "makes no audio and plays none": a cue is judged from its
waveform and its checks, and Open hands it to another program. A studio where sound cannot be heard is not one yet.

- Rename the place **Sound**. Music is one kind of cue.
- Play a cue in place: Space plays, as in Sprites. A loop plays twice so the seam is heard. A stinger plays over the
  loop it interrupts. The level against the lock is heard as well as measured.
- **The sound map:** the moments of the game on one side (jump, land, collect, fall, win), the cue each plays on the
  other. A moment with no cue reads "silent". Today the place lists files; it also knows the sounds the code plays that
  are missing, which is half of this map already.
- Mix: the cues that play together, each with its level, so the music does not bury the jump.

---

## Part 2: what is missing

A studio has rooms for the world, the sound, the words, the day's build and the door out. Nebula has a crew member and
a command for most of these and no place for them: the level designer and `/level`, the narrative and quest designers,
the trailer editor and `/trailer`, the engine engineer. The person can ask and cannot see.

### Phase N6: Levels, the missing room

**As built:** Levels as text under `levels/`, drawn with the game's tiles, painted with a tile, checked with the jump of `tuning.json`, the playtest's marks on the level, Tiled brought in, the zones map.

The largest gap. The playtest says "23 of 40 plays fell here, on the left, near the bottom" over a photograph of the
level, and there is nowhere to open that level.

- **Levels**, a place in the Game section. A level is text, as a sprite is: `levels/<name>.level` gives its size, a
  letter for each tile and thing (from the sprites and tiles the game has), and the rows. The crew writes text, the
  game loads the data Stellar packs, the person can read a diff.
- The level drawn with the game's own tiles. Paint with a tile, place a thing, move the start and the goal.
- **The playtest's marks on the level itself.** Problem 1 and 2 sit where plays ended. Fix this opens the level at that
  spot with the level designer's composer.
- Checks the game will meet: the goal can be reached with the jump tuning.json gives, every gap can be crossed, nothing
  is placed inside a wall, the first screen teaches the verb before it tests it.
- For a game of rooms or zones, the map of how they join, from `data/zones.json`, which Content already reads.

### Phase N7: Builds, and the day's work

**As built:** Numbered, photographed builds in a strip under the game; a build alone or beside the latest; controls and what the game said while it ran; F8 notes; your own plays when the game reports them. An earlier build plays again as it was, beside the game as it is (alone when its server takes one address only), without changing the game; Back to the latest returns. A play the game does not report is kept too.

The Stage shows the latest build. A studio looks at the day's work together and remembers what the game was.

- **The build strip:** every build with the photograph Stellar already takes, its number, when, and its one line.
  A press plays that build. "It was more fun in build 9" is then something the person can check and go back to.
- Two builds side by side, playing or as photographs, for "did the look get better".
- **Your own plays count.** When the person plays on the Stage, their run is kept as a ghost run among the
  playtester's, marked as theirs. A key while playing drops a note at that moment, with its photograph, for the crew.
- The game's controls on the Stage: which keys or pad buttons do what, from a `controls.json` the engine engineer
  keeps. Today a person opening the Stage is not told how to play their own game.
- What the game says while it runs: its errors, its frame rate, how heavy it is to load. A crash on the Stage should be
  a card with its cause, as a failed run is since round 4.

### Phase N8: Story, for games with words

**As built:** Story, offered when the game has words: branch map, script, character sheets, checks, and the strings still in code.

The door understands a visual novel, a dating sim, an RPG. Their words have no place.

- **Story**, shown only when the profile has words. Lines as text (`story/<scene>.story`: who speaks, the line, the
  choices and where each leads), drawn as a script and as a branch map.
- Checks: a line nobody can reach, a choice that leads nowhere, a character whose voice drifts from their sheet, a
  scene too long for the session the Bible promises.
- Characters as sheets: name, what they want, how they speak, their sprite. The narrative designer writes to them.
- Every string out of the code and into data, so a second language is a file and not a rewrite.

### Phase N9: Milestones, so the game goes somewhere

**As built:** Six milestones with gates read from facts Stellar already holds, the move that closes the open gate, and `notes/decisions.md`.

Large games get phases and gates in notes/production.md. A jam or indie game gets "the tasks ahead", and after the
first plan nothing says how far it is from done.

- Six milestones every game has, each with a gate Stellar checks from facts it already holds:
  **It plays** (one command starts it) · **It feels good** (a playtest where more than half reach the end, the feel
  dial touched) · **It looks like itself** (a look chosen, the review says there) · **It sounds like itself** (no
  silent moment in the sound map) · **It is whole** (a start, an end, a way to pause, how to play) · **Ready to show**
  (Phase N10's list).
- The Stage shows the one the game is at, what its gate still asks, and the move that closes it. This replaces "one
  next move" guessed from the look alone.
- The Bible's decisions as a log: each Your call answered, with what was chosen and why, so the crew and the person
  can read why the lights fade.

### Phase N10: Ship, the door out

**As built:** Ready to show, weight, credits, the package made here, the store page with build photographs, a friend's notes as Your call cards. Nothing is published.

Nothing in Nebula ends in a game someone else can play. `/trailer` makes a trailer and the store page's words into
files nobody is shown.

- **Ship**, the last place. **Ready to show**, a list Stellar checks: a title screen, how to play, pause, sound on and
  off, an end, every sound and picture credited with its licence (CREDITS.md is already read), it loads under a size,
  it holds its frame rate, no error in a full play.
- **Package:** the folder or zip a web host takes, made on this computer. Stellar has no service to publish to; it
  says where the file is and what to do with it.
- The store page here: the name, the line, three photographs chosen from the build strip, the trailer, the words.
- A playable build for a friend, and their notes back as Your call cards.

### Phase N11: The game's own interface, and who can play it

**As built:** In Ship: one font, text large enough, the palette as a colour-blind player sees it, the HUD inside the safe area (3.5% of the shorter side in from every edge; places in numbers or worked out from the code's own), and three ways to play as Your calls.

- Menus, the HUD and the font are pictures and words no check reads. Look gains them: text large enough at the size the
  game is shown, the HUD inside the safe area, one font family.
- The palette seen as a colour-blind player sees it; the hero against every ground by contrast, which the sprite
  checks begin.
- Keys that can be changed, text that can be made larger, a mode without time pressure: offered as Your call cards
  when the genre makes them matter.

---

## Order and size

| Phase | Size | Why this order |
| --- | --- | --- |
| N1 One studio, one way to move | Medium | Every later place needs the shape and the sidebar it sets |
| N2 The Stage says where the game is | Small | The first screen of every game; mostly words and one line |
| N5 Sound you can hear | Medium | The one place that cannot do its own job |
| N6 Levels | Large | The largest missing room; the playtest already points at it |
| N7 Builds, and the day's work | Medium | Makes play, not chat, the centre of the studio |
| N9 Milestones | Medium | Gives N2's line its facts and the game an end |
| N4 Sprites, past three tools | Medium | Good already; this makes it enough to work in |
| N3 The steps | Small | Words and defaults |
| N10 Ship | Large | Needs N7's photographs and N9's gates |
| N8 Story | Large | Only some games; after the rooms every game needs |
| N11 Interface and access | Small | Checks added to places that exist by then |

## Decisions (2026-12-20)

- Build N1 and N2 first: one shape for every studio place, and a Stage that says where the game is.
- Stellar plays audio itself (N5): Space plays a cue in place, a loop twice so the seam is heard. PRODUCT.md's
  "makes no audio and plays none" changes when N5 is built; Stellar still makes no audio.
- A level is Stellar's own text (`levels/<name>.level`, as `.sprite`), with import from Tiled as Sprites imports a PNG.
- Ship (N10) stops at the Ready to show list and a package made on this computer. Stellar publishes nowhere.

## Checked item by item (2026-12-20)

Every item of this plan and of the four before it was looked for in the code, not taken from the phase headers. Nothing was missing; these were half built and are built now:

- The sidebar's Game section is in the plan's order: Stage, Levels, Sprites, Sound, Story, Ship.
- A crash on the Stage is a card with its cause and Fix the error, not a line with a tooltip.
- Fix this on a playtest's problem opens the level at that problem's mark with the level designer's composer.
- The line that says how to play was never shown: its label shared a name with the composer's row. It has its own name now.
- The newer buttons (the builds, the gate, Sound, the rooms' Pack, Text, Delete and the rest) carry an icon like every other.
- Side by side is the word in the shortcut list too, and an old group still called Endurance takes it.
- The status line no longer says "Run complete" when there is nothing to do about it.

- The Stage's second line says what the place is for ("Where the game runs and what is wrong with it") until the game has its verb, feeling and session, which then take the line.
- The code reviewer is listed among the crew once the game asks for one: its Studio Bible names it.
- The Missions brief has its Edit pencil beside the label; it puts the caret at the end of the brief.

## The first screen of a new game (2026-12-20)

A new game's first run showed grey squares and unnamed grey bars on a black page, because Stellar's own rules asked the crew for "the verb on screen in grey boxes". They ask for a first sketch now (`studio_first_sketch`, src/core/studio.cpp): four or five colours from the Bible's look and feeling, each thing a simple shape of what it is, a ground and a sky that fill the window, every bar named, the game's name and its controls on screen, winning and losing said in words, one small motion. The rule is in the plan's first task, in /prototype, in a game's first prompt and in what every game run is told, so a game begun before this is brought to the sketch with its next change to what is seen. The look the person chooses from three pictures still replaces it. Checked by test that the words reach all four places; what a real crew draws from them has not been seen yet.

## The first minutes after setup (2026-12-20)

Three more things a person met right after a game's setup, fixed with the first screen above. The chat showed Stellar's whole ask to the crew as the person's own message; it shows the idea and the two tasks now (`project_prompt_shown`), and "Next task: …" for a later one. The lead spoke as "Orchestrator" while the composer called it Creative director; it speaks as Creative director in a game. The button of a finished first run opened the chat with the game in a pane beside it; for a game it says "Play it on the Stage", opens the Stage and starts the game, and the chat is titled "First playable". The first two were seen in a capture; the Stage entry is not captured (the container has no way through the setup's last page yet).

## The wizard's scope step, with pictures (2026-12-20)

Drawn first on the canvas "Nebula · New game" and approved there. The step "How big is it?" was four cards of text and three rows of chips. Each size has a picture of how much game it is now (Jam one screen, Indie a small island of places, RPG a whole land with a route, Online world islands with beacons and other players), the six points of view are six pictures of the same farm, and a panel on the right, "Your game so far", says what the answers add up to: a picture that stays in outline until the genre and the verb are chosen, the size with who plays and from where in one line, three meters and the crew, plan, engine and systems (`paint_scope`, `paint_view`, `paint_so_far`, src/ui/app_game_steps.cpp). The pictures are a game's own world, so their colours are theirs and not the theme's. Not built: the same panel in the other six steps, filling in as the canvas's second board shows.

## Settled as built: tabs on the Stage

- Whether Playtest, Look, Balance and Content become places in the sidebar or stay tabs that open inside the Stage.
  This plan assumes tabs inside the Stage, so the sidebar stays at six.
