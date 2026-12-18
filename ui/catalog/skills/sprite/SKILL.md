---
name: sprite
description: Draw and animate game sprites inside the style lock, as text Stellar checks and packs
category: Design
---

# Sprite

Use this to draw, animate, fix or bring in a game's sprites. A sprite here is a text file,
`assets/sprites/<name>.sprite`: you write it as you write code. Stellar reads it, checks it, shows it
in the Sprites workshop and packs `<name>.png` and `<name>.json` (a Phaser atlas) beside it. Never
write those two by hand, and never draw a sprite as a PNG when it can be a `.sprite`.

| Command | What it does |
|---|---|
| `draw [what]` | A new sprite: four candidates in the lock, as `<name>-1` … `<name>-4`, for the person to pick |
| `animate [state]` | Frames for one state of the open sprite, on the motion's moments |
| `variants [n]` | More like the one chosen: the same idea, n other ways |
| `fix [check]` | Repair what a check found (palette, grid, feet, readable, hitbox, states) |
| `retime` | Make every state follow tuning.json again (`from`), without redrawing |
| `import [file]` | Bring a PNG in: its colours moved to the lock's, as a `.sprite` |
| `sheet` | Check the packed sheet and atlas are what the game loads, and wire them in |
| `critique [sprite]` | Read it as an art director would: silhouette, values, motion; then what to change |

## The file

```
# Lantern-bearer
size 16 16
colour k night
colour c moss
colour s #E8C9A0 skin
hitbox 3 1 10 15
state idle loops fps 2
frame
................
......kkkk......
(16 rows of 16 letters)
state jump once from jump_ms
frame take-off
(rows)
frame the top
(rows)
```

- `size W H`: every frame is that size. Keep both a whole number of the lock's grid cells.
- `colour L NAME`: a letter for a colour of the style lock, by the lock's own name. `colour L #RRGGBB name`
  is a colour of its own: use it only when there is no lock yet.
- A row is exactly W letters; `.` is nothing. One letter is one pixel.
- `hitbox X Y W H`: the body the game collides with, in the sprite's pixels.
- `state NAME` then `loops`, `once` or `holds`, then one of `fps N`, `ms N` (the whole state) or
  `from NAME`, where NAME is a value of tuning.json in milliseconds: the state then follows the feel dial.
- `frame MOMENT`: a frame, and the moment of the motion it shows (take-off, the top, the landing).
- The game plays a state as the animation `<sprite>-<state>` (`lantern-bearer-run`). Name states so.

## Before you draw

- Read `style-lock.json` and the Studio Bible's look. Only the lock's colours exist; if there is no
  lock, ask the art director for one (`/lock`) before drawing more than a placeholder.
- Open the sprites it will stand beside, and draw at their scale and weight of line.
- Find the states the game's code plays for it and the body it collides with. Draw for those.

## Draw

- Silhouette first, in one colour. If it does not read at game size, nothing else saves it.
- Three values for each material: base, shadow, light, lit from the lock's side.
- The face before the costume: at 16 px the eyes are the character.
- Outline as the lock says. No stray pixels, no banding, no shading that only follows the outline.
- Leave the row under the feet empty only if every frame does: feet stand on the last row they use.

## Animate

- Key poses on the motion's moments: take-off, the top, the landing. Name each frame's moment.
- The fewest frames that read (idle 2 to 4, run 4 to 8). Add an in-between only where a hold drags.
- Feet on one line in every grounded state. The body keeps its volume.
- What trails (a cloak, hair, a tail) trails one frame late.
- A loop's last frame leads into its first.

## Check, then hand over

- Stellar's checks are the bar: palette, grid, feet, readable over the lock's grounds, hitbox, and
  frames for every state the game plays. Fix what fails before anyone sees it.
- One sprite, one file, one change in Review: say what was asked and what you chose.
- Record anything brought in from outside, with its source and licence, in `assets/CREDITS.md`.
- Never someone else's character. Asked for one, say so and offer one of your own with the quality
  the person was after.

## Our style

(The studio writes this part: house rules every sprite is drawn with. For example: big heads, a
three-frame blink, no pure black.)
