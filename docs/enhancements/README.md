# Enhancement rounds

Each file here is one critique of the built app and the plan that came out of it. A round looks at
captures of the real app in the test container, scores what it sees, and groups the findings into
phases; each phase is then built, checked in the container, and marked `· done` in its heading.

| File | What it looked at | Date | Phases | State |
|---|---|---|---|---|
| [round-1.md](round-1.md) | The whole app at rest: 20 surfaces, dark and light | 2026-12-19 | 1 to 5 | all built |
| [round-2.md](round-2.md) | The whole app again after round 1: 25 surfaces | 2026-12-19 | 6 to 10 | all built |
| [round-3.md](round-3.md) | The whole app after round 2: 31 captures | 2026-12-20 | 11 to 15 | all built |
| [round-4.md](round-4.md) | What happens between pages: runs at work, failed, waiting; review; Activity | 2026-12-20 | 16 to 20 | all built |
| [nebula.md](nebula.md) | Nebula, the game studio: what is there and what is missing | 2026-12-20 | N1 to N11 | all built |
| [round-5.md](round-5.md) | The work side and the studio side by side, in the windows people have: 42 captures | 2026-12-21 | X1 to X11 | all built |

Rounds 2, 3 and 5 end with "Questions this critique leaves open": decisions that were the person's to
make and were not made in that round. Read those before starting a new round.

## A new round

1. The next whole-app round is `round-6.md`, with phases numbered on from the last (21, 22, ...). A round
   about one area takes the area's name, as `nebula.md` does, and its own letter for its phases.
2. It opens as the others do: what was looked at and on which build, the scores, the findings, then
   the phases, then "Order and size", then the questions it leaves open.
3. A finding names the capture it was seen in. Nothing goes in from reading the code alone.
4. A phase's heading gains `· done` only when it was seen working in the container, and the round gets
   an "As built" section saying what was built differently from the plan and why.
5. A round that is built is not edited again, except to answer one of its open questions. What comes
   later goes in the next round.

## The agents

Two agents do this work the same way each time. Their definitions are in [agents/](agents/); Stellar
reads agents from `.stellar/agents/`, which git does not track, so copy them there once:

    cp docs/enhancements/agents/*.md .stellar/agents/

- **enhancement-critic** looks at the built app and writes a round. It reads and takes captures; it
  never changes the app.
- **enhancement-builder** builds one phase of a round, shows it working, and marks it done.
