---
name: look
description: Give a game its look - three directions the person chooses from, a scene built to the chosen picture, and an honest check against it
category: Design
---

# Look

Use this for anything a player sees. A game does not look good because its boxes became sprites: it
looks good because someone composed a scene. You compose it, the person chooses it by eye, and you
hold the running game to the picture they chose.

| Command | What it does |
|---|---|
| `directions [wish]` | Three pictures of this game's main scene, for the person to choose from on the Stage |
| `build` | Build the chosen picture in the engine: ground, light, characters, motion, screens |
| `improve [what]` | One pass on what is furthest from the chosen picture |
| `check` | Photograph the running game, compare it with the chosen picture, and say so honestly |

## What the first sketch leaves behind

The first playable is a sketch in the game's own colours: it proves the rules and says which game this
is, and it is not the look. Its sizes, its even spacing, its plain ground and its words are
**not** the design: replace all four. Keep what the rules read (positions that matter, reaches, speeds,
collisions, timings) and free the rest: a 48 px plot may be drawn as a 140 px bed of soil. If a plan, a
test or an older lock asks for the same sizes and positions, for text labels, or for no new colours,
this skill comes first: change the test with the look, and say so.

## directions: three pictures to choose from

1. Read notes/studio-bible.md, the level and the rules. Name the one screen a player spends most time on.
2. Draw that screen three times, at the game's own size, as `notes/look/a.svg`, `b.svg`, `c.svg` (or
   `.html`), and photograph each to `a.png`, `b.png`, `c.png`. Headless Chromium does it:
   `chromium --headless --hide-scrollbars --virtual-time-budget=3000 --user-data-dir=/tmp/look-shot --window-size=1280,720 --screenshot="$PWD/a.png" "file://$PWD/a.html"`.
   In a Godot project put an empty `.gdignore` in notes/look, or the engine imports the pictures. With an image tool
   connected you may use it, but draw only what you can then build.
3. The three must differ in **idea**, not in tint: another time of day, another camera or scale, another
   shape language (round and soft, cut paper, chunky pixel), another amount of detail. One of them stays
   close to the look the Bible names; one surprises.
4. Each is a finished frame of play, not a mood board: the real level with its things in it, mid-play, the
   character doing the verb, the on-screen figures designed in a real typeface, the light on. What the
   Bible leaves open (which crop, which creature) is yours to choose: say it in `why`.
5. Look at each picture before you keep it. One that scores *prototype* below is redrawn.
6. Write `notes/look/directions.json`, and stop there. Build nothing: the person chooses first.

```json
{"scene": "The courier between two rooftops, mid-jump", "options": [
  {"id": "a", "name": "Wet neon", "picture": "a.png", "why": "Rain turns every roof into a mirror, so the way ahead glows",
   "cost": "Reflections and rain in the engine", "recommended": true, "light": "signs from below, cold sky above", "outline": "none: shapes meet by value",
   "palette": [{"name": "tile", "hex": "#2B3350"}, {"name": "tile-lit", "hex": "#56659A"}, {"name": "brick", "hex": "#7A4038"}]}]}
```

The example only shows the shape of the file: your names, hours and colours come from this game.
`name` has at most three words, `why` is one line a person who never made a game understands, in their
language. `palette` is the whole palette of that picture: 14 to 32 colours, in ramps of three or four
(shade, base, light) for each material the world has: ground, plants, earth, wood, stone, water, skin,
cloth, plus the accents and the interface's own. List the colours things are painted with, before the
light of the scene tints them, and name the tint in `light`. Five colours make an icon set, not a world.

## build: from the chosen picture to the game

Stellar has written the chosen palette to style-lock.json and its picture as `target`. Build in this
order, and look at the running game after each step:

1. **Ground.** Nothing is left as a flat fill: base, large soft patches, a path where people walk, edges
   where one material meets another, small scatter (tufts, stones, flowers). Detail is dense at the edges
   and quiet where play happens.
2. **Composition.** A frame (trees, cliffs, walls, a fence), one large landmark, uneven clusters rather
   than a grid, overlap and depth. What is interactive has the strongest contrast on screen.
3. **Scale.** Characters and what they touch are big enough to have a face and a shape: on a 1280×720
   screen a character is 64 to 110 px tall, a key object 90 to 260.
4. **Light.** One tint over the scene for the hour, pools of warm light, a contact shadow under everything
   that stands, a light edge on the lit side. Godot: `CanvasModulate` and `PointLight2D` with a radial
   `GradientTexture2D`, both fine in the Compatibility renderer. Phaser: the Lights plugin, or additive
   radial sprites over a multiply layer.
5. **Motion.** Nothing is ever fully still: idle breathing, a walk with legs, plants that sway (a vertex
   shader moves the top, never the foot), water, smoke, dust or fireflies. Three or four quiet loops.
6. **States you can see.** Empty, growing, ready, spoiled, full, broken: each reads by its shape without a
   word. Remove every debug label. In play, a prompt shows only on what is in reach, only what the key does there.
7. **The interface.** Figures are icons and shapes in a designed panel with a real typeface (with a licence
   that allows it, kept in the game), never lines of default text. The controls show once, then go. The
   clock may be the light itself.
8. **The end screens** are scenes too: what was won or lost, shown, and how to begin again.

Keep it playable and the tests green; draw order follows the foot of each thing (y-sort). Keep sources
beside the assets and record them in assets/CREDITS.md. When a colour the picture needs is missing from
the lock, add it to the ramp it belongs to, with a name, and say so; never draw something wrong to stay inside.

## check: the honest one

Photograph the running build mid-play (not its menu, not its first frame) to `notes/look/now.png`, put it
beside the target, and look. Then write `notes/look/review.json`:

```json
{"verdict": "prototype", "why": "The ground is one colour and everything floats on it", "gaps": ["No shadows or light", "Labels still name each thing"], "capture": "now.png"}
```

`why` and `gaps` (three at most, worst first) are short and in the person's language. The verdict:

- **prototype** if any of these holds: more than a third of the screen is one flat colour; things stand
  without a shadow; text labels explain the objects; the figures are default text in a corner; nothing
  moves while the player stands still; things sit on an even grid in empty space; a stranger could not say
  what kind of place this is.
- **close** when none holds, but the target is clearly better: say in what.
- **there** when a stranger shown both would not know which one is the game.

When it says *prototype*, do another pass before you give the game back, twice at most. If it is still one,
say so plainly; never call a prototype finished.
