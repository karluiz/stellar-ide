# Stellar icons: the Orbital line

Stellar draws its own icons. They are not Lucide, Material or any other library, and they are
not copied from any film, ship or logo. Each one is a small piece of a solar system. Read this
before you add or change one.

## The rules

1. **Grid and stroke.** A 24×24 viewBox, `stroke-width="1.8"`, round caps and joins, no fill
   on the root `<svg>`. Keep 2 units of margin unless a shape needs the edge.
2. **The orbit.** When an icon has an orbit, it is an ellipse or arc tilted **20°**
   (`transform="rotate(-20 cx cy)"`), never upright. It's the one curve the set shares.
3. **One solid body.** Each brand icon has one filled planet, star, module or visor
   (`fill="#E5E5E5" stroke="none"`). Endurance is the only exception, with four modules on its
   ring. Pure-outline icons look generic.
4. **Gaps where something passes behind.** An orbit that goes behind a body breaks there; a
   moon riding on a line breaks the line around itself. Don't stack strokes on top of each other.
5. **Readable at 16px.** Most icons are drawn at 16–17px, some at 14px. Every icon must pass
   the 16px check below. Things that broke down there in the first drafts:
   - An ellipse with a dot in its middle reads as an **eye**. Keep the centre of a ring empty,
     or put the body on the orbit.
   - Two crossed orbits around a core (a gyroscope or atom) turn to mush.
   - A partial circle with a short tail reads as a **question mark**.
   - A small orbit inside another shape (a folder) is noise. Use a plain solid body instead.
   - Concentric arcs around a dot read as the common "broadcast" icon.
6. **Original shapes only.** The space theme, never a recreation of a real ship, robot, logo or
   a film prop.
7. **Colour.** Draw in `#E5E5E5`. The app tints every icon with the text colour
   (`TintText="true"`), so it follows each theme. Never bake a theme colour into an icon.

### Which icons get the full treatment

| Group | Icons | Treatment |
|---|---|---|
| Places and identity | sidebar destinations, header actions, crew, Recall | Full Orbital line: orbit, solid body, gaps |
| Actions | copy, edit, send, stop, search, archive, fork, quote, read… | Same stroke and corners, at most one solid detail, no orbit |
| Small signs | close, check, chevron, thumbs, tokens, sun/moon, sound | Leave the plain shape; match only the stroke and caps |

An action icon you have to look at twice costs people time on every click. Keep the orbit for
places and identity.

### Third-party marks

`ui/icons/third-party/` holds the Claude and Kimi marks that name the harness in the run setup chip
and the Harness pickers. They are the one exception to rule 6: each product's own published mark,
unmodified and in its own colours, used only to name the tool. Their sources and the rules for
touching them are in `third-party/README.md`.

## The set

| File | Used for | Idea |
|---|---|---|
| `nav-chat` | Chat | A speech bubble drawn as an orbit, with a moon riding on it |
| `new-chat` | New chat (header, drawn in code by `nav_icons.cpp`; also the sidebar) | The same bubble, left open where a new star breaks through |
| `encore` | Endurance (header) and Encore groups | Four modules on a station ring, one per place a chat can take. The header draws it in code (`App::paint_endurance_icon`); this is its drawing at rest |
| `activity` | Activity (header, drawn in code by `nav_icons.cpp`; also the run's live line) | A pulsar: a dense core with two jets, crossed by the front of its ring |
| `nav-canvas` | Design canvas | A hypercube seen face-on with a solid cube at its heart |
| `nav-workflows` | Workflows | A gravity assist: a path from a start point swings around a body to the next step |
| `nav-compare` | Compare | Two worlds, one open and one decided, split by a tilted line |
| `nav-files` | Files | A folder holding one solid body |
| `nav-agents` | Agents | A crew helmet with a solid visor tilted 20° |
| `team` | Crew log, teams | Two helmets, one behind the other |
| `delegate` | A subagent starts (Work activity) | A mothership sends a probe out |
| `nav-review` | Review | A telescope trained on a star |
| `nav-knowledge` | Knowledge | A planet with its orbit and one moon |
| `nav-worktrees` | Worktrees | One body, two trajectories leaving it |
| `recall` | Recall | An orbit coming back around to where it started |
| `nav-settings` | Settings | Sliders whose knobs are planets, one solid |
| `annotate` | Annotate (HTML preview) | A pen whose line ends in a body |
| `full-screen` | Full screen (HTML preview) | Two corners open around a planet |
| `page-screen`, `page-tablet`, `page-phone` | Width of a page (the browser beside the chat) | The plain outline of each device, at its own proportions |
| `open-out` | Open in browser | A window with its planet, and the way out of it |
| `pull-request` | A pull request (Automata: open it in the browser) | Two commits on one line, and a third whose branch turns back towards them |
| `terminal` | The terminal (status bar: raise or lower its drawer) | A window with a prompt and a line being typed |
| `alert` | A status that needs a look (the Stage's health rows, Review's "Nothing was built or tested") | A plain warning triangle with its mark: a small sign, beside `check` and `close` |
| `more` | What an answer can do when its line has no room (an Endurance pane's Copy, Fork, Quote and Save note) | Three small bodies in a row: a sign, not a picture |
| `attach` | Attach the open file | A clip holding a body |
| `space-talk` | An idea for a new space | A screen with a body on it |
| `space-proposal` | An idea for a new space | A page, and the line to sign |
| `space-report` | An idea for a new space | A page of lines |
| `space-join` | An idea for a new space | Two ways that meet in one body |
| `space-papers` | An idea for a new space | Sheets, one over the other |
| `space-code` | An idea for a new space | Brackets around a body |
| `space-decision` | An idea for a new space | A scale with one side solid |
| `space-sheet` | An idea for a new space | A grid with one cell filled |
| `space-picture` | An idea for a new space | A picture with its sun |
| `space-move` | An idea for a new space | A folder that goes on |
| `space-look` | An idea for a new space | A clock whose hand passes a body |
| `space-news` | An idea for a new space | A pulse that reaches a body |

The four of an open file (`annotate` to `attach`) and the sidebar's are drawn by `src/ui/nav_icons.cpp`, which moves them: change both.

### Agent kinds

One sign per `category:` an agent can have, named `kind-<category in lower case>`. A lead agent
(`orchestrator: true`) reuses `team`.

| File | Category | Idea |
|---|---|---|
| `kind-build` | Build | A module docking into the gap of a ring |
| `kind-data` | Data | A tilted stack of rings, the top one solid: a database in orbit |
| `kind-design` | Design | Starlight split by a prism |
| `kind-operations` | Operations | A relay satellite with its two panels |
| `kind-quality` | Quality | A calibration reticle holding a star |
| `kind-research` | Research | A radio dish listening |
| `kind-writing` | Writing | A comet whose tail writes a line |
| `kind-security` | Security | A planet held inside its shield |
| `kind-workflow` | Workflow | A capsule delivered along its orbit |

They appear only where people choose an agent, small and muted so the names stay loudest: once
per category heading in the marketplace, before each row of the definitions list and the
composer's agent picker (14px, 75% opacity), and before the category in the marketplace's
detail. Never in the transcript, Work activity or the header. An agent without a category shows
no sign, never a placeholder (`App::agent_kind_icon`).

**A new category** needs its sign: draw `kind-<name>.svg` by the rules above, render it, add it
to the completions of `category:` in `src/core/workspace.cpp` and to this table. Until then, agents of
that category show no sign.

The concept boards live in the "Stellar icon concepts" design canvas (ask the team for the link).

## Adding or changing an icon

1. **Name it.** Use lower-case words joined with `-`. Sidebar destinations start with `nav-`.
2. **Draw it** in `ui/icons/NAME.svg`, starting from a similar icon, with one element per line:
   ```svg
   <svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="#E5E5E5" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
     <g transform="rotate(-20 12 12)">
       <path d="M2.8 12a9.2 3.6 0 0 0 18.4 0"/>
     </g>
     <circle cx="12" cy="12" r="3.6" fill="#E5E5E5" stroke="none"/>
   </svg>
   ```
   Only `path`, `circle`, `ellipse`, `rect`, `g` and transforms. No `<style>`, text, gradients,
   masks or embedded images.
3. **Render it and do the 16px check:**
   ```bash
   PREVIEW_DIR=/tmp ui/icons/render.sh --preview NAME
   ```
   This writes `ui/icons/NAME.png` (48px, the file the app loads) and `/tmp/NAME-preview.png`:
   the icon at 96px over its 16px rendering blown up. In the bottom half it must still say what
   it means, and must not read as one of the shapes in rule 5. Look at it next to two or three
   icons of the set.
4. **Use it.** In XML, as the sidebar and header buttons do:
   ```xml
   <Image Source="icons/NAME.png" Width="16" Height="16" TintText="true" HitTestable="false" AccessibleHidden="true" Slot.VAlign="Center"/>
   ```
   In C++, `icon_texture("NAME")`, then `Rimage_set_tint_text(image, R_TRUE)`. An icon is
   decoration: the button or row it sits in carries the accessible name.
5. **Check it in the app**, in a dark and a light theme, with the container
   (`.claude/skills/test-in-docker/shot.sh`), never on your desktop.
6. **Commit both files**, the `.svg` and the `.png`, and add a row to the table above.

`ui/icons/render.sh --all` re-renders every PNG. Only use it after a change that touches every icon, since it rewrites PNGs you didn't change.

| `insert`, `row`, `table` | Take it to the next message: Insert, quote the row, quote the table | A line turning in with its arrow; a row of three cells; a table with its header |
| `game`, `game-jump`, `game-puzzle`, `game-cozy` | Nebula: the game page of the Captain's door and the studio's / commands | A gamepad; a figure over the arc of a jump; a puzzle piece; a small house with a chimney |
| `feel`, `ghost` | Nebula's feel dial (the browser bar) and ghost runs (the header, its pane) | Three sliders at different heights; a small ghost with two eyes and a wavy hem |
| `watch` | Watch the code a run writes (the run strip, shown once the run changed code) | An eye: an almond with its iris and pupil |
| `stellar-command` | Stellar commands in the / menu | A four-point star in a ring, in a mid blue that reads on dark and light (the list draws icons as they are) |
| `insignia-impeccable`, `insignia-taste`, `insignia-hyperframes`, `insignia-pstack` | Stellar insignia (Settings, the / menu, an answer's heading) | Mission patches in colour, each its own shape and thread with a stitched inner border; drawn as SVG, kept as 96 px PNG |
