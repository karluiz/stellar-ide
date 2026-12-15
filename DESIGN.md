---
name: Stellar
description: A calm neutral-black agent workspace for directing one lead, inspecting real delegation, and reviewing workspace knowledge.
colors:
  accent: "#E8794A"
  accent-text: "#101010"
  link: "#E88B5B"
  success: "#65C18C"
  warning: "#E5B567"
  danger: "#F07575"
  window: "#000000"
  panel: "#090909"
  input: "#111111"
  text: "#F2F2F0"
  text-disabled: "#8E8E8A"
  text-placeholder: "#9B9B97"
  border: "#252525"
  control: "#151515"
  control-hovered: "#1D1D1D"
  control-pressed: "#292927"
  control-border: "#343432"
  selection: "#262626"
  row-hovered: "#171717"
  track: "#262626"
  handle: "#737373"
  header: "#0A0A0A"
  tab-active: "#202020"
  popup: "#111111"
  popup-border: "#333333"
  section-label: "#92928E"
  muted-label: "#A3A39F"
  surface: "#070707"
  tabs: "#030303"
  section-header: "#090909"
  section-border: "#222222"
  tool-border: "#606060"
  composer-border: "#303030"
  activity: "#0C0C0C"
  activity-border: "#606060"
  status-bar: "#050505"
  status-border: "#202020"
  proposal-bar: "#15110E"
  proposal-border: "#4B3022"
  send: "#2B2B2B"
  send-hovered: "#3A3A3A"
  send-pressed: "#474747"
  send-text: "#F5F5F2"
  syntax-function: "#D8D8D4"
  syntax-strong: "#FFFFFF"
typography:
  display:
    fontFamily: "Figtree, Inter, Geist, IBM Plex Sans, Roboto, sans-serif"
    fontSize: "24px"
    fontWeight: 700
  view-title:
    fontFamily: "Figtree, Inter, Geist, IBM Plex Sans, Roboto, sans-serif"
    fontSize: "18px"
    fontWeight: 700
  empty-title:
    fontFamily: "Figtree, Inter, Geist, IBM Plex Sans, Roboto, sans-serif"
    fontSize: "16px"
    fontWeight: 700
  subtitle:
    fontFamily: "Figtree, Inter, Geist, IBM Plex Sans, Roboto, sans-serif"
    fontSize: "16px"
    fontWeight: 400
  group-title:
    fontFamily: "Figtree, Inter, Geist, IBM Plex Sans, Roboto, sans-serif"
    fontSize: "14px"
    fontWeight: 700
  body:
    fontFamily: "Figtree, Inter, Geist, IBM Plex Sans, Roboto, sans-serif"
    fontSize: "14px"
    fontWeight: 400
  message:
    fontFamily: "Figtree, Inter, Geist, IBM Plex Sans, Roboto, sans-serif"
    fontSize: "14px"
    fontWeight: 400
  header-brand:
    fontFamily: "Figtree, Inter, Geist, IBM Plex Sans, Roboto, sans-serif"
    fontSize: "14px"
    fontWeight: 400
  caption:
    fontFamily: "Figtree, Inter, Geist, IBM Plex Sans, Roboto, sans-serif"
    fontSize: "12px"
    fontWeight: 400
  label:
    fontFamily: "Figtree, Inter, Geist, IBM Plex Sans, Roboto, sans-serif"
    fontSize: "12px"
    fontWeight: 400
  data:
    fontFamily: "JetBrains Mono, Geist Mono, IBM Plex Mono, Roboto Mono, monospace"
    fontSize: "12px"
    fontWeight: 400
  code:
    fontFamily: "JetBrains Mono, Geist Mono, IBM Plex Mono, Roboto Mono, monospace"
    fontSize: "14px"
    fontWeight: 400
rounded:
  none: "0px"
  button: "8px"
  control: "10px"
  message: "12px"
  surface: "14px"
  proposal: "10px"
  tool: "10px"
  graph-node: "11px"
  circular: "17px"
spacing:
  hairline: "1px"
  compact: "3px"
  gap: "8px"
  row-gap: "8px"
  section-gap: "10px"
  control-x: "11px"
  card-gap: "12px"
  panel: "14px"
  region: "16px"
  transcript-gap: "18px"
  workspace: "24px"
  transcript-x: "26px"
  transcript-y: "30px"
  row-height: "36px"
  control-height: "32px"
  header-height: "44px"
  splitter: "3px"
  composer-editor: "88px"
  editor-inset: "0px 14px 14px 14px"
  graph-height: "360px"
  graph-grid: "24px"
  graph-row: "140px"
  content-max: "860px"
  user-message-max: "680px"
components:
  button-primary:
    backgroundColor: "{colors.accent}"
    textColor: "{colors.accent-text}"
    typography: "{typography.body}"
    rounded: "{rounded.button}"
    padding: "5px 12px"
    height: "{spacing.control-height}"
  button-primary-hover:
    backgroundColor: "{colors.accent}"
    textColor: "{colors.accent-text}"
    typography: "{typography.body}"
    rounded: "{rounded.button}"
    padding: "5px 12px"
    height: "{spacing.control-height}"
  button-flat:
    backgroundColor: "transparent"
    textColor: "{colors.text}"
    typography: "{typography.body}"
    rounded: "{rounded.button}"
    padding: "5px 12px"
    height: "{spacing.control-height}"
  button-flat-hover:
    backgroundColor: "{colors.control-hovered}"
    textColor: "{colors.text}"
    typography: "{typography.body}"
    rounded: "{rounded.button}"
    padding: "5px 12px"
    height: "{spacing.control-height}"
  button-send:
    backgroundColor: "{colors.send}"
    textColor: "{colors.send-text}"
    typography: "{typography.body}"
    rounded: "{rounded.circular}"
    padding: "0px"
    height: "32px"
    width: "36px"
  input-navigation:
    backgroundColor: "{colors.input}"
    textColor: "{colors.text}"
    typography: "{typography.body}"
    rounded: "{rounded.control}"
    padding: "5px 12px"
    height: "{spacing.control-height}"
  input-composer:
    backgroundColor: "{colors.input}"
    textColor: "{colors.text}"
    typography: "{typography.message}"
    rounded: "{rounded.surface}"
    padding: "14px"
  card-message-user:
    backgroundColor: "{colors.control}"
    textColor: "{colors.text}"
    typography: "{typography.message}"
    rounded: "{rounded.message}"
    padding: "11px 14px"
  message-lead:
    backgroundColor: "{colors.window}"
    textColor: "{colors.text}"
    typography: "{typography.message}"
    rounded: "{rounded.none}"
    padding: "0px 4px"
  tab-active:
    backgroundColor: "{colors.tab-active}"
    textColor: "{colors.text}"
    typography: "{typography.body}"
    rounded: "{rounded.none}"
    padding: "5px 12px"
  list-row-selected:
    backgroundColor: "{colors.selection}"
    textColor: "{colors.text}"
    typography: "{typography.body}"
    rounded: "{rounded.none}"
    padding: "5px 12px"
    height: "{spacing.row-height}"
  tool-header:
    backgroundColor: "{colors.section-header}"
    textColor: "{colors.text}"
    typography: "{typography.body}"
    rounded: "{rounded.tool}"
    padding: "12px 14px 10px 14px"
  activity-card:
    backgroundColor: "{colors.activity}"
    textColor: "{colors.text}"
    typography: "{typography.body}"
    rounded: "{rounded.surface}"
    padding: "14px"
  proposal-ready:
    backgroundColor: "{colors.proposal-bar}"
    textColor: "{colors.text}"
    typography: "{typography.body}"
    rounded: "{rounded.proposal}"
    padding: "14px"
  graph-node:
    backgroundColor: "{colors.panel}"
    textColor: "{colors.text}"
    typography: "{typography.body}"
    rounded: "{rounded.graph-node}"
    padding: "10px 13px"
  wiki-link:
    backgroundColor: "transparent"
    textColor: "{colors.link}"
    typography: "{typography.body}"
  knowledge-record:
    backgroundColor: "{colors.panel}"
    textColor: "{colors.text}"
    typography: "{typography.body}"
    rounded: "{rounded.none}"
    padding: "12px 16px"
---

# Design System: Stellar

## Overview

**Creative North Star: "The Quiet Agent Workspace"**

Stellar is a calm native command surface for directing one lead agent, reading a focused transcript, inspecting actual subagent state, and reviewing durable knowledge changes. Earth Dark establishes the default identity with forest-black planes, soft-white type, restrained green rules, and ocean-and-forest signals. The user-pinned Interstellar direction is translated into native Raven widgets rather than browser styling.

Navigation, conversation, and live delegation share one working screen without exposing three competing tab systems. The left navigator names user goals; the dominant center holds one task at a time; the right inspector appears only when activity, alerts, or a workflow step need it. Empty space remains dark. Only content-bearing tools such as the composer, activity summary, live map, and proposal notice receive rounded surfaces. Native graph motion communicates execution state, never decoration.

**Key Characteristics:**
- Forest-black structural planes with soft-white reading text and ocean-and-forest activity accents.
- Figtree interface type by default (Inter, Geist, IBM Plex Sans or Roboto by choice), 14px body and transcript copy, bold titles, and a monospace face only for paths, code, figures and review data.
- A unified 44px header, one plain-language left navigation, a central task switcher, and a contextual right inspector that starts folded.
- An 860px-centered transcript and floating composer, compact user bubbles, and plain lead messages. The lead agent's name above its message is a quiet muted byline, not accent. Every finished run closes with its turn, saved with the chat so earlier turns keep theirs:
  - a changes card, folded like Work activity, titled "N files changed this turn · M commits", with the total +added −removed in Success and Danger and a flat Review; inside, each commit (short sha, subject, counts) and each file (A/M/D, name, muted folder, counts). It opens by itself when it lists six rows or fewer;
  - "Crew log", the agent's own two or three sentences on what the human orchestrator asked, where, and what was done, always folded under the answer as a plain line (chevron and muted title, no header fill, 13px). The lead is asked to end with a `For the team:` paragraph and Stellar splits it off the answer;
  - one quiet footer: helpful / not helpful, the time, steps, failures and cost in cents (exact in the tooltip; when the harness reports no cost, `≈ $X est.` at list prices, with the price used in the tooltip), then input, output and cached tokens with small glyphs, only as the harness reported them; on the right, Copy, Fork a new chat from here, Quote in the composer and Save as a wiki note, all 15px glyphs in 28px flat buttons at 62% opacity. The answer's own copy button moves into this footer.
  - Not helpful asks why in a line under the footer; Remember stages that reason as a `feedback` memory in the knowledge proposal, to be reviewed like any other.
  - A fork is a new chat holding the conversation up to that turn; its first run starts a fresh agent session given the conversation so far.
- An empty Memory Universe shows only its canvas message: no zero counts, no Fit universe and no navigation hints until there is something to frame.
- Rounded content-bearing tools against square structural regions and one-pixel gray rules.
- Five Interstellar appearance families with fifteen Dark, Light, and Glass variants, native frosted and tinted materials, independent zoom controls, and system reduced-motion support.

## Colors

Earth Dark draws its identity from ocean and forest. Its grounds are dark with a quiet green tint; the green accent is reserved for the primary action, focus and the active state, and borders and secondary text are quiet green-tinted greys. Each planet uses its own accent for action over readable surfaces tinted toward its own hue in Dark and Glass.

### Primary
- **Planet Accent** (`accent`): Primary commitments, keyboard focus, active-tab indicators, lead and subagent activity, proposal emphasis, and graph identity. Primary buttons pair it with **Primary Action Ink** (`accent-text`) for readable contrast.
- **Ready Green** (`success`): Success semantics and positive syntax/string content.

### Secondary
- **Ocean Link** (`link`): Paths, keyboard references, wiki and external links, syntax types, and delegation-related navigation. Counts, statistics, statuses and receipt values are not links and do not wear it: statistic lines (Knowledge, Memory Universe, workflow summary, Compare side figures, the run close line) are muted, and receipt values are plain text.

### Tertiary
- **Amber Note** (`warning`): Warning semantics and numeric syntax.
- **Soft Alert Red** (`danger`): Errors and failed states, always accompanied by readable text.

### Neutral
- **Dark Window** (`window`): The center workspace, plain lead messages, graph field, and unoccupied space.
- **Deep Panel** (`panel`, `section-header`): Side-panel content, graph nodes, settings groups, and editor/review headers.
- **Inset Input** (`input`): Search fields, editors, popups, and the floating composer.
- **Soft White** (`text`, `syntax-strong`): Principal reading copy and strong Markdown emphasis.
- **Muted Botanical** (`muted-label`, `section-label`, `text-placeholder`, `text-disabled`): Secondary explanation, compact labels, placeholders, and disabled content respectively; the latter two are not for essential reading.
- **Rule Green** (`border`, `section-border`, `control-border`, `tool-border`, `composer-border`, `activity-border`, `status-border`): One-pixel separation, with stronger measured boundaries around floating tools.
- **Neutral State** (`control`, `control-hovered`, `control-pressed`, `selection`, `row-hovered`, `tab-active`): User bubbles and progressively explicit control, hover, pressed, selected, and active states.
- **Deep Structure** (`surface`, `tabs`, `header`, `status-bar`, `track`, `handle`): Navigation planes, tab strips, header/status chrome, and scrollbar anatomy.
- **Forest Proposal** (`proposal-bar`, `proposal-border`): A restrained review-ready notice, used only when a proposal exists.
- **Send Utility** (`send`, `send-hovered`, `send-pressed`, `send-text`): The circular neutral send control and its interaction ramp.

Tool headers and Activity share one stronger, planet-specific border treatment. The three structural Settings groups instead remove their outer frames while retaining section-header backgrounds with 10px rounded corners.

**The Planet Signal Rule.** Each planet's accent marks action, focus, links, or live execution. Quiet family-tinted values carry the workspace itself; never fill empty regions with the accent or use it as general decoration.

### Appearance families and variants

Five Interstellar appearance families provide fifteen variants. Earth Dark is the default and Earth appears first in the shared gallery, followed by Miller, Mann, Edmunds, and Gargantua. Ledger and High Contrast themes are disabled: their files are not loaded, their CLI aliases are rejected, and `select_theme` accepts only planet variants.

- **12 / 13 / 14 — Earth Dark / Light / Glass** (`earth-planet.xml`, `earth-planet-light.xml`, `earth-planet-glass.xml`): quietly green-tinted dark, near-neutral light, or frosted green-tinted surfaces (the green accent reserved for the primary action, focus and the active state) with ocean-blue links and green commitments.
- **3 / 8 / 15 — Miller's Planet Dark / Light / Glass** (`miller-planet.xml`, `miller-planet-light.xml`, `miller-planet-glass.xml`): cyan-tinted dark, near-neutral light, or frosted cyan-tinted surfaces, the cyan accent reserved for the primary action, focus and the active state, and blue links.
- **9 / 4 / 16 — Mann's Planet Dark / Light / Glass** (`mann-planet-dark.xml`, `mann-planet.xml`, `mann-planet-glass.xml`): glacial-blue-tinted surfaces in Dark and Glass (near-neutral in Light), the glacial-blue accent reserved the same way, and cyan links.
- **10 / 5 / 17 — Edmunds' Planet Dark / Light / Glass** (`edmunds-planet-dark.xml`, `edmunds-planet.xml`, `edmunds-planet-glass.xml`): umber-tinted surfaces in Dark and Glass (near-neutral in Light), the earthen accent reserved the same way, and teal links.
- **6 / 11 / 18 — Gargantua Dark / Light / Glass** (`gargantua.xml`, `gargantua-light.xml`, `gargantua-glass.xml`): amber-tinted surfaces in Dark and Glass (near-neutral in Light), the amber accent reserved the same way, and a yellow Warning distinct from it.

The existing internal indices remain stable for the original variants; Glass uses 14–18. `appearance.toggle` switches partners 12↔13, 3↔8, 9↔4, 10↔5, and 6↔11; from Glass it opens the corresponding Light variant (14→13, 15→8, 16→4, 17→5, 18→11). The unified header action shows a sun in dark or glass mode and a moon in light mode, with tooltip and accessible name updated to the destination mode. Settings provides the same paired action and opens the shared five-world gallery instead of maintaining a separate theme ComboBox or duplicate preview cards.

The carousel marks the selected finish with its primary button style. Theme changes preserve the active session and immediately restyle existing transcript entries, proposal surfaces, Activity markers, agent-kind labels, status labels, and lead/subagent graph nodes, including active-state colors. Structural Border outlines linked to the theme through `BorderWidth` also resolve from the active variant on every paint. Explicit `BorderColor` values and colors set through `Rborder_set_outline` remain fixed.

At launch, `--theme earth|earth-light|earth-glass|miller|miller-light|miller-glass|mann|mann-dark|mann-glass|edmunds|edmunds-dark|edmunds-glass|gargantua|gargantua-light|gargantua-glass` selects a planet variant; non-planet aliases fail with an explanatory error. `--memory` opens Memory Universe directly and bypasses the opening splash and score, matching the existing `--endurance` launch behavior.

Every planet variant shares the refined header/component rules: transparent header actions, palette-matched header surfaces, 32px controls, 36px rows, 3px splitters, 12×5px control padding, 8px spacing, 7px button corners, 10px tool-header corners, 14px composer/Activity corners, transparent composer inputs, and themed send/Activity/proposal surfaces. Families retain their distinct palettes, not different component geometry. The carousel's 104px-wide finish buttons keep full Dark/Light/Glass labels readable at 200% zoom.

Glass variants inherit their family's dark palette and reveal a restrained planetary wallpaper with three atmospheric color fields over a dark base. Layout boxes, scrollers, lists, file trees, and editing canvases use transparent solid materials instead of inherited glass, eliminating artificial full-pane rectangles; sidebars retain an 85% family-tinted structural wash. Raven's native Vulkan frosted material is reserved for neutral composer and Activity surfaces, with tinted glass for actionable proposals. Refraction, rim, saturation, and shadow are deliberately reduced. Secondary text uses family-matched high-contrast foregrounds, and the composer editor suppresses its nested glass surface so only the outer boundary remains. Wiki and Knowledge headers and footers are transparent rails rather than framed boxes. The world gallery uses its own opaque `gallery-backdrop`, so the working interface never bleeds through its preview deck. Structural tab strips use transparent Header and TabActive colors, retain one Separator divider, show a 2px Accent underline, and reserve an 8% family-tinted HeaderHovered wash for hover; lead transcript messages remain solid and fully unboxed rather than acquiring a glass rim. Composer focus uses the outer surface's opacity instead of drawing a second accent ring around the writing area; the text caret remains visible. The window itself is not transparent, preserving a stable working backdrop and readable text.

## Typography

**Interface font:** Figtree by default, chosen in Settings among Figtree, Inter, Geist, IBM Plex Sans and Roboto; each ships its regular and bold files (`ui/fonts`), with Roboto behind them for missing characters.
**Code font:** the chosen monospace (JetBrains Mono, Geist Mono, IBM Plex Mono or Roboto Mono), for paths, code, keyboard references, line-numbered material, figures and times. Never as decoration on labels.

**Display font:** Space Grotesk Light, the opening poem's face (`ui/fonts/SpaceGrotesk-*.ttf`, OFL), for page titles and empty-state headlines only. A technical grotesque, like a flight manual's headings: distinct from the interface family without leaving its calm (`Class="title display"`, `App::display_font`). It is the one voice that ties every destination to the opening; it never sets controls, rows or prose.

**Character:** Quiet, compact and reading-led. One interface family carries controls, panel titles and prose; emphasis comes from weight and the three text colour tiers, not from more sizes.

### Hierarchy
- **Page title** (display face, 26px): a destination's title (Review, Knowledge, Compare runs, Settings…), the mission's and the agent's name, and the empty chat's question.
- **Empty-state headline** (display face, 22px): under the state's drawn sign (below).
- **Panel title** (bold, 18px): an inspector's or pane's title (`Class="title"`).
- **Group title** (bold, 14–16px): a settings card, a Compare side.
- **Subtitle / selected name** (regular, 16px).
- **Body and controls** (regular, 14px, the theme's `FontSize`): transcript, lists, navigation, buttons, fields.
- **Caption** (regular, 12px, secondary colour): section labels in sentence case, ages, details, secondary lines, status. Nothing smaller.
- **Empty-state signs:** each empty state opens with an 88px drawn sign in the orbital line work of the chat's planet: muted rings and lines with one accent element (`src/ui/empty_signs.cpp`). Review a docking ring, Knowledge a constellation (with a waiting star when proposals wait), Compare one star with two orbits, Worktrees a splitting trajectory, Missions three waypoints, Remote a relay dish, Notes a comet writing a line, Files a sheet in orbit, runs a launch arc, Activity a quiet orbit. The state sits 38% down its page.
- **Star field behind empty pages:** Review (both tabs), Knowledge, Compare, Worktrees, Remote and Missions without Git draw a still, faint sky behind their empty state (`paint_star_field`): the sky of Missions and Tesseract at about a third of their strength, in the muted text colour, so a light theme shows graphite dots. Fixed by a hash, it never moves on resize and draws nothing between frames.
- **Code** (monospace, 14px in editors, 12px in compact data).

**The Reading First Rule.** Compact type raises scan density, never at the cost of legibility: prose stays at 14px and wraps, captions stay at 12px, and no text is set in capitals to look important.

## Layout

The native window opens at 1600×960 with a minimum size of 1100×680 and starts at 115% interface scale. A unified 44px header contains navigation, STELLAR, a workspace selector that also opens workspaces, run context, New chat, Activity, the paired appearance toggle, conditional Retry/Stop, elapsed time, and run state. Workspace names and run titles are shortened with full tooltips so they cannot collide with run controls. Above 150% interface zoom, contextual text hides to preserve the actions. A compact status strip spans the bottom with textual feedback and the current-theme button. The world selector fills the window when open. Inside an isolated task the run context gains a section-style ISOLATED TASK label and the task name, and Review task and Return to workspace join the flat header actions.

Between them, one splitter defines up to three resizable columns with 3px splitter targets. At startup, the left share is calculated from the framebuffer's logical width and current UI scale to fit navigation at its 240px minimum rather than expanding toward the 310px maximum on wide displays. The contextual right column starts folded, leaving the navigation and current task as the initial two-column composition.

- **Left navigation (240–310px):** Work contains Chat, Tesseract UI, and Missions; Workspace contains Files, Agents, Review, Knowledge, and Worktrees; Settings sits at the bottom. Only the selected destination receives a 10px-corner Selection fill, with immediate RowHovered and native ControlPressed feedback and no outline; navigation hover does not use a spring transition. This is a fixed navigation rail, not a second inspector: Recent chats and their search appear only while Chat is active, and every other task collapses that list and leaves quiet space.
- **Center workspace (minimum 420px):** Native switchers select Agent, Editor, Endurance, secondary resources, Review, or Tesseract UI without drawing global tabs. Agent contains an independently scrolling transcript above the floating composer, with a conditional follow-up queue bar between them. Files places a 260px native file browser beside the source editor; Definitions places a 240px searchable agent list beside its definition editor; its header shows the agent's identity, Delete and save state on the Definition tab only, and a browse title with one line of description on Agent marketplace and Skills. Both use the center rather than duplicating navigation in the left rail. Endurance retains task-local Canvas, YAML, Runs, and Live tabs; Review retains Code changes and Knowledge; Memory and Worktrees open through Knowledge and their own destination respectively.
- **Right inspector (300–380px):** An 18px bold title, a flat Alerts shortcut where relevant, and a flat Close sit on one line above one native switcher; the panel has no subtitle. Activity holds lead/subagent state, the run receipt, and a conditional review notice with a Default button; Alerts holds persistent notification history; Workflow step holds the selected Endurance node inspector. No tab strip appears.

The transcript is not a sequence of full-width message cards. User entries align right within the reading column and are capped at 680px; lead-side entries use the available reading width without bubble chrome. The composer is centered beneath that column rather than docked across the entire center pane. Pasted images appear above the prompt as a 76×60px rounded thumbnail with dimensions, encoded size, and a Remove action; the collapsed state leaves no attachment chrome.

Both sidebars fold independently with `Ctrl+B` and `Ctrl+Shift+B`. Above 150% interface zoom they fold automatically so the left destinations remain reachable, then restore their previous visibility when zoom decreases. Collapsed panes take no layout space and the center reflows. Folding preserves each pane's measured logical-pixel width as its slot coefficient; the center absorbs all space from a collapsed pane, and reopening subtracts the same width again so sidebars do not jump between modules. The status strip confirms the result. There are no web breakpoints or mobile navigation variants; native resizing, pane minimums, zoom-sensitive density, and folding define adaptation.

## Elevation & Depth

Structural depth comes from adjacent family-tinted values, one-pixel rules, inset fields, and generous black negative space. Ordinary transcript content, tabs, lists, settings groups, and editors have no ambient shadows. The composer, tool headers, and Activity tools appear floating because their rounded silhouettes and stronger borders contrast with the square workspace, not because of decorative shadow or glow. The world selector uses a full-window fade and deck motion instead of a floating shadowed panel.

The native read-only graph remains the bounded exception: nodes may use resting separation, spring-driven hover/selection lift, and a running halo. These effects communicate execution state and remain inside the graph.

**The Floating Tools Rule.** Reserve rounded tonal lift for content-bearing composer, tool-header, activity, map, and proposal surfaces. The world selector instead fills the window with a quiet backdrop and an animated central preview deck. Do not add ambient shadows or decorative glow to ordinary panels or transcript messages; graph effects must remain stateful and textual.

## Shapes

All five planet families share one structure: every theme file has the same selectors, radii and metrics as Earth, and only colours differ (each colour is Earth's lightness and chroma at the family's hue). Focus is a ring in the theme's Focus colour; the Send button's ring uses the composer's text colour because the Focus colour is its fill; a tab strip is one Tab stop and draws the ring inside its active tab; window buttons and keyboard-scrollable panes draw it inside their bounds; borderless lists, the file tree and text editors gain a 1.5px outline only when the keyboard moved the focus (Tab, arrows, a shortcut), not after a click or on arrival by one, and an empty editor shows no caret-line band unless focused that way; the Memory Universe and Tesseract canvases draw a ring whenever the toolkit's keyboard focus ring shows.

Text takes one of these sizes, the same scale as the web client: 12 for captions, ages, section labels, details and secondary lines (nothing smaller, so a caption stays readable at 100% zoom); 14 for body text, controls and compact cards (the theme's `FontSize`); 16 for a pane's subtitle or a selected item's name; 18 for a view's or inspector's title; and 20 or 24 only in empty states and the opening. Emphasis comes from weight and the text colour tiers, not from more sizes. Section labels are sentence case in the UI face ("Recent chats", "Remote servers", "Work activity"), never all caps and never monospace: monospace is for code, paths, figures and times. States read in words too ("Running", "Complete"); the code keeps its own constants. A run's or step's state is drawn with `controls::status_dot`: accent while it works or waits for someone, success when done, danger when it failed or was stopped, muted before it starts.

Two scales govern every measurement. Spacing is 4, 8, 12, 16, 24 or 32 (2 only as an optical nudge): 4 between a title and its subtitle or a label and its control, 8 between controls that belong together, 12 between groups and from a view header to its content, 16 for the outer margin of every centre view and the padding of cards and overlays (12 for compact cards in the inspector), 24 between sections. Corners are 10 for rows, bars, notices and editors, 14 for cards holding several controls, 16 for overlays; buttons and inputs keep the theme radius. Every centre destination starts at the same point: a transparent `tool-header` with `Slot.Padding="16,12,16,12"`, an 18px bold title, its subtitle 4 under it, and the content or tab strip 12 below; tab views use `Slot.Padding="16,0,16,0"` and a list sits 16 from its detail pane. Tree, combo and completion rows take the same inset rounded shape as list rows (toolkit branch `stellar-keyboard-and-rows`).

All planet variants share square structural panels, tab strips, and lead messages (0px). List surfaces, selections, and hover rows use a 10px radius with a compact inset. Only the full-bleed structure is square: the window ground, rails, tab strips and status bar. Every bounded surface that carries content is rounded: section-header groups (the note header and links footer, the workflow run header, the Settings groups) use 10px corners. Editor, Definitions, and Review tool headers use the same surface as section-header groups but gain a 10px radius and stronger measured border. Standard buttons are gently rounded (8px), general controls use a 10px base radius, and user bubbles are compact rounded forms (10px). Composer, Activity cards, workflow canvases, the Docs drawer, Settings groups and Memory Universe cards share a clearly rounded 14px silhouette; notices use 10px and overlays (palettes, Recall, Run setup, the agent picker) 16px. Carousel previews are 12px rounded cards: horizontal translation, scale, and dimming create depth without skewing the cards or their content. The 36×34px send control is circular in practice (17px radius).

Most divisions are one-pixel theme-colored strokes. Graph nodes retain an 11px native silhouette, small pill badges, circular pins, and curved delegation wires. Variants change border and surface colors with their palettes while preserving the shared component geometry.

## Components

### Control rhythm
Every control is 32px: buttons, text inputs, combo boxes, and icon buttons (`ControlHeight="32"`, 5px vertical padding in every theme), so a row of mixed controls shares one top and bottom edge. Buttons that end a stack of rows share one width so the fields beside them end on one line (Review: 116px). Tab views sit on the content edge (14px), and tabs are text with an accent underline on a single divider, with no strip or active fill.

### Pane limits
The navigation sidebar stays between 240 and 310px and the right panel between 300 and 380px, both while dragging and when the window grows; the center takes the rest and never drops below 420px. Stellar drags the dividers itself so the limits apply on the same frame (no shaking at a limit). Canvases never reframe while their size changes: Tesseract keeps its zoom and center, and the workflow graph reframes once the width has settled for 300ms. Fit frames Tesseract designs under a 24px top margin (the title and frame count live in the header); the canvas shows no shortcut hint line, the shortcuts live in its accessible description and in DESIGN.md, and the bottom margin (40px).

### Wormhole
The sixth world, after Gargantua: the neutral one. Graphite surfaces, one blue accent (#4C9AFF dark, #0A6CDB light), and no tinted chrome, in Dark, Light and Glass like every world. Its art in the gallery is the wormhole itself, rendered by the planet shader as a glass sphere that lenses the galaxy on its far side: the bend grows toward the rim, a thin Einstein ring wraps the edge, and the image swirls slowly around the darker throat. Wormhole Light keeps the lens darker than its surroundings so it still reads as glass.

### Platform conventions
The window follows its host. On macOS the close, minimize and zoom buttons are the round coloured buttons on the left of the header, and shortcuts are written with Apple's symbols in Apple's order (⇧⌘P, ⌘↩, ⌥⌘A), since Cmd acts as Ctrl. On Windows and Linux minimize, maximize and close sit on the right and shortcuts read Ctrl+Shift+P. Layout and code write shortcuts the portable way; `native_shortcut_text` converts every tooltip and shortcut label at startup and whenever a shortcut is shown.

### Copy answer
Lead answers end with the copy glyph in a 26px flat button whose icon lines up with the text above, at 62% opacity until hovered. After a copy it shows a check for 1.5 seconds and its tooltip reads Copied.

### Header
The unified header is 44px. Its icon buttons are 30×28px with 16px icons and its text actions 28px, so it stays a thin strip above the work.

### Sidebar grid
One left edge for everything in the sidebar: an 8px outer gutter and a 10px inner inset put section labels, destination icons, the list heading, the search text and chat titles all at 18px. Destinations are 32px rows with 2px gaps; the list heading's Archived toggle and archive icon are 28px, 11px text, right-aligned. The chat search is a plain 30px field with no external magnifier.

### Composer and status bar
The chat composer is compact: 12×10px shell padding, a 40px (two-line) editor that grows 20px per line up to 140px, 4px between the editor and its toolbar, and 30px icon buttons. The status bar's theme chip sizes to its content and sits flush with the right edge (8px), with a 16px planet.

### Files explorer
The tree and the agent list beside their editors fold away with the panel toggle to the left of the view title (same glyph as the navigation toggle), giving the editor the full width.

A code-editor tree directly on the workspace surface: no box, header, path field, or back/forward/up controls. Folders come first, then files, both in case-insensitive order; hidden entries are left out. Rows are 26px with a 14px indent, chevrons for folders, a filled folder glyph (drawn at runtime in the theme's Text colour) and, per file, its type's icon: a soft tile in the language's colour with its initials (`ui/icons/ft-*.svg`: C++ blue, TS, JS yellow, MD, YAML, JSON, shell, images as a picture…), the quieter outlined sheet when the type is unknown. Folders everyone knows by name take a colour (src, tests, assets, docs, wiki, scripts, ui, third_party…). The same icons lead the `@` file list in every composer, and the rows of the file search (Ctrl+Shift+O) and the content search (Raven's `Rtext_editor_add_completion_icon`). One click opens a file or toggles a folder; folders load lazily and stay open across refreshes. Status messages show workspace-relative paths.

What opens beside the tree depends on the file. Text opens in the editor. Markdown and SVG open on their **Preview** (an Edit | Preview pair in the header, the mode in use filled; opening at a line, from search, starts in Edit): Markdown in the 860px reading column of the chat, rendered as answers are, its links opening workspace files here and the web in the browser; SVG drawn sharp, at least 256 across and within the room. Pictures (PNG, JPEG, GIF, BMP, TGA) open in an image view, nothing to edit or save, with `path · width × height · weight` under the name; a picture smaller than the room keeps its own size, a larger one fits. Preview shows the text as it is in the editor, unsaved edits included.

A right click on a file, a folder or the empty space below opens the explorer's menu, as a code editor has it (`src/ui/app_files.cpp`); it selects nothing and opens nothing. A file: Open, Mention in chat (`@path` into Chat's composer), Reveal in file manager; a folder: New file…, New folder…, Find in folder… (the content search limited to it); then Cut, Copy, Paste (once something was cut or copied), Duplicate (`name copy.ext`), Copy path, Copy relative path, Rename… and Delete. The empty space: New file…, New folder…, Paste, Find in workspace…, Reveal, Refresh, Collapse folders. With the tree focused, F2 renames, Delete deletes, Ctrl+X/C/V cut, copy and paste, Shift+Alt+C copies the path. Names are asked in a small dialog with the name selected (a / in a new name makes the folders on the way); a new file opens, and the folders on the way to what changed open. Delete is confirmed and moves to the desktop's Trash (freedesktop.org, restorable); only when the Trash cannot take it is deleting for good offered, confirmed again. The open file follows a rename or move of itself or its folder, and closes when deleted.

### Buttons
Every button is one of three variants, 32px tall with 7px corners and 12×5px padding (set once per theme on `Widget="Button"`).
- **Primary:** Accent fill with AccentText. At most one per view, for its main commitment: Save file/agent/note, Run workflow, Create and run, Apply to workspace, Accept and write, Settings Done. A primary that cannot act yet is never shown as a dimmed accent block: Save file, Save agent, Save note and Attach to agent turn Flat until there is something to save or an agent open, and the marketplace and Skills actions stay hidden until a row is picked (the empty pane reads "Choose an agent" / "Choose a skill" instead of repeating the page title). Compare shows Discard both only while a finished comparison awaits a decision, and each side's Review in Worktrees / Keep row until that side has something to review or keep (not while it runs, not after it fails). Worktrees reads the selected task's diff whenever the page shows it and nothing is running (and again after every run, at once if the page is open when the run ends), so a task picked by Create and run or Return is never shown with an empty diff; with no unapplied changes, or once the task is applied, the hunk row hides and Apply to workspace turns Flat.
- **Secondary (Default style):** a raised fill (the theme's send-button tones) with no outline; high-contrast themes keep the outline. Every other text action in content: New, Duplicate, Validate, Fit, Add step, Restore task, Open file, Refresh diff, Pin, Review knowledge. A button that reads as text only is never a content action.
- **Destructive:** A secondary button with `Class="danger"`, whose label takes the theme's Danger colour: Delete agent, Discard mission, Forget memory, Reject, Discard, Delete, Forget. Never Primary.
- **Flat:** Transparent until hovered, only for toolbars and chrome: header actions (New chat, Activity, Retry, Stop), icon buttons, zoom controls, Close/Cancel/Skip, the inline Copy under answers, attachment Remove/Clear, and segmented toggles (Archived, Dark/Light/Glass). Navigation and Appearance icon buttons use 17px authored icons inside 36×34px targets.
- **Workspace tabs.** Each open workspace is one pill: its name and its close icon inside the same rounded shape, the active pill wearing the button fill; pills sit 8 apart. Close, plus and minus are drawn icons (`close`, `plus`, `minus`), never text characters.
- **Tab strips.** The selected tab's title is meant to read in the bold face as well as by its accent underline; that needs the toolkit change in `third_party/patches/raven-bold-selected-tab.patch` (apply it in `third_party/Raven` and land it upstream). A view's tools sit at the right end of its tab strip (Missions: step count, Fit, Auto layout, Add step), not on a row of their own.
- **Canvases.** A zoomable canvas keeps its labels at their size on screen: the flight plan's waypoint labels grow by 1/zoom when it zooms out to frame the plan, so they never read below 14 and 12.
- **Composers.** Every place that sends a prompt is one registered composer: chips for its choices (text and a tight chevron over a hidden list), Recall, the round send that wears the accent only with something to send, and Enter to send. Remote is one of them.
- **Weight.** One raised action per group: Primary for the moment's main action, Secondary (a raised fill from the theme's send-button tones, no outline) for the next most likely, and Flat text actions for the rest (Validate, Duplicate, Fit, Refresh). Fields keep their outline: it is what tells a field from a button. A destructive action that is not the moment's main action is a Flat text action in the danger colour (Forget, Unpair, Delete agent, Discard, Reject); it becomes a raised Danger button only inside the confirmation that asks for it. Stop stays raised while a run is going. High-contrast themes keep outlines on every button.
- **Sizes.** Height says where a button lives, never which screen it is on: **32** for every button in content (Primary, Secondary, Destructive, Flat, and 32×32 icon buttons, steppers included); **28** for chrome: the window header (`Class="header-action"`), panel close and fold toggles, list-header actions and segmented toggles (Live/Alerts, Answer/Diff, a flight log's step filter); **26** for an action inside a row or a strip (Cancel in a composer strip, the status-bar chips, an answer's footer, a list row's ···); **20** for the ✕ inside a chip. Nav rows are 32. Padding and corners are the theme's: no button sets `Metric.PaddingX` or `Metric.CornerRadius`, except list rows (10px, like every row) and a text link set flush with the text above it. Widths are set only to line buttons up (116 in Review, 104 for the theme finishes, 64 for a zoom value). The splash and the Tesseract prompt's round button are compositions of their own.
- **In code,** buttons come from `src/ui/controls.hpp` (`controls::button`, `icon_button`, `list_row`) with one of those kinds, so a view built at run time matches the layout.
- **Send:** Primary (accent fill) when the composer has text or an image, Default and disabled when empty, and Stop (stop icon in Danger) while the lead runs and the composer is empty. A circular icon button inside the composer, with a 16px send icon and accessible name `Send to lead`. Every variant supplies its Control, ControlHovered, ControlPressed, and Text colors. Send is disabled while the lead runs; Stop appears in the unified header only during a run.
- **Save file:** Code files autosave 900ms after an edit, so Save file is enabled only while there are unsaved changes. The Files header keeps one height with or without a file open, so opening one never moves the tree.
- **Confirmations:** Confirmation dialogs name the action on the button (Delete agent, Restore files, Apply changes, Discard mission) next to a flat Cancel; never Yes/No. Safe actions use the Primary button and Enter confirms. Destructive actions use the Danger colour on a default button and Enter cancels; Escape always cancels.
- **State:** Preserve native hover, pressed, disabled, and the active variant's keyboard-focus feedback. Do not communicate errors, completion, or availability by color alone.

### Navigation, Search, and Lists
- **Unified header:** Compact 14px identity/run text and quiet transparent actions sit on a palette-matched neutral header rather than an accent-colored run banner. The workspace name is itself the Open workspace action. Workspace/run text uses bounded lengths and full tooltips; it collapses above 150% zoom instead of overlapping actions. Endurance, New chat and Activity each pair a 16px Orbital line icon (the four-module ring, the opening bubble, the pulsar) with a visible text label, 7px apart, so no header action relies on an icon alone. Endurance's label switches to Leave Endurance while the places are shown.
- **Destinations and local tabs:** Global destinations are plain-language left buttons led by a 16px Orbital line icon (`ui/icons/nav-*.svg`, 1.8 stroke, tinted with the text colour) 8px before the label, with transparent inactive backgrounds, Selection fill only on the current destination, 10px corners, 8px horizontal padding (icons sit 16px from the rail edge), and no border. Native switchers preserve the underlying view indices and deep links. Tabs remain only within a task: Endurance Canvas/YAML/Runs/Live, Review Code changes/Knowledge, Knowledge Records/Notes, nested Diff/Verification, and Notes Edit/Preview. They use the established 2px Accent underline and native spring motion unless reduced motion is requested.
- **Diffs:** Diff editors use the toolkit's Diff language (`Language="Diff"`). Added lines take Success and removed lines take Danger, each over a full-width 10% tint of its colour; hunk headers take Link and file headers the Syntax Comment colour. Colours come from the theme's existing roles; a theme overrides them with `Inserted`, `Deleted` and `Hunk` in `<Syntax>` only when a role falls under 4.5:1 on its tint (Wormhole Light sets `Inserted`). When an editor shows an error instead of a diff, the language is switched off so the message is not painted as a change.
- **Missing prerequisite (Compare, Worktrees without Git):** the destination keeps the standard header; the working interface is replaced by the centred empty state described below, whose Primary button takes first focus; after a failure the error sits 8 below the button in Danger at 12px. No disabled controls are shown and the status bar does not repeat the explanation. **Empty states, one rule:** an empty state that fills a destination or pane is centred in the free area: a 15px title, at most two muted 12px helper sentences capped at 480px and centred, 4px text gaps, and at most one action 12 below, Primary only when it is the single way forward; a simple pane placeholder (a Compare answer pane) is one centred muted line. Inputs that stay usable when empty (the Worktrees task field, Compare's task editor) stay in place with the explanation centred below them. Empty states in small lists and inspectors stay top-aligned, muted, without a title, in one sentence. The empty chat leads with the current world's planet alone, 56px (`ThemeGallery::paint_planet_only`: no sky, stars or halo, which belong to the small cards of the world gallery).
- **Canvases:** the step graph and the Memory Universe derive ground, card and border from theme roles at paint time (`canvas_palette` in `src/memory.cpp`): a slight accent tint, the ground barely darkened on light themes and clearly below the surrounding surface on Glass, as editors are.
- **Family surfaces:** in dark and Glass files the surface roles of Earth, Miller, Mann, Edmunds and Gargantua carry the family hue at roughly twice their former chroma with lightness unchanged; text, accent and status colours are untouched. Wormhole is the neutral graphite family. Mann's surfaces sit about 24 degrees bluer than its accent so it does not read as Miller's teal.
- **Alerts log:** the event list, then the selected event's detail, then the actions at the bottom: Clear on the left and Open on the right, Open taking Primary only while the selected event has a destination.
- **Keyboard-scrolled panes** keep their text at least 4px inside the radius-10 focus ring. Window buttons show a tooltip under the pointer on hover and under the button on keyboard focus.
- **Navigation search:** A field shown only for Recent chats, with a 14px search glyph at 60% inside its start (the text begins after it: Raven's `Rtext_input_set_leading_inset`); Agents and Notes carry their own search inside their views. Changes rebuild those lists while preserving their original item-to-model mapping. Empty searches restore all entries; Files and task-only canvases do not show an ineffective search field.
- **Lists:** Threads, Agents, Knowledge Records, and Wiki navigation ListViews are borderless (`Metric.BorderWidth="0"`) with no list fill (`nav-list` style: the panel colour at zero opacity, so unfocused selections keep the theme hue) and 36px rows. One heading row names the current list (Recent chats or Agent definitions; the note list sits in the Notes tab of Knowledge with its own search) with its actions, above the search field. Chat rows show a short title followed by `running`, `failed`, or the age of the last real change (`now`, `5m`, `3h`, `2d`). Selected and hovered rows use the same radius with a 4px horizontal and 2px vertical inset; themed fill and keyboard behavior remain intact. Selecting a thread restores its transcript and session; activating an agent opens its definition; selecting a note opens it in the Notes tab of Knowledge; a focused chat row shows its dots and answers the Menu key, Shift+F10 and F2; the file tree opens text in Editor.
- **Conversation threads:** New chat in the header or `Ctrl+N` saves the current conversation and opens an empty one without creating an empty history entry. `.stellar/threads.json` atomically stores titles, messages, harness, transcript, session ID, recency, and archive state. The open chat row has a quiet RowHovered fill with no outline, so the destination above keeps the rail's one strong selection. The Recent chats header provides a flat Archived/Active view toggle and a 17px archive icon for the selected row; archiving the current thread opens a fresh composer, while restoring returns its complete history to the active list. Startup restores the latest active thread; active runs must finish before creating, switching, archiving, or restoring threads.
- **Settings and workspace profile:** The bottom Settings destination or `Ctrl+,` opens Settings and `Esc` returns to the previous workspace. Appearance and Agent Workspace remain visible; Keyboard & Shortcuts uses a collapsed expander so advanced preferences do not dominate the surface. The page is one centred column, 680 to 760px wide, so each control sits beside its label instead of at the far edge of the window. Groups are borderless (`BorderWidth="0"`) with 10px rounded geometry (`CornerRadius="10"`), concise copy, and a Done action. `.stellar/profile.json` format 2 atomically persists zoom, theme, harness, run mode, per-harness model/effort, sidebars, vector recall, watch checks, opening-sound preference, and shortcuts. Legacy profiles migrate with the right inspector folded once, then retain the new preference.

### Opening Splash
- **Composition:** A borderless near-black scene opens the application with Dylan Thomas's complete six-stanza `Do not go gentle into that good night`. The 19-line poem sits left in self-hosted Space Grotesk Light at 1.26 line height, with the opening `gentle` in Space Grotesk Regular and warm gold, while the real procedural Gargantua shader emerges on the right above a restrained deterministic star field. Portrait layouts move the black hole below the complete text rather than compressing or overlapping it. The fonts ship locally with their OFL license; there is no external imagery, network request, card, panel, or fictitious loading indicator.
- **Original score:** The locally generated instrumental `Do Not Go Gentle` uses sparse piano, organ, atmospheric pads, and strings without sampling or naming an existing artist or composition. Its prompt, fixed seed, model, and CC-BY-NC-4.0 weight-license provenance ship beside the WAV. SDL2 plays the 32 kHz stereo asset directly at a restrained gain with a 2.8-second fade-in and 0.65-second fade-out; no media subprocess, network service, or AI runtime ships with Stellar. A bottom-left speaker control with an authored matching-stroke icon toggles sound, persists the workspace preference, and supports keyboard activation without dismissing the opening. Missing audio disables the control and reports that the score is unavailable.
- **Sequence and control:** The stanzas reveal in reading order over approximately six seconds, followed by the attribution, and the complete poem remains until the reader explicitly leaves. A native Skip button stays anchored at the bottom-right with initial keyboard focus; click, Enter, Space, or Escape also dismisses the opening, and `--prompt` bypasses both the opening and its score so automated runs are never delayed. Reduced motion presents the complete settled composition without shader or spatial animation and still waits for Skip. Once the attribution settles, the shared scheduler stops all opening redraws and waits without GPU animation; dismissing fades the score and restores composer focus.

### Icon language: Orbital line
- **Own icons, one family.** Stellar draws its own icons: no icon library, and no shape copied from a film, ship or logo. Each one is a small piece of a solar system: a 24 grid, a 1.8 round stroke, orbits tilted 20°, one solid body, and gaps wherever an orbit passes behind something. It's the same idea as the app icon.
- **Three groups.** Places and identity (sidebar destinations, header actions, crew, Recall) get the full treatment. Actions (copy, send, stop, search…) keep plain shapes in the same stroke with at most one solid detail. Small signs (close, check, chevron…) stay as they are.
- **Readable at 16px.** Every icon is checked at 16px before it ships. An oval with a dot in its middle (an eye), crossed orbits (mush), a partial circle with a tail (a question mark) and concentric arcs (broadcast) are the shapes to avoid.
- **Agent kinds:** each `category:` (Build, Data, Design, Operations, Quality, Research, Security, Workflow, Writing) has one sign, and a lead agent reuses Team. The signs appear only where an agent is chosen: once per category heading in the marketplace (12px), before each row of the definitions list and the composer's agent picker (14px at 75% opacity, room kept on every row so names line up), and before the category in the marketplace detail. Transcript labels, Work activity and the header keep their words.
- **How to add one:** `ui/icons/README.md` has the rules, the meaning of every icon in the set, and the steps (`ui/icons/render.sh --preview NAME` renders the PNG and the 16px check).

### Compare
- **One brief card,** built like the chat composer: the task, then one row with A ⌄ vs B ⌄, the repository, the live footer message (ellipsized at the right) and Compare (Stop both while it runs).
- **Before a run,** three step cards (One brief, Two worktrees, Keep one, signs in the accent) stand where the empty panes were.
- **The task, pinned.** While a comparison is open, the brief gives way to one bar above the lanes: the task (ellipsized, full text in the tooltip), the repository and start time, and Stop both while it runs or New comparison once it is done, which brings back the brief, the plan and the list of earlier comparisons (the newest six; a click opens one).
- **Lane chatter.** A working side shows its own mission chatter line under its header (a verb true to its latest step, the clock, the action); a finished one shows "● Landed in 4s" in Success, a stopped one "● Aborted".
- **Lanes.** Each side is one card: a header with its letter on a Selection-filled badge in the accent, the agent and its figures, the state, and an Answer | Diff segmented switch; the answer or diff fills the body; Review in Worktrees and Keep (Primary) sit at its foot once there is something to decide. Discard both stays under the lanes.

### Harness marks
- The Claude and Kimi marks (`ui/icons/third-party`, the products' own published files, unmodified and in their own colours) lead the composer's run setup chip and the Harness pickers of Run setup and Settings, at 14px before the name. They only name the tool; nowhere else.

### Fonts
- **Interface font,** Figtree by default (Inter, Geist, IBM Plex Sans or Raven's Roboto in Settings › Appearance), and **code font**, Roboto Mono by default (JetBrains Mono, Geist Mono, IBM Plex Mono): saved in the workspace profile. The shipped families live in `ui/fonts` as static Regular and Bold files cut from Google Fonts' variable fonts, each under the SIL Open Font License (`ui/fonts/licenses`). Raven's Roboto stands behind each for characters a family lacks. Both change live: the interface font is the theme's (set again after every theme switch), the code font is Raven's monospace (`Rfont_set_monospace`), which re-dresses everything that wore the previous one.

### Scrollbars
- **Only while scrolling.** Every scrollbar is an overlay (Raven's `Rset_overlay_scrollbars`): a thin capsule over the content that appears while the content moves or the pointer is on it, and fades out 0.8s after. Scroll boxes reserve no room for it, so text never re-wraps when it comes and goes.

### Activity panel
- **One order, three questions.** Top to bottom: what needs me ("Ready for you": Code changes and Knowledge as action rows, each with its sign in the accent, a one-line count and the panel's only Primary Review button; the curator's summary is cut to 180 characters with "Read the whole summary"), who is working ("Crew": the lead and each delegated agent as a row with its kind sign and state), and what the run cost (the receipt, label and right-aligned monospace value, titled "This run" while it works and "Last run" after).
- **Now.** While a run works, a card repeats the mission chatter verb and pulsar with the literal current action.
- **Idle.** With nothing running and nothing waiting, the panel says "Quiet orbit" in one sentence over the last run's figures.
- **Header.** Live and Alerts are one segmented switch (the open one is a Default button inside a 1px border); Close is a 14px × icon. A workflow step hides the switch.

### Mission chatter
- **The live line.** While the lead works, one line stays last in the transcript: the Activity pulsar in the accent (its jets blink on the run timer, four wakeups a second; reduced motion stills them), a verb in the accent, then muted figures in monospace: the mission clock `T+00:22`, `↓ ≈1.1k tokens` estimated from the streamed text (a quarter of its characters, marked ≈), and the literal current action. It goes when the run finishes; the answer and its figures line take its place.
- **True before funny.** The verb comes from the kind of the current step (`src/chatter.cpp`): thinking, reading, searching, editing, running a command, delegating, writing the answer. A new kind picks a word of its own at once; the same kind keeps its word 8 seconds, never repeats it twice in a row, and past two minutes a long-haul verb slips in now and then. While thinking, the theme's world lends a word of its own now and then (Miller "Riding the swell", Mann "Thawing the instruments"). The words are written for Stellar; none is a film line.
- **Optional reviews stay quiet.** Review knowledge and Review changes in a turn's footer are flat 12px items at the figures' 72% opacity, led by their 13px sign (Knowledge, Review or Worktrees), 28px high like the footer's icons: an offer, not a call to action. Review knowledge sits only under the chat whose run proposed it, never under whichever chat is on screen.
- **A finished turn folds how it was done under the answer.** Work activity (its steps move there from above the answer when the run closes) and the Crew log are toggles on one quiet row at 72% opacity, each a 12px chevron and a 13px title; one drawer opens at a time under the row, and the open toggle shows at full opacity with a down chevron. A failed run keeps its Work activity where it was, above the error.
- **Off switch.** Settings › Mission chatter (saved in the workspace profile). Off shows "Working…" with the same figures and a still pulsar. While the line shows, the Work activity title reads only "Working · N steps".

### Application Icon
- **Orbit identity:** The app icon is a solid planet wrapped by one tilted orbit, off-white on a rounded near-black tile. The orbit passes behind the planet on top and cuts a dark margin through it below, and its stroke thickens at small sizes so it survives at 16 pixels. `python3 packaging/make_icon.py` redraws every size and the embedded window icon.
- **Desktop integration:** The generated icon provides PNG sizes from 16 through 512 pixels and the embedded 64px window icon. `StartupWMClass=raven` associates running windows with the Stellar desktop entry.

### Visual World Selector
- **Current-theme button:** A compact 210px native button contains a 26×26px shader-rendered planet artwork and the current theme name. Clicking it or pressing `Ctrl+Shift+T` opens the world gallery. Settings uses that same gallery.
- **Immersive carousel:** `Choose your world` fills the window with a quiet workspace-colored backdrop. One large rectangular central preview carries a thin accent outline while the previous and next worlds remain visible as smaller, dimmed rectangular side previews. Horizontal translation, scale, and opacity create depth without skewing the cards or their content. Every card is a high-fidelity Stellar mockup with readable navigation, conversations, transcript copy, a Memory Universe scene, Activity status, composer, and status bar, using the candidate's actual XML palette, including inherited Glass colors and native frosted material. The planet remains a small identity cue in one workspace area rather than replacing the interface preview. Earth, Miller, Mann, Edmunds, and Gargantua form a wraparound deck inspired by Omarchy's focused theme-switching experience. Above 150% interface zoom, outer padding and the preview minimum contract so all controls remain reachable through 200% zoom.
- **Living worlds and motion:** A native Vulkan fragment shader evaluates every planet at display resolution, avoiding pixelated texture scaling and per-frame CPU generation. Each world has a distinct animated phenomenon rather than rotation alone: Earth advects independent cloud systems with shadows, atmospheric breathing, and a satellite; Miller combines a traveling large swell with smaller ripples and evolving foam; Mann drifts snow clouds beneath animated polar aurora and carries a satellite; Edmunds moves dust storms and atmospheric haze with a satellite. Spherical lighting, terminators, specular glints, and atmospheric rims provide volume. Gargantua is a transparent procedural 3D black hole rendered at display resolution: bent light rays integrate a turbulent accretion volume around a dark event horizon, with Doppler-brightened emission, lensed disk structure, a subtle photon glow, and slow camera drift. It uses no photographic texture or rectangular overlay. Navigation interpolates the deck with an exponential ease-out at a 30 FPS application cap; reduced motion snaps directly to the selected world and freezes shader time and satellites. The status-bar planet remains static so the working interface does not redraw continuously. Pointer movement only updates hover, never navigation; side clicks require a tracked press and a laid-out card.
- **Input, comparison, and state:** Left/Right arrows, Previous/Next, or clicking a side preview changes the family; Up/Down arrows or the explicit Dark, Light, and Glass buttons change its finish. Wheel navigation accepts any nonzero vertical delta but enforces a 300 ms cooldown and consumes the event, preventing trackpad or wheel bursts from cascading through themes. Auto-repeat is ignored so one key press advances one step. Every choice applies and persists immediately, updates the central family name, position, current-finish button, and current-theme artwork/name, and leaves the gallery open for comparison.
- **Choosing:** the world in front is already on (turning applies it); a click on the central preview, or Enter or Space on the carousel, chooses it: the gallery closes on it and the status says "Miller's Planet · Dark is your world". Only the side previews turn the deck (the central one never did more than that by mistake). The empty chat's planet follows the world.
- **Dismissal and focus:** Escape or Close dismisses the gallery and returns focus to the control that had it when the gallery opened (the current-theme button when that control is gone). Opening focuses the accessible carousel; changing themes alone does not dismiss it.

### Transcript Messages
- **User:** Compact right-aligned bubbles use the active theme's Control fill, a one-pixel Border outline, 12px corners, 11×14px padding, and a 680px maximum width. The YOU eyebrow is hidden.
- **Lead / status:** Plain lead-side messages use the Window background, no outline, square corners, and only 4px horizontal padding. A 10px Accent-colored role eyebrow remains visible. Consecutive lead messages share one eyebrow, and each lead answer ends with a small flat Copy action (shown once the answer has finished streaming) that copies its Markdown, since transcript text cannot be selected. Streaming lead text updates in place and the transcript follows the newest content.
- **Pending / reasoning:** Starting, connected and thinking are said by the composer's flight strip, not as transcript cards; only a failure to start is a message.
- **Work activity:** All tool calls and delegated work for one run share a single native Expander, collapsed by default. Its title shows the current action and short target while working, then a compact completion/failure summary. Expanded rows pair a consistent 16px authored action icon with a 12px action label, an 11px second-line path/command/query, and right-aligned running/done/failed/stopped text. Existing workspace files use Link-colored Markdown targets that open in Editor, with optional `path:line` cursor navigation; outside or missing paths never become file links. Kimi's late ACP `rawInput` updates the existing row rather than duplicating it. Raw tool output is never inserted into the main conversation; tool failures add a bounded detail inside the expandable region. A new run creates a new group without rewriting earlier history.
- **Coding contract:** Lead prompts require inspection, implementation, and relevant build/test verification for coding tasks rather than chat-only instructions. Final responses report the outcome, key changed files, and checks actually run without inventing edits or verification.
- **Arrival:** New entries use Raven's short native fade, subject to reduced motion. Do not add shadows or restore full-width card outlines.

### Endurance

Endurance puts up to four chats of a workspace on screen at once, so several agents can work in parallel and each stays readable. It opens from **Endurance** in the header (Ctrl+Alt+E) and closes from **Leave Endurance**; every chat keeps working either way. Endurance is a space of its own, apart from Chat: its chats live in its places and are listed only under its group in the sidebar, never in Recent chats; the chat you were in stays outside when you enter (an empty Endurance starts with a new chat, or with the empty chat you were in), and **Leave Endurance** brings you back to it (or to the newest chat outside Endurance). Dragging a chat from Recent chats into a place moves it into Endurance; closing its place gives it back to Recent chats. Inside Endurance, the header's New chat adds a place; **New** in the Recent chats heading (beside Archived) starts a chat outside it, leaving Endurance in one step, and an empty Recent chats says "No chats outside Endurance · New starts one".

- **Tiled places.** Like a terminal multiplexer, places tile the room and keep their air inside: 6px around and between them, 6px corners and 1px outlines; the conversation keeps 24px from the outline; the composer is the same floating card as in every other view (12 inside, 1px outline, 24px from the place's sides and 16px above its foot), on the live place and on the others alike, so focusing a place moves nothing. Leaving Endurance restores the floating composer.
- **A place's header** (36px, shared by the live place and its previews; the live place's band takes an 8% accent ground): the place's key in monospace on a 22px badge (Selection ground and accent key on the live place, Control ground otherwise), the chat's title, who it is with ("elentari · Kimi Code", muted, when the place holds one chat), its state in sentence case ("Running · 02:13" in the accent, "● Landed" in Success, "● Needs you" in Warning, "● Lost signal" in Danger, "New"), then Fill and Close. A line under the header keeps the conversation from scrolling beneath it.
- **Places.** A uniform grid gives the places equal room: one fills it, two or three sit side by side, four make two rows. The focused place holds the live chat (the ordinary transcript and composer) inside a 14px panel with an accent outline; the others show their whole conversation on the same panel with a Border outline, in the same message cards as the live chat, each run closed by a muted figures line, and a composer drawn to the real one's measures (placeholder line, then the agent and harness pickers, Recall and Send), so focusing a place moves nothing; a click on it makes the place live. Places are drawn with the live chat's own pieces (message cards, render_run_close for each run's close, the composer's editor, chips, Recall and Send), inert, so a place and the live chat look the same to the pixel. Each place keeps its reader's position and follows the end only while the reader is at the end. Focusing moves in steps so nothing is seen empty or scrolling: the place of the chat leaving is drawn over the live chat and shown once it sits right; the live chat, nearly transparent, moves under the place of the chat arriving and is rebuilt there at the same passage; then that place goes. Places that do not change are kept as they are, and a place that must be redrawn is replaced only once its new drawing sits right. Only the outline and the keyboard tell the focused place apart. A click anywhere in a preview, Alt+1–4, or a chat's row in the sidebar focuses it.
- **Header.** Each place starts with its key (monospace, muted), its chat's name, what the chat is doing in monospace (RUNNING with its clock in Accent, COMPLETE in Success, NEEDS YOU in Warning when the last answer ends with a question, FAILED in Danger, DONE · NEW for a run that finished unseen), Fill the screen with this chat, and Take it out of Endurance. The live chat's name is a button: a click or F2 renames it in place; Enter saves, Esc keeps the old name.
- **Stacks.** A place can hold several chats: they share it as flat tabs in its header, the shown one with a quiet fill; the others are a click away. Dropping a chat on a place stacks it there. A place's tab, like its row in the sidebar, can be dragged: onto another place it stacks there, onto the empty place it gets a place of its own, back onto its own place it is only shown. Right-click on either opens the chat's menu, headed by its whole name: Show here (when it is a tab away), Rename, Move to its own place and Unstack place N (when the place holds several chats; with four places in use the status says why nothing moved), Stack on place N for each other place, and Take out of Endurance. The live chat stays live through any of them.
- **Parallel runs.** Focusing a place moves the live run, if any, to the background and brings the chosen chat's run back with everything it did meanwhile, the same detach and attach as workspace tabs. A preview of a working chat follows its answer and steps each second.
- **From the sidebar.** A chat row can be dragged to the center: over a place it stacks there, over the empty place that appears while there is room it opens as a new place (with Endurance off, beside the open chat). Ctrl+click selects rows; a bar under the list offers Stack (into the focused place) and Open in Endurance (a place each). The row menu has Open in Endurance. With Endurance on, clicking a chat opens it in the focused place. Outside Endurance, opening another chat while one works sends the working one to the background instead of refusing.
- **Groups.** An Endurance group is a named set of places kept in `.stellar/encore.json`. The sidebar lists groups above Recent chats under an "Endurance" heading with New group: each row shows the grid glyph, name, a dot in the most urgent state of its chats (Warning or Danger before Accent) and its chat count. The group on screen is open beneath its row: each place's key, shown chat and state dot, with stacked chats under it as muted "↳" rows. Clicking a group shows it; its row menu renames or removes it.
- The live chat follows its end only while the reader is there: new text, steps and closes keep it at the end, but a reader who scrolled up stays where they are until they scroll back down. What the person sends always shows.
- In three or four places the turn footer moves its token counts into the figures' tooltip so the actions keep their room.

### Quiet transcript
- **Actions when wanted:** under older messages, Copy, Fork, Quote, Use again and Save stay out of sight (transparent, their room kept so nothing moves) until the pointer is over the message or its footer, or the keyboard reaches one of them. The latest exchange, your last message and its answer, keeps them visible. The thumbs and the figures line always show.
- **The run is said once:** the composer's flight strip says it, on one line: the crew's phrase in the accent ("Doing orbital mechanics…", "Working…" with mission chatter off) in place of a plain Working, led by the sign of the kind of work in the accent instead of the dot, each with its own rhythm on the quarter-second run timer: thinking blinks the Activity pulsar's jets, reading (`read`) scans slowly, searching (`search`) sweeps fast, editing (`edit`) taps, a command (`run`) flutters like a thruster, delegating (`delegate`) sends a double signal, writing (`write`) transmits in a ramp (still with reduced motion or chatter off); the Activity panel's Now card shows the same sign; then "· what it does now" muted (paths relative to the workspace), then the steps and the clock ("9 steps · 00:17"). The phrase and what it does now are both 13px in the interface face, so they share one baseline; only the steps and clock are monospace. The transcript keeps no chatter line and no Starting, Connected or Thinking card (they are the strip's action; only a failure to start is a message), and its step group only counts ("9 steps"); the tokens come down so far stay in Activity. The status bar no longer repeats that the harness is responding, that the session connected ("Lead agent running · …"), or which tool or delegated task is in progress: the strip says it. The header keeps its clock because it is the one seen from other views; the Activity panel, opened on purpose, keeps its own.
- **One placeholder grammar:** what to write, then what can go along: "Describe a task · @ files · paste an image" (with "/ skills" for Kimi Code), "Describe an interface · @ files · paste an image", "Refine the selection · @ files · paste an image".
- **Words are not figures:** in Activity's This run, the model, effort and mode are set in the interface face; monospace stays for durations, tokens and cost, which show "—" until the run reports them.

- **Who speaks:** an answer opens with its speaker's sign (the lead's kind icon, Team for an orchestrator, 14px, tinted at 70%) and its name in normal case at 13px ("Orchestrator", "Elentari"), muted: a byline, not a log tag. Failures keep their Danger heading ("RUN ERROR"). Endurance places use the same heading.
- **Figures when wanted:** an older answer keeps its time, steps and cost always visible; its token counts (in, out, cached) fade in with its actions. The two latest turns show everything.
- **Settled state stays home:** the header's READY or COMPLETE belongs to the chat and shows only in Chat, and so do the chat's title and its last clock; away from Chat the page names itself in its display title. RUNNING, a failure, a stop or a knowledge review shows from every view, with the chat's title and live clock.
- **Passing notes pass:** the status bar's notes clear 8 s after the window was active to see them; a failure (fail, error, could not, cannot, not found) stays until the next note. A note that leads somewhere is a link in the accent ("Knowledge review ready · open it" opens Review, Knowledge) and stays until clicked or replaced (`set_status(text, action)`).
- **One name per thing:** Endurance is the side-by-side chats; Missions never says it. A mission's header reads "Saved · mission-1.yaml", with the file's place (`endurance/…`) in its tooltip and in the YAML tab.

### Message rail and your messages
- **Message rail:** from three messages on, a column of ticks stands just left of the reading column (its 26px ticks end 8px before the text), at half strength until the pointer is on it or a tick has focus, vertically centred: one tick per message, longer for yours, shorter and dimmer for the lead's answers, 10px apart (closer in long chats, down to 3px, within 60% of the height), drawn in the text colour (70% for yours, 35% for answers) so they read on light grounds too. Hovering a tick shows an activity card beside it: who, "n of N" in monospace, then the first lines. A click scrolls to that message and stops following the end. Hidden in Endurance places.
- **Under your messages:** at the bubble's right edge, Copy, Fork a new chat from this turn, Quote in the composer and Use this prompt again (15px glyphs in 28px flat buttons, as under answers), then when it was sent: the time today, otherwise the date, the full date in its tooltip. Older chats saved before the time was kept show no date.
- **Quote:** Quote (under an answer or one of your messages) never pastes the text into the editor. It puts a cargo chip on Chat's composer, in the Tesseract frame chip's look: the quote glyph, who said it (the agent's name or You, muted), its first words (ending in "…" within the room the composer has, at most 560px; the whole text in the tooltip) and a small × to leave it out. One quote at a time; a new one replaces it, and opening another chat drops it. Your messages and the lead's answers are selectable text: with words selected in one, Quote takes just those words. Letting go of a selection raises a floating bar above where the pointer let go (below it at the top of the chat), an activity card holding three flat actions with their glyphs: **Copy**, **Quote** (into the composer) and **New chat from here** (a new chat, or a new place in Endurance, whose composer already quotes the words). It goes when the selection does. Code blocks in your messages and the lead's answers carry a **Copy** button in their top right corner while the pointer is over them (Raven's `Rlabel_set_code_copy`): a click copies the block's code without its fences and the button says ✓ Copied in Success for a moment. Inline code is copied by a click: under the pointer it takes an accent outline and the hand cursor, and a click copies its whole span with ✓ Copied floating over it. Only when the prompt is sent is the quote set before your words as a Markdown quote (at most 1200 characters), so your bubble shows it as a quote above what you wrote.
- **Agent reactions:** the lead may react to your message, as crew acknowledge a call: it opens its answer with a line `Reaction: <word>` (asked for in its prompt, beside `For the team:`), Stellar takes the line off the answer (it is never shown, even while streaming) and pins a signal on the top-left corner of your bubble, hanging 9px past it: a small 20px round badge on the Control ground with a 1px outline in the meaning's colour at 35%, a 2px halo in the window colour, and a 12px glyph (`ui/icons/reaction-*.svg`) tinted in that colour. Seven words, each with its own glyph: **Copy** (`copy`, understood, on it: a filled ring) and **Course set** (`course`, knows the plan: a trajectory) in the accent; **Long haul** (`haul`, a long task: crossed orbits) in Link; **Bright star** (`star`, a good idea: a four-point star) in Success; **Turbulence** (`turbulence`, delicate, going carefully: a broken wave) and **Need coordinates** (`coordinates`, it will ask: a reticle with a question) in Warning; **Course correction** (`correct`, it got something wrong and your message corrects it: a path that turns back) in Danger. It arrives with one pop; hovering it shows an activity card above it (beside it on the left at the top of the chat): the word in its colour, then who and what it means. Only the run's first answer can react, only to your last message; no line, no reaction. Saved with the message (`reaction` in threads.json) and shown in Endurance places, detached runs included. The transcript keeps 24px above its first message so a badge there is never cut.

### Narrow windows
- **Review:** a task's files at the left (type icon, +/− counts, a warning dot with the number of comments, an accent ✓ once every change is kept), the diff of one at the right (Raven's DiffView: split or unified, syntax colours, changed words marked, unchanged lines folded). Added and removed lines sit on a 12 % tint of the theme's own Success and Danger over the input ground, changed words on 34 % (`App::style_diff`). One floating bar, **Comment · Undo · Keep**, stands at the right end of the change under the pointer, or of the current one. Keep marks the change and moves to the next one still open, on through the files; Undo puts the old lines back at once, without a question, because the status line offers "put it back". Keys: J K Y U C Z. A click on a line number, or C, opens a comment under the line; comments show in place as notes and wait in a tray until **Send to the lead** writes them as one numbered request in the chat that did the task. A draft in that chat's composer is left as it was.
- **Watch:** the code of a run beside its chat (`src/ui/app_watch.cpp`), in an activity card that takes half the center. While the run works the strip offers **Watch · n** (n steps so far); opened once, the pane opens by itself the next time a run writes code, until it is closed during a run. Live: a pulsing accent dot, what the step did ("Edited session.cpp"), the file as a unified diff from the run's start, and the lines the step wrote glow in Success for 1.8 s (no glow under Reduce motion). The timeline is the crew's orbit line laid flat: a dot per step, travelled in the accent, the rest hollow; drag it, click it, or use the arrows, Home, End and Space. A finished run has **Play back** on its turn card. **Continue from here** puts the files back as they were after that step, as a task of its own that Review can undo, and opens the prompt with "I put the files back as they were after step 3 (…). From here: ". The chat's rail hides when the column has no margin for it.
- **Proof:** over a turn's changes, what its own builds and tests say: a chip each (28 high, 8px corners, the sign and a 12 % ground in Success or Danger), "Build passed", "42 tests passed", "1 of 8 tests failed", popping in one after the other as the run lands. The last run of each command counts, and totals beat an exit status a pipe has hidden. A failure on the latest turn carries **Fix it** (Primary), which sends the command and the end of its output to the lead; **See output** opens Review's Checks. Code that changed without any check says so quietly, once, with **Build and test it**.
- **Where code came from (Files):** lines a task wrote, and that still stand, carry a 3px bar at the inner edge of the line numbers: the accent for the newest task in the file, 38 % of it for earlier ones. The pointer over the numbers of a marked line raises a card after a moment: the request those lines answer, the chat and how long ago, **See the change** and **Open the chat**. In the tree, files of the newest task with changes still to be kept carry an accent dot, their folders a quieter one; keeping every change in Review puts it out.
- **Empty pages are scenes** (`src/ui/empty_signs.cpp`): each acts out what will happen there, on a 360×190 stage drawn up to 500×264 (44 % of its page's height at most, so the words always show), in two inks: the muted text for what exists, the accent for what is new. Review: a module docks and is inspected. Isolated tasks: a ship leaves the main line and its commits come home. Worktrees without Git: branches grow and bloom. Knowledge: a constellation that gathers into a globe, two strands, a star. A proposal: a comet circling that sky, reaching for its place. Notes: a comet writing. Compare: two ships racing round one star. Remote: a dish that follows a satellite and takes its signal. Files: sheets in orbit. Flights: a launch. Activity: a world and its moons. A new chat: the theme's own world turning, its moon passing before and behind. Behind them the sky drifts at three depths, and now and then a star falls. The pointer leans the view a little. Scenes start when their page opens, ease to rest 45 s after the pointer last moved or when the window is left, and hold one composed moment under Reduce motion. A new empty page gets a scene that says what it is for, never a generic loop.
- **Selected code (Files):** code selected in the file editor raises a floating bar in the chat selection bar's look, standing on the selection itself: above its first row, under its last when there is no room above, at the top of the editor when it fills the view. It scrolls with the code, waits for the mouse button (or a settled keyboard selection), and goes with the selection or Escape. **Mention**, **Explain** and **Fix** carry their words; after a rule, **Find in the workspace** (one-line selections only) and **Copy** are glyphs. The first three write in Chat's composer after the draft (`@session.cpp lines 13–14`, "Explain `normalized` on line 16 of …") and never send: Enter does. Unsaved edits are saved first, so the lines are the ones the agent reads. `Ctrl+L` with code selected is Mention. The find bar's own matches do not raise it.
- **Rows that fit:** Raven lays a box's children out at the size each asks for, so a row with more than its width would run under its neighbour. Rows that can be crowded name what they set aside, in order, and are measured each frame (`src/app_fit.cpp`); once the window is wider, everything comes back. The header's actions drop their words and keep their glyphs, then the chat's title goes. A composer's setup chip keeps its harness mark, then Recall goes. A flight strip drops the action, then the steps and clock, so the crew's phrase stays. A turn's footer drops the token figures, then the cost, then the time and steps. An Endurance place cuts its chats' names at its state (clipped) instead of writing over it. A place draws a chat exactly as the live chat does (the same 44px composer editor, the same room for the actions under your messages, and the live transcript no longer scrolled 12px when short), so focusing a place moves nothing. Two Endurance places lie along the long side of the room: side by side in a wide window, one above the other in a tall one (taller than 1.1× its width to stack, back below 0.9×, so a square room does not flip). Empty-state lines wrap.

### Composer
- **One composer everywhere:** Chat, Tesseract UI, Compare, the Missions launch, a mission step and Worktrees share one composer (`src/app_composer.cpp`), with four bands in this order. (1) The **flight strip**, only while something runs or waits: one line: a state dot (Accent working, Warning queued or docked, Success landed, Danger failed), the state, "· the live action" muted, the clock, and Cancel for a queued follow-up. It replaces Chat's queue bar and Tesseract's activity, queue and selection rows. (2) **Cargo**: pasted images, @ files and Tesseract's selected frame as small chips. (3) **The words**: the same 40–140px editor, Enter sends, Shift+Enter breaks the line, @ completes files. In Chat and Tesseract a file mention reads as a **chip in the text**: a round pill holding the file type's icon, its name and a ×, with room of its own around them (Raven's `Rtext_editor_add_chip`: the room is part of the line's measure, so the caret, clicks, selections and wrapping make way for it). The × takes the mention out with the space after it; it brightens on a round ground under the pointer. Once complete (chosen from the list, or the caret moves on) it shows the shortest end of its path that names that file alone (`@code-reviewer.md`, `@agents/code-reviewer.md` when two share the name); Backspace just after it or Delete just before it takes it whole. The agent always reads mentions in full (`ComposerIndex::expand_mentions` on send), and a short mention left in a draft still resolves after a restart. The files themselves are no longer repeated under the text: the cargo band keeps the token estimate, the files in its tooltip. (4) **Chips** that read as a sentence (who · how · where), then Recall and the round button at the far end. The round button is the only control that changes: Send, Queue, Stop, Launch. Chips that stand for a list (Compare's A and B and repository, the mission, a step's agent and harness, a worktree's repository) keep that list hidden as their data and open the **chip picker**, a panel in the agent picker's look; a panel opens above the composer, or just below it when the composer sits near the top of its view. A mission step's composer is a draft: no round button, it saves as you type.
- **Structure:** A centered 860px-maximum floating surface with a themed inset fill, stronger border, 14px corners, and 14px internal padding. Its wrapping editor starts at 48px, grows to 68px for two lines and 88px for three or more before scrolling, and uses transparent input, border, focus, and control-border colors, leaving no separate visible field boundary. The complete empty composer occupies 120px before attachments, queue, selection, or activity rows.
- **Controls:** The action row reads left to right as a sentence about the next run: the agent chip (name, text colour), the setup chip (muted summary such as `K3.1 Pro Highspeed · High` or `Claude Code`; mode appears only when it is Ask or Review), then, at the far end, the Recall history icon and Send. A chip is a flat 30px button whose label is followed by an 11px chevron at half opacity; `App::make_chip` builds both. The Tesseract composer keeps its setup icon: it is 380px wide. The composer's three pickers are one family of panels with the Recall look: the activity surface, 16px corners, the same shadow, fly-up entrance. They open just above the whole composer with an 8px gap (`App::place_composer_panel`), never over the prompt being written, and line up with the control that opened them: the agent picker and Run setup by their left edge, Recall by its right edge. A second press on that control, a press anywhere else, or Escape closes any of them, and the focus returns to where it was. The agent picker (300px) lists one 36px row per agent, orchestrators first, then a separator and a muted Manage agents…; the agent in use is filled quietly like the open chat in the sidebar, arrow keys move between rows and Enter picks. The setup chip or `Ctrl+Shift+E` opens the 320px Run setup panel with four labeled rows in dependency order: Harness, Model, Effort, and Mode. Model and effort persist independently for Claude and Kimi, and changes are refused during runs. The agent picker notes an orchestrator with a dim right-aligned "Leads a team", never inside the name. Tab wraps inside it and closing returns focus to the control that had it.
- **Steer:** while the agent works, Enter steers it: the message goes in now and shows in the chat where it was sent. Claude Code (launched with `--input-format stream-json`, its input left open for the run) reads it as soon as the step in flight finishes and answers it in the same turn; Kimi and Copilot (ACP) have the prompt in flight cancelled (`session/cancel`) and take the message as the next prompt of the same session, with the run so far in their context, and what the agent had written before stays as its answer above the message. Alt+Enter queues the message for after the run instead (one at a time, as before); images and Tesseract refinements always queue. During a knowledge review alone, Enter lets the review go and sends at once. The placeholder says it: "Steer the run · Enter sends it now · Alt+Enter queues it".
- **Drafts:** what is written in Chat's composer belongs to its chat in its workspace: opening another chat, a new one, another workspace tab or another Endurance place puts it aside, and it comes back with its chat (an Endurance place shows its chat's draft in its composer). A chat that has just been given its id keeps what is being written.
- **Behavior:** `Ctrl+L` focuses the composer. Tab and Shift+Tab move focus out of the composer (Tab still accepts an open completion). `Enter` sends or queues from either composer, `Shift+Enter` inserts a newline, and completion popups retain Enter-to-accept. `Ctrl+Enter` remains available as the global Send shortcut. Empty submissions keep focus and explain the issue in the status strip. Harness or mode selection starts a fresh session without deleting visible transcript content. Model and effort changes apply to the next run while preserving the resumable session. Build enables implementation, verification, checkpoints, and memory curation. Ask and Review use read-only instructions and harness restrictions, with no checkpoints, episodes, or wiki proposals. Slash commands require Build. `--mode build|ask|review` selects the same contract at launch. The placeholder advertises `@ files` for both harnesses and `/ skills` only when Kimi Code is selected; `@` file completion works with either harness. On macOS, Cmd works wherever Ctrl is shown, and editors follow macOS text navigation (Cmd+arrows for line and document ends, Option+arrows by word, Cmd+Delete to line start).
- **Queued follow-up:** During lead or knowledge work, the Send action becomes Queue a follow-up and one prompt appears in a 10px-rounded surface with a specific waiting state and Cancel. The state distinguishes active lead work, active knowledge review, lead failure, and a pending Wiki decision; a Review Wiki action appears when a proposal blocks progress. A second prompt cannot replace the first. The queued prompt starts only after successful work and knowledge review; pending proposals pause it until accepted or discarded. Stop cancels the queue, and lead failure leaves it paused. Header and Activity elapsed time continues throughout knowledge review.
- **Skills and commands:** With Kimi selected, `/` opens the native completion popup with common commands and indexed project/user Skills. The popup is set in the font of its editor (the composer's text face; monospace only in code editors); descriptions start in one column after the longest name and end in an ellipsis when they do not fit, never cut at the start. Each row leads with an icon: a skill whose name speaks of a brand takes that brand's tile, in its colour with its short mark (`aws-cdk`, `amazon-bedrock` → aws; GitHub, Docker, Terraform, Figma, Google, Azure, Slack, Notion, Stripe, Jira, docx/xlsx/pptx…; `ui/icons/br-*.svg`, matched on whole words of the name after its namespace), any other skill a violet spark (`skill.svg`), a command a slash (`command.svg`). `/skill:name` and the `/name` shorthand are supported, with descriptions beside filtered results. Slash input is delivered without the normal prompt prefix so Kimi executes it as a command.
- **Workspace files:** `@` filters indexed files relative to the workspace root and continues through nested directories such as `@src/`. Build output, VCS metadata, dependency directories, and symlinks are excluded. Enter, Tab, arrows, and mouse selection use native completion behavior; exact matches dismiss the popup. Popup opening is deferred one frame to avoid the editor's automatic post-change close. The `@` and `/` lists belong to the composer's family of pickers: they open just above the whole composer, 8px clear of it (`Rtext_editor_set_completion_clear_of`), never over the prompt, with the same 16px corners (`Metric.PopupRadius` on the composer). A file suggestion names its folder on the right only when its own text does not already show it.
- **Resource delivery and context budget:** Mentions are validated against the workspace index. Valid mentions appear under the prompt as chips: the file name on a quiet 8px-rounded fill with a small close glyph (`icons/close`), the full path and its token estimate in the tooltip, and the approximate total in muted text at the far end. A chip's × takes that mention out of the prompt with one of the spaces around it; Clear appears only with two or more files and takes them all out. The row also appears for mentions restored with a draft once the file index is ready. Compact retains the original task and up to six recent messages for the next fresh session while preserving the complete visible thread. Text files up to 512 KiB are embedded as ACP `resource` content; other files use `resource_link`. Claude receives explicit workspace-file references instead. Files outside the workspace are never attached.
- **Recall:** A 17px history icon beside Send or `Ctrl+R` opens a 640px prompt library above the composer, its right edge on the Recall button, built like the command palette: the search field first (no title, no Close), a native recommendation list, then one line with the muted status on the left (count · Enter to reuse · Esc to close) and flat Pin/Unpin and Forget on the right. Forget is confirmed. A press outside closes it. Existing chat prompts seed the first library; successful launches update exact-text reuse counts. Pinned prompts rank first, then frequency and recency. Enter restores the exact prompt into the composer without submitting, and Escape returns focus to the control that had it; Tab wraps inside the overlay. The overlay narrows to 500px with a 170px list at high zoom. Data remains local in `.stellar/recall.json`; no model or network recommendation is implied.

### Command Palette and Global Search
- **Overlay:** A 640px rounded search overlay opens below the header with one input, a list of 46px rows sized to its results (up to 8 rows, 4 above 150% zoom, where it also narrows to 500px), and concise keyboard guidance. No mode has a title: the placeholder names what is being searched (commands, workspace files, workspace content). The first row is selected; Up and Down move the selection while focus stays in the input, Enter activates it, Tab wraps inside, and Escape returns focus to the control that had it.
- **Commands and files:** `Ctrl+Shift+P` filters application commands and Build/Ask/Review modes; `Ctrl+Shift+O` filters workspace-relative file paths case-insensitively; each row shows the file name with its folder muted underneath. Commands reuse the existing application actions rather than duplicating behavior.
- **Content results:** `Ctrl+Shift+F` searches text with a 250 ms debounce and returns up to 80 matches, each row naming `path:line` with the matching line muted underneath. Only indexed workspace text files up to 2 MiB are scanned; Stellar state, VCS metadata, build output, dependencies, binaries, and symlinks are excluded. Activation opens the exact source line in Editor.

### Run Controls
- **Current action and time:** Activity carries a readable action and elapsed duration alongside harness/session context. The header repeats compact elapsed time and conditionally shows Retry after lead failure; a second Retry sits under the error in the transcript until the next run starts, and the header state and the chat row's failed suffix use Danger. Retry reuses the last prompt and resumable session. Timer wakeups occur four times per second and only while the lead runs; text changes once per displayed second.
- **Run receipt:** Activity shows the receipt as aligned label and value rows: model, effort, mode, duration, input, output, cost. Claude's reported `total_cost_usd` appears with input tokens including cache creation/read and output tokens; Build runs aggregate the lead and knowledge curator reports into the same total and Alerts entry. No price is estimated locally. Kimi's undocumented per-run cost is labeled `not reported`. The identical receipt accompanies the run's Alerts entry for persistent history.
- **Run results and Alerts:** Lead completion and failure, verification failures, knowledge review readiness, mission applies, and autosave failures stay in the in-app Alerts history without creating desktop notifications. Autosave failures are throttled to one per minute, and Stop does not add an event. The newest 50 events persist in `.stellar/notifications.json` and appear newest-first in Alerts, with details and Open actions for the transcript, verification, proposal, mission, or editor. Run results do not alter transcript layout or steal focus.

### Isolated Worktrees
- **Workspace:** The Worktrees destination pairs a rounded tool header with compact task/repository controls, a 140px mission history, Refresh diff, Discard, and Apply actions, and a read-only full-diff editor. With no selected mission, creation controls and a concise empty/selection message remain while history, hunk, apply, and diff chrome collapses. While a task is active the header, not this page, shows ISOLATED TASK, the task name and the flat actions Review task and Return to workspace, disabled while a run is active. The command palette exposes the same destination. Inside a task the creation controls collapse; the task list is as tall as its rows, up to four; Open task sits beside Refresh diff for a task that is not the active one. The status strip never grows: multi-line messages are joined on one line.
- **Isolation:** Create and run is Build-only and starts the lead in a Git worktree under `.stellar/missions/`. Root and direct child repositories are supported. Shared agent/wiki context seeds the worktree but is excluded from patches; Stellar state and untracked binary artifacts never return. A task worktree resolves its profile to the parent workspace's `profile.json`, so nothing visual changes on entry and settings changed inside persist.
- **Review and apply:** Mission diffs include tracked and untracked text files and truncate only the 2 MiB display. Apply requires confirmation, uses the complete patch plus `git apply --check`, and creates no commit or merge. A hunk selector applies individual changes while full Apply completes the remaining review. Applied hunk IDs persist and disappear from subsequent selections. Conflicts stop before writing, applied state persists, and a second full apply is blocked. Return preserves isolation; Discard permanently removes the worktree and unapplied changes only after a destructive confirmation.

### Activity and Live Map
- **Activity card:** A 14px-rounded surface with the same stronger one-pixel border as tool headers shows Orchestrator, lead Ready/Running/Stopped/Complete/Error state, harness context, and current action. Lineage and live-map controls stay collapsed until delegated work exists.
- **Real subagent rows:** Native subagent events add a 7px accent status marker, wrapped task title, agent name, and readable running/complete/failed/stopped state. The summary reports running count or total subagents. A single empty message explains that delegated work appears here. Demo content is explicitly labeled as demonstration data.
- **Central mission control:** Endurance → Live keeps a full-height read-only NodeGraph below a compact tool header with live state and Fit graph. Once subagents exist, Activity's `Open mission control` action opens and frames this canvas; the right panel never duplicates the graph.
- **Graph anatomy:** An accent Orchestrator lead delegates through curved wires to accent subagent nodes. Nodes and badges carry run/write/done/! plus running/complete/failed text. Flow is visible only during execution. Frame-all runs after graph changes and through Fit; the graph is not an editing canvas.
- **Motion:** Native springs control graph entrance, badges, selection, and hover; a running halo breathes only while active. Textual state parity remains equivalent for every animated signal.

### Endurance Orchestration
- **Workflow header:** A compact tool header pairs the workflow name and relative saved path with workflow selection, New, Duplicate, task input, Schedule, Validate, and Run workflow. Controls use the existing 8px button geometry and theme palette. No decorative orchestration banner, hero metric, or separate card system is introduced.
- **Editable canvas:** Agent and approval nodes expose named dependency pins, agent/mode context, and textual status. Selection opens the compact Step inspector with ID, agent, harness, mode, isolation, dependencies, prompt, timeout, and retries. Move/connect/delete operations update the same strict YAML model; invalid cycles and parallel Build connections are rejected before insertion. The canvas becomes read-only during execution and flow appears only on active steps.
- **Naming:** the feature is **Missions** (it was Workflows). A mission is the reusable plan; launching it makes a **flight** (the Flights tab lists them; a flight lands, docks at a gate, or loses signal). Its canvas is the **Flight plan**. A chat's agent graph is the **Crew map**, and work the lead hands to another agent is a **delegated task**, so "mission" means one thing. "Mission chatter" and the mission clock keep their names. Files stay in `endurance/*.yaml`.
- **Flight plan:** the Missions canvas draws a mission as its trajectory, not boxes and wires. A step is a waypoint: a 22px-radius ring with the agent's sign inside and, under it, the step's name, who flies it and its state in plain words. Ahead: dashed ring, dim. Running: accent ring, a moon going round it and a faint orbit breathing, `Running · 00:31`. Landed: filled ring, `Landed · 00:42`. A gate the flight is docked at: a split docking ring in the warning colour, `● Docking · needs you`. Failed: a broken ring in the danger colour, `Lost signal`. Approval steps keep the split ring before a run. A leg (dependency) is dashed until its first end has landed, then solid accent; pulses run along the leg into the step in flight. Stars replace the grid and move with the canvas. Under the canvas, while the workflow on screen has a run: the mission clock (each step's time as a bar: landed, in flight and docked filled; ahead outlined) and the chatter line (`Holding orbit at approval · approve it to continue the flight`). The header shows `T+mm:ss`. Selecting a gate the flight is docked at opens a docking card at the top of the step drawer: what was carried in, `Approve · continue the flight`, `Send back`. Starting a run stays on the flight plan; Runs keeps the log. Built on Raven's NodeGraph additions in our fork: waypoint nodes, dashed, flowing and coloured links, a starfield.
- **Flight log and cargo:** a flight records a log: launch, each step's take-off, every tool call (`Read notes.txt`, `Bash Build the app…`), landings with words and tokens, dockings, your approvals, lost signal, the end. It is saved with the flight (`run.json`, newest 600 lines). Under the flight plan, while the mission on screen has a flight, the **flight log** shows it live (monospace: T+ time, step, what happened; landings in the accent, dockings in the warning colour, lost signal in the danger colour, the newest line of a live flight in the text colour), with a chip per step (All first), a line count and Hide; picking a waypoint filters it to that step, and it follows the newest line. Each waypoint carries a **cargo chip** once it has something: `report`, `findings`, `3 files`, `2 edits so far` (outlined while in flight, filled once landed). **Flights** is the cargo hold: the history lists `Flight 1474 · landed · 00:30`; a flight's header gives waypoints landed, time and fuel (tokens, cost); its cards, two to a row, are each step's cargo: REPORT (ask), FINDINGS (review), CHANGES (build: the files its checkpoint changed, Review changes), GATE (cleared by you), MEMORY (the knowledge it staged, Review knowledge), or why a step did not land (LOST SIGNAL, HELD BACK, DOCKED). Long answers open whole and fold. The full flight log sits under the cards. Missions has no Live tab: the flight plan is the live view, and the chat's **Crew map** is a page of its own (Open the crew map, in Activity).
- **Positions:** the flight plan keeps each step's saved position at every width (a vertical reflow bent the legs back on themselves); a narrow canvas is framed by Fit, down to 45% zoom. Editing a step (its agent, mode, prompt) rebuilds the graph in place: the view, and the selected step, stay. Only opening another workflow, or Auto layout, frames it anew. Fit uses actual node bounds and the current viewport rather than forcing a fixed zoom. Opening the step inspector (or any change of the canvas width) never re-frames the graph: its left edge holds and the drawer covers the right; a clicked step left under it glides out just enough to be seen (220ms, ease-out; at once with reduced motion). Fit stays a button.
- **YAML:** A line-numbered editor shares the workflow model with the canvas. Valid input applies and atomically saves; invalid input identifies the problem and preserves the last valid canvas. `Ctrl+S` validates immediately, while ordinary edits validate after 900 ms without stealing focus or rewriting on every keystroke.
- **Runs:** History and the selected immutable run snapshot expose textual queued/running/waiting/succeeded/failed/stopped/blocked states, attempts, outputs, errors, and checkpoints. Stop/Resume and Continue/Reject appear only in valid states. Below 650px, the history rail becomes a run selector so output and approval actions keep their full width. Alerts entries deep-link to the corresponding run.
- **Schedule:** An inline editor controls schedule enablement, hourly/daily/weekday/Monday/custom cron, time, local/UTC timezone, overlap, and missed-run policy. Save updates the YAML trigger and persistent next-run state. The interface never implies concurrent instances of the same workflow by default and offers one queued run only when explicitly selected.
- **Execution and recovery:** Runs use real harness processes, bounded outputs, immutable snapshots, serialized Build steps, read-only concurrency, approval persistence, retry budgets, and checkpoint provenance. Shutdown marks interrupted steps stopped and offers Resume. Successful workflows create one human-reviewed memory proposal. Motion is limited to active execution and stops for reduced motion or hidden views.

### Tesseract Agent Canvas
- **Composition:** Tesseract UI keeps the standard header (title, frame count 4 below) over one full-width native canvas with a quiet dotted field, no tool rail, no layer list, no inspector, and no empty cards. The header's toolbar holds a Settings-style zoom stepper (the value resets to 100%), Fit and Export as ordinary buttons on the 8px gap; the prompt panel (see below) is the only composer. Like Agent, it uses an 88px transparent writing area above a 34px action row with only the setup icon on the left and the circular Send icon on the right, all inside one outer border. Recall stays exclusive to Agent and its shortcut never leaves Tesseract. The empty state explains the single prompt → watch → select → refine loop in three short lines. A submitted Tesseract run adds a 60px live-activity region inside that same composer rather than opening a transcript or another panel: state and elapsed time share the first line, the real current/latest action follows, and the submitted prompt remains visible in one bounded line with its full text in a tooltip. Ready documents report their live frame count; error and stopped states remain visible instead of flashing away.
- **Empty state:** A central native four-dimensional hypercube gives Tesseract its own identity before the first run, distinct from Memory's black hole. Sixteen vertices and 32 edges rotate through the xw, yw, zw, and xy planes before 4D→3D→2D perspective projection; depth controls edge weight, color, and opacity above deterministic stars. The title and two concise instructions sit beneath it, and the prompt panel sits centred 24px under them at 560px. The scene uses no raster assets or external dependencies, advances at most 30 FPS only while empty and visible, and becomes a static complete composition under reduced motion.
- **Generated content:** The agent writes `.stellar/tesseract.json`; Raven draws frame, text, and rect nodes directly with native rectangles, outlines, and Roboto text. Document fills, strokes, variables, and typography stay independent of the application theme, while the field, captions, hover, selection, and error states derive from the active planet palette: ground, dots and top rule come from the shared canvas palette, and frame names are held at 4.5:1 on it. Horizontal/vertical layouts, fit/fill sizing, padding, gaps, and alignment carry the UI without a browser or embedded web runtime.
- **Live agent loop:** Build prompts include the complete JSON contract and a small typed example. The agent may read the current document first, then must write a complete first version before unrelated workspace, wiki, or source exploration so visible progress is not held hostage to reconnaissance. The tab polls only while visible, applies valid changes every 350 ms, and preserves the last valid scene with a readable error when the document is incomplete or invalid. Unambiguous omitted types are inferred for agent tolerance; unknown types still fail. A queued refinement shows its pending text and Cancel inside Tesseract, and palette/Run setup overlays restore focus to the composer that opened them. Late harness details update both the Work row and the current action, including Tesseract's inline activity. No MCP, manual drawing, browser node, slide system, or code-generation side effect is introduced.
- **Selection and direct editing:** Clicking a root frame adds a thin Accent outline and one compact selection row with the element name and Clear; the full ID and manipulation hints remain in its tooltip. Ctrl+click selects the deepest node, Enter selects a container's first child, Shift+Enter selects its parent, and double-click or Enter on text opens a native inline editor where Enter saves and Escape cancels. Dragging moves any node with pixel snapping; the bottom-right handle resizes it. Nested dragged nodes gain absolute x/y coordinates within their parent while remaining siblings stay in automatic layout. Every commit writes the same JSON document and preserves unrelated properties. Selection context is captured when a prompt is sent, so queues and retries cannot retarget another element after the user changes selection. Escape or Clear removes the target. There is no properties inspector, layer panel, or drawing toolbar; selection adds 26px and queue adds 38px only while present.
- **Navigation:** Drag on empty canvas pans, a trackpad swipe pans and pinch zooms, the wheel zooms at the pointer, arrows pan when nothing is selected, plus/minus zoom, and 0 or Fit frames all roots using the settled viewport.
- **Prompt panel:** Once the canvas has content, the Tesseract prompt is a 380px floating panel in the bottom-right corner (16px from the edges) that grows upward with its content: the selection row, attachments, then the prompt. Fit frames the design in the space to its left (412px reserved on canvases wider than 900px).
- **Selecting:** As in design tools, a click selects the root frame's direct child under the pointer, a click on another element at that level moves the selection there, a double-click goes one level in (and edits text), empty space in a root frame or its name selects the frame, and Ctrl/Cmd+click picks the deepest element. Hover previews what a click would select.
- **Direct manipulation:** The selection is a 1.5px Accent hairline on the element's exact bounds with 8px white square handles on its corners (on its left and right sides for text) and its size (W × H) in an Accent pill underneath. Any side or corner resizes within 6px of it, with the matching resize cursor: the opposite side stays put, Shift keeps the proportions on a corner, Alt resizes around the center, and text only resizes sideways, switching to fixed-width wrapping. Root frames snap their edges and centers to the other frames within 6px, with blue guides; Ctrl/Cmd while dragging turns snapping off. A child of an automatic layout is reordered rather than placed: a ghost follows the pointer and an Accent line shows where it lands, and the arrows along the layout's axis move it one place. Free elements nudge 1px with the arrows (10px with Shift). Ctrl/Cmd+D duplicates with fresh ids, Delete removes, Escape cancels a drag in progress, and every edit is one Ctrl/Cmd+Z step.

### Interface sounds
Settings › Appearance › **Sound on landing**, off by default: when a run lands while Stellar is behind other windows, a soft rising bell (E5 to B5, 1.3 s); when it fails, a low bell with its minor third (G3, 1.5 s). Nothing plays while the window is in front, where the landing moment already says it. The cues are synthesized sine bells with a short room (`ui/audio/landing.wav`, `failure.wav`, provenance in `ui/audio/cues.json`), played whole through SDL's audio queue (`src/ui/cue_audio.cpp`); turning the switch on plays the landing bell once as a preview.

### Brand details
- **The mark** (`ui/icons/mark.svg`): a four-point star crossed by a tilted orbit whose far half is dimmer, drawn in the icons' orbital line. It stands at 16px in the text colour before "STELLAR" in the header.
- **This run** shows a row once it has a value: input, output and cost appear when the harness reports them, never as a column of dashes. The model row carries its harness's mark.
- **The workspace's constellation:** once records are accepted, the Knowledge header shows one star per record (up to 24) joined faintly left to right, the newest in the accent; a new record adds a star and never moves the others (`paint_knowledge_sky`).
- **The status bar's planet** turns while its button is pointed at and rests where it stopped; the world gallery opens by growing out of that planet (a Zoom whose origin is the planet's place, Raven's `Rwidget_set_transition_origin`).

### Command palette, keycaps and tooltips
- **Commands** lead with their orbital icon (16px, in the text colour at 75%), the way files lead with their tile. With nothing typed they sit under group headings in this order: Chat, Run, Go to, Create, View, Workspace, Remote; a search lists the matches alone, icons kept.
- **Keycaps:** a shortcut is shown as keys, not as monospace text: one small chip per key (control fill, a 1px separator-coloured border, 4px corners, 11px muted text), `controls::keycaps`. The palette uses them for every command that has one, and Settings › Keyboard & shortcuts shows the custom shortcut and the whole default reference as keycaps (a note takes the keys' place while a new shortcut is pressed or refused). A sequence reads "Esc then Tab" and alternatives "Left or Right", the joining word small and muted between the keys.
- **Tooltips** take each theme's popup fill and text colour (`Tooltip`, `TooltipText`), the same card as menus and the rail preview. A control with a shortcut shows it on the tooltip's right as keycaps ("Start a new conversation  `Ctrl` `N`"): the layout writes "… (Ctrl+N)", and at start, or wherever code sets such a tooltip (`set_keyed_tooltip`), it becomes "…\tCtrl+N", which Raven draws as keys.

### Crew in orbit
Activity's Crew opens, once a run delegates, on the crew in orbit (`activity.orbit`, `src/ui/crew_orbit.cpp`): the lead is a planet holding the Team sign in the accent; each subagent is a moon on an orbit of its own (the first closest, seen a little from above, up to six; more share the outer one with a "+N" note), labelled with its name. A moon leaves the planet as its work starts (0.8 s, easing out), circles while it works (a turn in 6 s inside, slower outward; dimmer behind the planet), and stops where it is when it ends, in Success or in Danger; a finished moon's orbit turns dashed. Frames are asked for only while a moon moves; reduced motion shows the moons in place. The rows below stay the crew's list for the keyboard and screen readers, and still open each step.

### Code blocks
An answer's code blocks open with a header band (Raven's `Rlabel_set_code_header`), a shade apart from the code with a line under it: the language's file-type tile (the `ft-*` icons, from the fence's word read as an extension or a language name: cpp, ts, python, bash…), its name, the file when the fence names one (```` ```cpp src/main.cpp ````, in the code font, quieter), and Copy on the right, always there rather than on hover. A fence without a language says "text" and shows no tile. Endurance places use the same blocks. The file-type tiles are loaded at start, since a block asks for its tile while it paints.

### Motion
Motion is Raven's own transitions, so the system's reduced-motion setting, or Settings › Appearance › Reduce motion (`reduce_motion` in the profile, on top of the system's), stills all of it at once (`App::apply_motion`).
- **Pages** cross-fade as the sidebar switches them (every child of `center.tabs` and `more.tabs`).
- **An answer arriving now** rises into place (FlyUp); a chat being opened fades in whole, so a long history does not ripple.
- **The quote chip** pops onto the composer; **empty-state signs** fade in just after their page.
- **The flight strip's sign** keeps its per-step rhythm (thinking blinks, reading scans, a command flutters), still when chatter is off or motion is reduced.
- **A run's moments** (`src/ui/moments.cpp`, drawn over the composer by `composer.moment`), each played once:
  - **Launch:** a light runs once round the composer's outline from its top-left, its tail fading (0.9 s).
  - **Streaming:** a short accent caret with a fading tail sits after the answer's last character while it streams (Raven's `Rlabel_get_text_end`), breathing gently.
  - **Landing:** the outline lights in the accent and fades while a ring leaves the strip's sign (1 s); the turn's figures count up once (0.7 s); the chat's sidebar row says "landed" with an accent check for 5 s, then its age again.
  - **Failure (or stop):** the outline lights in Danger and fades slowly, without moving (1.6 s).
  - **Working chats:** a sidebar row shows a small moon circling a dot beside "running".
Nothing loops on an idle window: between these moments no frame is drawn; while a run works, only its caret and its row's moon move.

### Agent crew card
An agent's Definition tab opens on its card (Card | Source switch beside Docs). The header above already names it in the display face, so the card leads with a 64px tile holding its kind sign in the accent, then what it does at 20px, then quiet facts (category, "leads a team", model). Below, in sections: Tools as outlined chips, Skills as chips with their brand tiles (the `/` list's icons), and the Instructions rendered as Markdown. It is built from the editor's text, unsaved edits included; the file stays the only source of truth. A click on any part opens Source with the caret on that attribute's line. A definition without its `---` attributes cannot be read as a card and stays in Source, with Card disabled and a tooltip saying why (`src/ui/agent_card.cpp`).

### Editors, Wiki, Knowledge, and Review
- **View headers:** Every tool header (Editor, Missions, Definitions, Review, Worktrees) is flat: no fill, border, or divider. The title (17px) and its monospace path or subtitle sit on the workspace surface, left-aligned with the controls below, with the view's actions on the right; spacing alone separates them from the content.
- **Wiki:** The Notes tab of Knowledge has a 260px column (search, New, list) and the note at the remaining width: title/path, Save note, Edit/Preview tabs, wrapped Markdown, and an outgoing/backlinks footer. The structural Markdown editor is borderless and square, with no floating-card frame or outer inset. Non-caret lines natively present headings, bold, italic, inline code, links, and list markers without changing the `.md` source; clicking a formatted line places the caret at its end and reveals raw Markdown there, while any selection temporarily restores raw text for accurate geometry. `[[wiki links]]` use the active Link color and support percent-decoded, case-insensitive title matching; external links open externally.
- **Knowledge:** A search field filters serialized entity/relation records, including accepted episode memories. The results list and detail pane expose type, source, confidence, raw JSON, and symbolic context; entity, relation, episode, and staged counts remain textual. Graph writes still require human review. Forget selected record is hidden until a record is open and requires confirmation before deleting it and its touching relations.
- **Proposal notice:** A warm dark rounded notice appears in Activity only when a proposal exists, with an accent title and primary Review changes action. A separate neutral Activity notice exposes persisted code changes without interrupting the transcript.
- **Code Review:** The center Review tab contains Code changes and Knowledge sub-tabs. Code changes keeps task history and changed-file selectors in compact toolbar rows, with Open file and Restore task actions beside them. A remaining-hunk selector restores individual text changes with confirmation, validates each affected file against its post-run state, and persists applied hunk IDs so later restores complete only the remaining review. Binary changes never appear as editable text. Nested Diff and Verification tabs separate source changes from recognized build/test checks. Verification presents a compact result list, bounded command output, a diagnostic selector, and Open diagnostic navigation to the reported source line. Rerun executes the recorded command asynchronously and updates that check in place. Watch mode uses a one-second autosave debounce with no overlapping runs and can be enabled by button or `--watch`; results and failures persist and notify. With no checkpoint, only first-run guidance remains; history, file, hunk, and content controls collapse. Verification-only checkpoints remain available without fabricated diffs, while missing checks and diagnostics collapse their selectors/actions rather than displaying inactive chrome. Checkpoints persist added/modified/deleted content and check results under `.stellar/checkpoints/`; partial snapshots are labeled, and Restore task requires confirmation plus an exact match to every file's post-run state before writing. `Ctrl+Shift+D` opens this view. A file's diff shows only its changes, as unified hunks with three lines around each (Myers' diff after the shared start and end are set aside, so a few lines changed in a ten-thousand-line file read as those lines, never the whole file removed and added); the hunk picker lists the hunks of the file on screen, and Restore hunk undoes that one change.
- **Knowledge Review:** The Knowledge sub-tab shows summary, affected files/operations, and a read-only diff. Diff viewers (Review, Knowledge Review, Worktrees, Compare) carry no line-number gutter, since the rows of a diff are not lines of the file. Staged episodes join the same human-reviewed graph proposal as other knowledge changes. Accept validates current files before writing; Discard clears without writing. A pending proposal must be reviewed or discarded before another run starts.

### Episodic Agent Memory
- **Staging and privacy:** Successful lead runs stage a typed `episode` entity with `memory=episodic`, task, session ID, harness, status, run provenance, and a transcript bounded to 16,000 characters. Memory stays local and inspectable in the workspace's review queue until accepted; staging alone never writes `wiki/graph.jsonl`.
- **Review and identity:** Accepted episodes upsert as `run:<session>`, so follow-ups replace that session's memory rather than duplicate it. The full bounded record persists in `wiki/graph.jsonl`; discarded or unaccepted episodes do not enter it.
- **Recall:** `knowledge_context` combines lexical ranking with optional deterministic local vector recall. Hashed token and character-trigram features use cosine similarity offline; this supports morphological paraphrases without claiming neural embeddings or model-grade semantics. The Settings switch disables vectors for lexical-only matching. Accepted episodes can inform later lead prompts, with transcript output capped around 3,000 characters while the full bounded record remains in storage. Automatic consolidation is not performed.
- **Inspection and CLI:** Knowledge stats includes an episode count alongside entity, relation, and staged counts. `stellar-ide-knowledge episodes` lists accepted memories as JSONL, `stats` reports `episodes`, and `staged` remains the separate view of writes awaiting human review. `forget ID` immediately removes an accepted record and its touching relations; new records still enter only through acceptance.

### Memory Universe
- **Structure:** Knowledge → Universe or `Ctrl+M` opens Memory; `Ctrl+K` opens the Knowledge destination. A 22px title, explanatory copy, episode/entity/relation counts, Fit universe, and Open Knowledge sit above the native canvas. Selection reveals a rounded details surface with a 220px scrolling region and an enabled Forget memory action; confirmation deletes the accepted record and touching relations, writes the graph atomically, and refreshes the universe.
- **Reviewed data only:** Accepted episodes are inner planets and other accepted entities form outer systems. Only real graph relations become links; staged or unreviewed operations never appear as accepted memories. The empty state says `No reviewed memories yet` and directs the user to complete a run and accept its episode rather than fabricating content.
- **Rendering:** A theme-aware WORKSPACE black hole and event horizon anchor deterministic stars and orbital systems. Native Raven drawing resolves Window from the root content rather than the transparent Glass workspace override, uses Text Placeholder for secondary reading instead of Disabled, and derives accents, links, success, and borders from the active theme. Full-opacity labels and strengthened orbital marks preserve legibility across Dark, Light, and Glass; theme switches invalidate and restyle the canvas. No external assets, new dependencies, neural embeddings, or vector-search claims are involved.
- **Motion:** While Memory is visible, `MemoryUniverse::advance(delta, reduce_motion)` caps native animation at 30 FPS. Episodes and entities use slow differential orbital speeds, a subtle radial gravitational tug, rotating accretion particles, and a lensing pulse. The shared scheduler wakes the main loop only while the opening splash, Memory, or the world gallery is active and requests paint with `Rwindow_request_redraw`, avoiding per-frame layout invalidation. Resume frames start with zero elapsed delta to prevent jumps. Reduced motion returns without advancing or redrawing, hidden views stop, and graph data remains unchanged.
- **Navigation:** Fit universe or 0 frames the canvas. Drag pans, the wheel zooms at the pointer, arrow keys pan, and plus/minus—including numeric keypad keys—zooms. Hover and selection use Accent-colored outlines and readable labels; selecting a planet updates the details panel.
- **Details:** The selected record exposes its type, ID, source, confidence, non-transcript metadata, incoming/outgoing relations, and remembered transcript. Transcript display is capped at 5,000 characters in this panel, separate from the roughly 3,000-character prompt-recall cap and the full 16,000-character stored bound.

### Accessibility Guidance
- Preserve visible green keyboard focus in Earth Dark and every other planet variant's own high-visibility focus treatment.
- Keep labels, badges, summaries, and status messages synchronized with colored or animated state. Activity and graph already duplicate execution state in words.
- Maintain soft-white body text and established muted-text contrast on black. Use near-black AccentText on Earth Dark primary green buttons; do not use disabled or placeholder colors for essential reading. Every planet variant keeps body, muted, and placeholder text at or above 4.5:1 on Window, Panel, Input, Header, and section-header surfaces.
- Interface zoom starts at 115%, changes in 10% steps within 50–200%, and resets to 115%. While a zoom is not its default, the status bar shows it at the right, before the theme chip: a 12px magnifier and "Interface 125%" or "Editor 110%" at 11px, a flat button that resets that zoom. Above 150%, compact header behavior and automatic sidebar folding keep every navigation destination reachable; the world gallery narrows and scrolls. Editor zoom starts at 100%, changes in 10% steps within 50–250%, and resets to 100%. `Ctrl+Shift` plus/minus controls interface scale; `Ctrl` plus/minus controls editors, including numeric keypads. Settings also provides labeled buttons.
- `Ctrl+S` immediately saves the active source/agent/note, which otherwise autosaves; `Ctrl+Alt+A` creates an agent and `Ctrl+Shift+N` creates a note in Knowledge's Notes tab; `Ctrl+Shift+R` opens a knowledge proposal; `Ctrl+Shift+D` opens Code Review; `Ctrl+Shift+Enter` accepts a knowledge proposal; `Ctrl+P` opens Wiki Preview; `Ctrl+Shift+P/O/F` open commands, files, and global content search; `Ctrl+R` opens Recall; `Ctrl+Shift+E` opens Run setup; `Ctrl+K` opens Knowledge; `Ctrl+M` opens Memory Universe; `Ctrl+Shift+T` opens the world gallery. On the focused canvas, arrow keys pan, plus/minus zooms, and 0 fits. Escape closes overlays and returns focus. Keep visible labels, accessible canvas instructions, and textual status alongside shortcuts.
- Read the operating system's reduced-motion preference at startup and apply it through `Raccessibility_set_reduce_motion`. Raven then makes springs, slides, fades, and breathing immediate while preserving textual state. The same preference stops Memory Universe animation; hidden Memory tabs do not continuously redraw.

## Do's and Don'ts

### Do:
- **Do** keep Earth Dark forest-black with sparse ocean-and-forest signals and near-black text on primary green buttons.
- **Do** preserve one plain-language navigation, the task-only center, the contextual right inspector, and the full graph in Endurance → Live.
- **Do** keep transcript and composer within the 860px reading column, with compact right user bubbles and plain lead messages.
- **Do** show navigation search only for chats, leaving the Files tree and task-only canvases unfiltered.
- **Do** pair every animated or colored execution state with readable text and honor system reduced motion.
- **Do** preserve five Interstellar appearance families with fifteen variants, Dark/Light/Glass gallery choices, full labels through 200% zoom, and independent interface/editor zoom.

### Don't:
- **Don't** reintroduce non-Interstellar themes or impose one planet's palette on another.
- **Don't** wrap lead messages in full-width cards or add decorative shadows/glow to the composer, transcript, or ordinary panels.
- **Don't** restore global center/right tab bars, open the inspector without relevant content, or duplicate the live map inside it.
- **Don't** introduce web breakpoints, mobile navigation, or browser-style controls into this native desktop surface.
- **Don't** make the live map a freeform editing canvas or rely on its halo/color alone to communicate state.
- **Don't** hide proposal review in a modal, write proposed changes before acceptance, or use placeholder/disabled colors for essential reading.
