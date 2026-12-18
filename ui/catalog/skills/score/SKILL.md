---
name: score
description: Write, loop, layer and mix a game's music and sound inside the audio lock, with every source recorded
category: Design
---

# Score

Use this for a game's music and sound: loops, stingers, ambience and effects. Every cue is a file
under `assets/audio/` (`music/`, `stingers/`, `ambience/`, `sfx/`). Stellar measures each one, checks
it against the audio lock and shows it in the Music studio. Stellar makes no audio itself: you make
effects in code, and music comes from the tools and services the person has connected, or from them.

| Command | What it does |
|---|---|
| `compose [what]` | A new music cue held to the lock: a few takes, named `<name>-1` … for the person to pick |
| `loop [cue]` | Make a cue close cleanly: a whole number of bars, no tail of silence, no click at the seam |
| `layer [cue]` | Split or add stems that play together (calm, danger), all the same length |
| `stinger [moment]` | A short cue for one moment of the game, in the lock's key |
| `sfx [what]` | A sound effect made in code (jsfxr-like parameters, kept as data beside the file) |
| `mix` | Set levels across cues: music under effects, nothing clipping, the lock's level |
| `master [cue]` | Bring one cue to the lock's level and format, without changing what it is |
| `critique [cue]` | Listen as an audio director: what it says, where it tires, what to change |

## The audio lock

`audio-lock.json`, at the root, is to sound what the style lock is to pictures:

```
{ "key": "D minor", "tempo": 96, "instruments": ["felt piano", "bowed glass", "soft kick"], "level": -16 }
```

`tempo` is in beats a minute, `level` the average level a cue sits at, in dB. If there is no lock,
write one from the Studio Bible's feeling before making more than a placeholder.

## Before you write

- Read the Studio Bible's feeling and the audio lock. Only the lock's key, tempo and instruments exist.
- Find where the game plays sound and what it names: write the file the code asks for.
- One job a cue: a loop sits under play, a stinger marks a moment, an effect answers an input.

## Compose

- A motif of a few notes first. If it does not hold alone, more instruments will not save it.
- Leave room: the player's own sounds are the lead instrument.
- A loop is 4, 8 or 16 bars at the lock's tempo, and its last bar leads into its first.
- A stinger ends on a note of the key so it can land over any bar of the loop.

## Loop and layer

- Cut on the bar. No silence at the end, no reverb tail lost at the start: render the tail and fold it in.
- The seam is silent to the ear: start and end near zero, or crossfade a few milliseconds.
- Layers of one cue are the same length to the sample, and each is useful alone.
- What changes with the game (calm to danger) changes on a bar line, driven by a value in tuning.json.

## Effects

- Made in code when no audio tool is connected: keep the parameters as data (`sfx/<name>.json`) so the
  feel engineer can tune them, and render the file from them.
- Short, with a clear attack. Vary pitch a little on repeats so it never machine-guns.
- An effect the player causes answers within a frame.

## Mix

- Music sits under effects. Nothing clips. Every cue at the lock's level for its kind.
- 44.1 or 48 kHz. Mono for effects that are placed in the world, stereo for music.

## Check, then hand over

- Stellar's checks are the bar: source recorded, format, no clipping, level, the loop's length in
  bars, its tail and its seam, and a file for every cue the game's code plays. Fix what fails.
- Record every cue in `assets/CREDITS.md`: its file, where it came from (tool or service and plan),
  its licence, and the prompt that made it. Licences differ per service and plan: write what the
  person's own plan says, and say so when you do not know.
- Never someone else's song, voice or recognisable melody. Asked for one, say so and write the
  feeling the person was after.

## Our style

(The studio writes this part: house rules every cue is made with. For example: no drums in the
overworld, every stinger uses the lantern's bell.)
