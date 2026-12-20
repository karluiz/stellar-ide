# Stellar enhancements plan, round 4

A fourth critique of the app on 2026-12-20, after round 3 (Phases 11–15) and Nebula's co-director (`ce09183`).
Rounds 1 to 3 looked at pages at rest. This one looks at what happens between them, in 25 captures: a run at work,
a run that failed, a run that ended with a question, changes and proposals under review, the Activity drawer,
Run setup, the agent menu, Recall, the theme gallery, six tabs, a 900×700 window, a larger interface, a first
launch without a folder, a new space, a game's playtest.

Method: design review only. The web detector reads HTML and does not apply to a native Raven app.

Score: **27 / 40 (Acceptable)**. Round 3 scored 29 on resting pages; this is harder ground, not a step back.

| Heuristic | Score | Note |
| --- | --- | --- |
| Visibility of system status | 2 | A run that asked something says "Finished" with a green check; a working run leaves the page blank |
| Match with the real world | 3 | Plain words mostly; "1 graph change", "Evidence: run:fake" and "Harness" remain |
| User control and freedom | 3 | Steer, Stop, Undo, Keep, put back |
| Consistency and standards | 3 | The theme gallery draws an older Stellar; counts in Review disagree |
| Error prevention | 2 | The first launch without a folder makes the current one (the home folder, from the launcher) a workspace |
| Recognition over recall | 3 | Run setup's choices carry no word on what they do |
| Flexibility and efficiency | 3 | Keys, palette, Recall, steering |
| Aesthetic and minimalist design | 3 | Calm, but failure is said six times |
| Error recovery | 2 | Every failure offers one thing: Retry |
| Help and documentation | 3 | Good empty states; none at the moment something goes wrong |

**Strengths to keep:** steering a run from the same composer; Review's keys and the line that names them; the new
space door ("Say it in a sentence", "Makes nothing until you approve"); text contrast above 4.5:1 where measured.

---

## Phase 16: When it is your turn · done

The agent's answer ends "Do you want me to fix them the same way?" and the app answers "✓ Finished in 6s". In the
chat list the same chat says "now". Nothing says it waits for the person. Nebula had the same fault.

- A run whose answer ends in a question reads **Needs you** instead of Finished: on its line, in the chat list (the
  warning colour, as Captain's marks), in the tab's mark and in the notification.
- Over the composer, the question and its answers: **Yes, do it**, **No**, and the composer focused for anything else.
  When the agent lists choices, each is a button, up to three.
- `core/captain.cpp` already finds an ending question for the Captain; move it where Chat can use it too.

## Phase 17: A wait worth watching · done

While a run works, the page is the prompt, "› 5 steps" closed, and black. The one live line is in the composer.

- The last three steps show open while it works, the current one with its time, and fold when it lands.
- The first file it changes appears as a line with its +/− as soon as it is written; a press opens it.
- "A tool failed · expand Work activity for details" names something no longer on screen, and an agent recovers
  from most of these. Drop the message: the failed step shows in the list.

## Phase 18: Failure that helps · done

A failed run says so in six places (pill, step line, RUN ERROR, composer strip, chat list, status bar), has two
Retry buttons, and no next step.

- One card in the transcript: what happened in plain words, the tool's own message under it, and the actions that
  fit: sign in, change model, wait for the limit, open the folder, or Retry. Known causes: not signed in, usage
  limit, no network, tool missing, context full. Anything else: Retry and Copy the details.
- The pill and the chat list keep their colour; the strip, the status bar and the header's Retry go.
- "RUN ERROR" becomes a sentence.

## Phase 19: Review that decides · done

- **Proposals:** "Status: accepted" on something not accepted yet, "Evidence: run:fake", "confidence 90%", three rows of
  tabs, and the note's title larger than the proposal's. Show each memory as a card: what will be remembered, why,
  where it applies, with Keep or Skip on each one, not all or nothing.
- **Counts that disagree:** "Code changes · 5", "0 of 5 reviewed · 2 files" and "Change 1 of 1" on one screen. Count
  files in the tab and changes inside a file: "2 files", "Change 1 of 1 in zmain.c".
- **The primary action:** "Keep everything" is the accent button beside "Nothing was built or tested". While that is
  so, **Build and test it** is the primary one and Keep everything is secondary.
- The task's title touches the tab line: the page system's 18px belong there.
- Activity's two cards: "Your last run changed nothing · 1 check" and "1 thing to remember" for "Verification ready ·
  0 files" and "1 graph change".

## Phase 20: First launch and the edges · done

- **A first launch without a folder** opens the current one: the home folder from the launcher, "/" in the test
  ("What should change in /?"), and prepares it as a workspace. `main.cpp` says this must never happen, but only the
  case with a saved session is covered. Open the new-space door instead, with Open a folder beside it.
- **A 900×700 window** shows the ten places and none of the chats: Recent has its title, its search and no row. Let the
  places fold to one row of icons when fewer than four chats fit.
- **The theme gallery** draws a Stellar of months ago: the STELLAR wordmark, squares for icons, ORCHESTRATOR in
  capitals. Draw today's header, icons and composer.
- **A game's empty Chat** offers "Add a test for the least-covered part of the code". Offer the game's own next moves.
- **Run setup** says what each Mode does under its choice (Build changes files; Ask only answers; Review only reports).
- Memory Universe, with nothing in it, shows a search glyph with no field; hide it.

---

## Order and size

| Phase | Size | Why this order |
| --- | --- | --- |
| 16 When it is your turn | Medium | The app says "done" when it is the person's turn; it happens every day |
| 20 First launch (its first item) | Small | Agents can change files in a folder nobody chose |
| 18 Failure that helps | Medium | The worst moment has the least help |
| 17 A wait worth watching | Medium | Where most minutes are spent |
| 19 Review that decides | Medium | Finishes the loop |
| 20 the rest | Small | Edges |

## Decisions (2026-12-20)

- Build all five phases, in the order above.
- A question is answered with buttons over the composer; typing an answer always stays possible.

## As built

- **16:** the words are **Needs you** (chat list, over the composer) and **Needs your answer** (the run's line, the
  notification, a background workspace's tab, whose mark is an @ in the warning colour), which Side by side already
  used. "No" sends nothing: it sets the question aside, and that is kept with the chat. Answers come in the question's
  language (English or Spanish).
- **17:** the last three steps stay open, the one under way with its time from its third second; pressing their count
  shows them all. Under them, each file the run has changed with its +/−, as soon as a step leaves it; a press opens it.
  The run's card takes their place when it lands; a failed run keeps them.
- **18:** one card, with the causes named in `src/core/handback.cpp`: not signed in, a limit, the connection, a program or
  a model that is missing, a full chat, a folder that is gone (Open the folder; also when
  Stellar's own saves left an empty one in its place. Opened where it is now, its old tab goes, that empty folder is
  put aside in `~/.local/share/stellar/left-behind`, and the message that could not be sent waits in the composer), a busy
  service. The header keeps Retry
  only for a run recovered after Stellar closed in the middle of it, which has no card.
- **19:** each note and memory is a card with Keep and Skip (and Put it back); a link is kept with the things it joins. The
  raw form is behind **As it will be written**.
- **20:** the first launch opens a place of Stellar's own (`~/.local/share/stellar/start`) with the new-space door over it,
  which now also offers **Or open**: a folder on this computer, or a repository from its address. Closed, the empty chat
  under it asks "Where do you want to work?" with the same three ways. The place goes once a folder is open. Below 620px
  of sidebar the places become a row of signs.
