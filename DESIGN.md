---
name: qnxport
description: Linux C/C++ diagnostics for QNX 8.0, drawn as quiet paper with colour reserved for what the compiler says.
colors:
  paper: "#fbfbfa"
  ink: "#1d1d1f"
  graphite: "#5f5f66"
  hairline: "#e6e6e3"
  card: "#ffffff"
  code-well: "#f4f4f2"
  error: "#c4302b"
  warning: "#985800"
  info: "#2f6fb3"
  good: "#1a7741"
  selection: "#fde7e5"
  terminal: "#17171a"
  terminal-ink: "#e9e9ec"
  terminal-dim: "#8c8c95"
  terminal-error: "#ff6b61"
  terminal-good: "#4cc27f"
  terminal-chrome: "#232327"
  terminal-rule: "#2c2c31"
  paper-dark: "#141416"
  ink-dark: "#ececee"
  graphite-dark: "#a3a3ab"
  hairline-dark: "#2a2a2e"
  card-dark: "#1b1b1e"
  code-well-dark: "#202024"
  error-dark: "#ff6b61"
  warning-dark: "#f0a53a"
  info-dark: "#6aa8f0"
  good-dark: "#4cc27f"
  selection-dark: "#3d1c1a"
  terminal-dark: "#0e0e10"
typography:
  display:
    fontFamily: "-apple-system, BlinkMacSystemFont, Segoe UI, Inter, Roboto, sans-serif"
    fontSize: "clamp(2.5rem, 1.4rem + 4.2vw, 4.5rem)"
    fontWeight: 750
    lineHeight: 1.02
    letterSpacing: "-0.035em"
  headline:
    fontFamily: "-apple-system, BlinkMacSystemFont, Segoe UI, Inter, Roboto, sans-serif"
    fontSize: "clamp(1.45rem, 1.1rem + 1.2vw, 2rem)"
    fontWeight: 700
    lineHeight: 1.15
    letterSpacing: "-0.025em"
  title:
    fontFamily: "-apple-system, BlinkMacSystemFont, Segoe UI, Inter, Roboto, sans-serif"
    fontSize: "clamp(1.15rem, 1rem + 0.6vw, 1.45rem)"
    fontWeight: 700
    lineHeight: 1.15
    letterSpacing: "-0.025em"
  lede:
    fontFamily: "-apple-system, BlinkMacSystemFont, Segoe UI, Inter, Roboto, sans-serif"
    fontSize: "clamp(1.05rem, 0.98rem + 0.35vw, 1.25rem)"
    fontWeight: 400
    lineHeight: 1.55
  body:
    fontFamily: "-apple-system, BlinkMacSystemFont, Segoe UI, Inter, Roboto, sans-serif"
    fontSize: "16px"
    fontWeight: 400
    lineHeight: 1.55
    fontFeature: "tnum"
  caption:
    fontFamily: "-apple-system, BlinkMacSystemFont, Segoe UI, Inter, Roboto, sans-serif"
    fontSize: "13px"
    fontWeight: 400
    lineHeight: 1.55
  label:
    fontFamily: "-apple-system, BlinkMacSystemFont, Segoe UI, Inter, Roboto, sans-serif"
    fontSize: "11px"
    fontWeight: 600
    lineHeight: 1.5
    letterSpacing: "0.04em"
  mono:
    fontFamily: "ui-monospace, SFMono-Regular, Menlo, Consolas, monospace"
    fontSize: "13.5px"
    fontWeight: 400
    lineHeight: 1.55
  mono-surface:
    fontFamily: "ui-monospace, SFMono-Regular, Menlo, Consolas, monospace"
    fontSize: "11.5px"
    fontWeight: 400
    lineHeight: 1.6
  mono-terminal:
    fontFamily: "ui-monospace, SFMono-Regular, Menlo, Consolas, monospace"
    fontSize: "11px"
    fontWeight: 400
    lineHeight: 1.6
  mono-session:
    fontFamily: "ui-monospace, SFMono-Regular, Menlo, Consolas, monospace"
    fontSize: "14px"
    fontWeight: 400
    lineHeight: 1.8
rounded:
  tag: "3px"
  inline: "5px"
  popover: "6px"
  control: "7px"
  button: "9px"
  frame: "10px"
  session: "12px"
  pill: "99px"
spacing:
  xs: "6px"
  sm: "8px"
  md: "12px"
  lg: "16px"
  xl: "22px"
  2xl: "32px"
  gutter: "clamp(20px, 4vw, 48px)"
  column-gap: "clamp(28px, 5vw, 72px)"
  section: "clamp(72px, 11vh, 128px)"
  wrap: "1360px"
components:
  button-primary:
    backgroundColor: "{colors.ink}"
    textColor: "{colors.paper}"
    rounded: "{rounded.button}"
    padding: "0 18px"
    height: "44px"
  button-secondary:
    backgroundColor: "{colors.card}"
    textColor: "{colors.ink}"
    rounded: "{rounded.button}"
    padding: "0 18px"
    height: "44px"
  finding-selector:
    backgroundColor: "{colors.card}"
    textColor: "{colors.graphite}"
    typography: "{typography.mono}"
    rounded: "{rounded.pill}"
    padding: "6px 12px 6px 7px"
  finding-selector-checked:
    backgroundColor: "{colors.card}"
    textColor: "{colors.ink}"
  severity-chip:
    typography: "{typography.label}"
    rounded: "{rounded.pill}"
    padding: "0 6px"
  install-command:
    backgroundColor: "{colors.code-well}"
    textColor: "{colors.ink}"
    typography: "{typography.mono}"
    rounded: "{rounded.frame}"
    padding: "12px 14px"
  inline-code:
    backgroundColor: "{colors.code-well}"
    rounded: "{rounded.inline}"
    padding: "0.05em 0.35em"
  surface-frame-body:
    backgroundColor: "{colors.card}"
    typography: "{typography.mono-surface}"
    rounded: "{rounded.frame}"
    padding: "12px"
  surface-frame-terminal:
    backgroundColor: "{colors.terminal}"
    textColor: "{colors.terminal-ink}"
    typography: "{typography.mono-terminal}"
    rounded: "{rounded.frame}"
    padding: "12px"
  surface-frame-chrome:
    backgroundColor: "{colors.card}"
    textColor: "{colors.graphite}"
    height: "30px"
    padding: "0 10px"
  finding-card:
    backgroundColor: "{colors.card}"
    textColor: "{colors.ink}"
    rounded: "{rounded.button}"
    padding: "10px 12px"
  fix-action:
    textColor: "{colors.good}"
    rounded: "{rounded.control}"
    padding: "2px 8px"
  terminal-session:
    backgroundColor: "{colors.terminal}"
    textColor: "{colors.terminal-ink}"
    typography: "{typography.mono-session}"
    rounded: "{rounded.session}"
    padding: "20px 22px"
  meter-track:
    backgroundColor: "{colors.code-well}"
    rounded: "{rounded.pill}"
    height: "14px"
  meter-fill:
    backgroundColor: "{colors.good}"
    rounded: "{rounded.pill}"
---

# Design System: qnxport

## Overview

**Creative North Star: "The Diagnostic Ledger"**

qnxport looks like a well-kept engineering printout: near-white paper, near-black ink, one-pixel hairlines, and nothing coloured unless a compiler would have coloured it. The system was born in the WebAssembly playground (`docs/playground/index.html`) and the landing page (`site/`) extends it rather than restyling it, so the product and its marketing share one surface. Authority comes from showing real output (diagnostics, probe results, measured percentages) in the typefaces developers read it in, not from decoration.

Density is moderate and editorial on the landing page (one idea per section, wide vertical breathing room between sections) and tight inside the drawn surfaces, which reproduce a terminal, an editor, an LSP client, a browser and a QNX shell at their real, small sizes. The interface is flat: depth comes from hairline borders and tonal steps between paper, card and code well, with a single soft shadow reserved for an editor hover popover. Everything follows the operating system's light or dark preference; there is no manual theme switch.

The system has no brand accent hue. Ink is the primary colour, and colour proper is a closed vocabulary of four severities borrowed from compiler output.

**Key Characteristics:**
- Paper, ink and hairline; flat surfaces separated by 1px borders, not shadows.
- Colour only through the severity vocabulary: error red, warning amber, info blue, good green.
- System sans for prose and headings; ui-monospace for anything that is program output, a command, a rule id or a number in a result.
- Drawn product surfaces are plain hairline frames shaped like the real tools, never glossy device mockups.
- Full light and dark token sets driven by `prefers-color-scheme`.
- One motion moment (the synchronized answer swap), removed under reduced motion.

## Colors

A neutral, near-achromatic paper-and-ink palette in which saturated colour appears only as compiler severity.

### Primary
- **Printer Ink** (ink / ink-dark): body text, headings, the filled primary button, the 1px rule under ledger headers and above definition lists, and the border of the checked finding selector. In dark mode ink and paper swap roles, so the primary button stays the strongest contrast on the page.

### Neutral
- **Bond Paper** (paper / paper-dark): page ground; also the browser-frame body and the hover state behind the copy button.
- **Reading Ink** (text #3a3a40 / text-dark #c9c9cf): long-form body text: section leads, prose paragraphs, definition descriptions, finding help. Darker than graphite so paragraphs read comfortably at 17px/1.6.
- **Graphite** (graphite / graphite-dark): secondary text: sublede, nav links at rest, captions, table headers, definition descriptions, editor line numbers. Hover on a hairline-bordered control moves its border to graphite.
- **Hairline** (hairline / hairline-dark): every structural border and divider, the traffic-light dots in drawn window chrome, and the scrollbar thumb.
- **Card White** (card / card-dark): raised but unshadowed surfaces: buttons, selector pills, window chrome bars, finding cards, the hover popover.
- **Code Well** (code-well / code-well-dark): recessed surfaces for code: the install command field, inline code, the inactive editor tab, the meter track.
- **Selection Blush** (selection / selection-dark): text selection only; a faint tint of error red.

### Severity (semantic)
- **Compiler Red** (error / error-dark): error chips, wavy squiggle under the offending token, the "error" severity everywhere it appears.
- **Caution Amber** (warning / warning-dark): warning chips (playground findings).
- **Link Blue** (info / info-dark): links, the focus ring, info chips, and the "Quick Fix" line in the editor popover.
- **Pass Green** (good / good-dark): verified results in the ledger ("absent on QNX"), the qnxport bar in the measured chart, the "Copied" confirmation, and the outlined fix action.

### Terminal
Terminal surfaces keep one dark palette in both colour schemes; only their ground deepens in dark mode.
- **Terminal Black** (terminal / terminal-dark): ground of terminal, QNX shell, Neovim frames and the closing command session.
- **Phosphor White** (terminal-ink): terminal text. **Terminal Dim** (terminal-dim): comments, `help:` gutters, chrome titles.
- **Terminal Red / Terminal Green** (terminal-error / terminal-good): `error:` labels and carets; the `$` and `#` prompts and the Neovim mode tag.
- **Chrome Graphite** (terminal-chrome) and **Terminal Rule** (terminal-rule): the title bar and the 1px borders of dark frames.

### Named Rules
**The Compiler Colours Rule.** Saturated colour is allowed only when it carries a severity or a verdict (error, warning, info, good). There is no decorative accent, gradient or brand hue; the primary action is ink, not a colour.

**The Outlined Severity Rule.** Severity is worn as an outline in its own colour (chips, fix actions, squiggles), never as a filled block of red or green behind text. The one filled exception is the Neovim mode tag, which mirrors the real editor.

**The Same Palette, Both Lights Rule.** Every token has a dark counterpart chosen for the dark ground (error lifts to #ff6b61, info to #6aa8f0); a new colour is not added until both values exist.

## Typography

**Display Font:** system UI sans (-apple-system, BlinkMacSystemFont, Segoe UI, Inter, Roboto, sans-serif)
**Body Font:** the same system sans
**Label/Mono Font:** ui-monospace (SFMono-Regular, Menlo, Consolas, monospace)

**Character:** The sans is deliberately the reader's own operating-system face, so the page feels native to the developer's machine; the mono is the face their terminal already uses. Contrast comes from weight and tight negative tracking on headings, not from a second display family.

### Hierarchy
- **Display** (750, clamp 2.5rem to 4.5rem, line-height 1.02, -0.035em): the single hero question. One per page.
- **Headline** (700, clamp 1.45rem to 2rem, line-height 1.15, -0.025em, balanced wrapping): section headings, phrased as plain claims.
- **Title** (700, clamp 1.15rem to 1.45rem): a heading that sits inside a section beside a control, such as the engine strip heading.
- **Lede** (400, clamp 1.05rem to 1.25rem, graphite, max 62ch): the hero's one-sentence answer.
- **Body** (400, 16px, line-height 1.55, tabular numerals): prose at max 62ch; secondary prose in graphite with `strong` lifted back to ink.
- **Caption** (400, 13px to 13.5px, graphite): figure captions, strip note, platform line, footer.
- **Label** (600, 11px, uppercase, +0.04em): severity chips only.
- **Mono** (13.5px in the install field and selector; 13px for rule ids in the ledger; 11.5px/1.6 inside drawn editor surfaces and 11px/1.6 in the terminal and QNX shell frames; 14px/1.8 in the command session; inline code at 0.875em).

### Named Rules
**The Output Is Mono Rule.** Anything a program prints or a person types (commands, rule ids such as QP002, file:line locations, headers, probe expressions, percentages in a result) is set in ui-monospace. Prose, headings and buttons are never mono.

**The Tabular Numbers Rule.** Body text runs with tabular numerals so counts and percentages align in ledgers and bars.

## Layout

A single centred column capped at 1360px with a fluid gutter (20px to 48px). The top bar is sticky (60px, `--bar-h`), spans the same width with a hairline below it, and carries an in-page section nav (How it works, Verified, Measured, Use it, Port) whose current section is marked by scroll-spy with an ink underline; anchors land below the bar via `scroll-padding-top`. Each section after the strip opens with a heading and a one-line lead. Sections are separated by large fluid gaps (72px to 128px) and contain at most one idea each.

Two-column sections split 5:7 (prose left, evidence right) with a fluid 28px to 72px gap; the proof section aligns its columns to the top, the measured section to the bottom. The engine strip is a five-column equal grid with 12px gaps. Definition rows use a 180px term column, a flexible description and an auto-width right-aligned code column with 32px between them.

Responsive behaviour at three breakpoints:
- **1240px:** the five-frame strip becomes a tab list (Terminal, VS Code, LSP editor, Browser, On QNX) showing one readable frame at a time, at most 720px wide with 13px body text; arrow keys, Home and End move between tabs.
- **980px:** the section nav hides (the wordmark, GitHub and Playground stay); the footer drops to three columns.
- **860px:** two-column sections and definition rows collapse to one column; bar chart labels narrow to 96px.
- **520px:** the GitHub link hides, the footer drops to two columns, the ledger drops its rule-id column and lets code wrap, the command session shrinks to 12.5px and drops its comments onto their own indented line.

Component-internal spacing steps by 6, 8, 12, 16 and 22px; vertical rhythm inside a section uses 16px to 26px between heading, lede and controls.

## Elevation & Depth

Flat by default. Depth is tonal and linear: paper is the ground, card surfaces sit one step lighter (or one step lifted in dark mode), code wells sit one step recessed, and every edge is a 1px hairline. Terminal frames read as a different material by ground colour alone.

### Shadow Vocabulary
- **Popover lift** (`box-shadow: 0 6px 18px rgb(0 0 0 / .12)`): the drawn VS Code hover popover, because the real editor floats it. No other element casts a shadow.

### Named Rules
**The Hairline Not Shadow Rule.** Separate surfaces with a 1px hairline and a tonal step. A shadow appears only where the real tool being depicted would draw one.

## Shapes

Gently rounded rectangles with radius growing in step with the size of the surface: 3px on the Neovim mode tag, 5px on inline code, 6px on the popover and skip link, 7px on small outlined actions, 9px on buttons and finding cards, 10px on frames and the install field, 12px on the command session. Pills (99px) are reserved for selectors, severity chips, the browser URL field and meter bars. Drawn window chrome uses three 9px neutral circles, never coloured traffic lights. Frames are built from separate stacked parts (chrome, body, status bar) whose borders join into one outline with rounding only on the outer corners.

## Components

### Buttons
Quiet, solid and tactile; they sit on the page like keys rather than banners.
- **Shape:** gently rounded (9px), minimum height 44px, 18px horizontal padding, 600 weight at 15px.
- **Primary:** ink fill, paper text, ink border. One per call-to-action group.
- **Secondary:** card fill, ink text, hairline border.
- **Hover / Focus:** secondary border moves to graphite; primary fill mixes 14% paper into ink. Focus is a 2px info-blue outline offset 3px. Press nudges down 1px. Transitions are 150ms on border, background and transform.

### Chips
- **Severity chip:** label type (600, 11px, uppercase, +0.04em), pill shape, 1px border in currentColor, text in the severity colour, transparent fill. Used inline before a rule id or finding title.
- **Finding selector:** a radio group of mono pills (13.5px) each holding a severity chip and a finding name. Unselected: graphite text, hairline border. Hover and checked: ink text; checked also takes an ink border. Arrow keys move the selection (roving tabindex).

### Install command
A recessed code-well field with a hairline border and 10px radius, holding the command in 13.5px mono on a single scrolling line, joined to a card-coloured copy button behind a hairline divider. The button carries a 15px outline copy icon; on success its label reads "Copied" in pass green for 1.6s.

### Surface frames (signature)
Hairline frames drawn as the real places the engine runs: terminal, VS Code, Neovim, browser and the QNX shell. Each has optional chrome (30px bar, 11.5px sans, centred title, neutral dots), a body in 11.5px mono at 12px padding with a minimum height of 236px, an optional 26px status bar, and a caption below (13px, 600, with a graphite qualifier) held to a single line, truncating with an ellipsis rather than wrapping. Terminal-family frames use the terminal palette with terminal-chrome bars and terminal-rule borders, and set their output at 11px. Output wraps, but the echoed source line and its caret line never wrap, so the caret stays under the offending token; editor code lines likewise never wrap. Editor frames show right-aligned line numbers (graphite in VS Code, a mid-grey #85858e on terminal black in Neovim), a wavy error squiggle under the exact token, a card-coloured hover popover and a Neovim virtual-text line in terminal red. The browser frame shows a pill URL and a finding card.

### Finding card
Card fill, hairline border, 9px radius, 10px by 12px padding. A top line of severity chip, mono rule id and bold title; a graphite help line; an optional outlined pass-green fix action (7px radius).

### Ledger table
Full width, collapsed borders, 14px text. Headers at 12px, 600, graphite, left aligned, over a 1px ink rule. Rows separated by hairlines with 10px vertical padding, top aligned. The first column is a 13px mono rule id; probe cells hold inline code; the verdict column is pass-green 600 text.

### Definition rows
A list opened by a 1px ink rule, each row a three-part grid (180px term at 650 weight, graphite description, right-aligned code or link) with 16px vertical padding and a hairline below. Collapses to a single stacked column at 860px.

### Measured bars
Rows of label, 14px pill track in code well, and a 16px mono value. The subject's fill is pass green; the baseline's fill is graphite at 55% opacity with a 500-weight graphite label.

### Terminal session block
A standalone terminal-black panel (12px radius, 20px by 22px padding, 14px mono at line-height 1.8, max 900px, horizontal scroll) listing commands with green prompts and dim trailing comments.

### Navigation
A sticky top bar: a 700-weight 18px wordmark in ink at left, the section nav beside it, GitHub and a small primary Playground button at right. Links are 14.5px graphite, turning ink on hover; the current section gets an ink underline. Hairline below the bar. A skip link appears on focus as an ink chip. The footer is a grid: brand blurb, then Try, Docs and Proof link columns, then the legal line.

The playground shares the bar (Home, Playground marked current, Rules, GitHub), adds a labelled toolbar (title, Example select, File name input, usage hint) and sticky severity filter pills above the findings. Below 860px it flows as a normal page: editor at 52vh, then findings.

### Motion: the answer swap
Choosing a finding refills all five frames at once and replays one keyframe on every frame body simultaneously: a single synchronized crossfade from 25% opacity and a 3px blur to full clarity over 500ms on `cubic-bezier(.16,1,.3,1)`, with no per-frame stagger, so the five places visibly answer as one. Under `prefers-reduced-motion: reduce` the animation is removed (content swaps instantly) and smooth scrolling is turned off. Other state changes are 150ms colour and border transitions.

## Do's and Don'ts

### Do:
- **Do** keep the page on paper and ink, with hairline (1px) borders and tonal steps between paper, card and code well.
- **Do** use a severity colour only to carry a severity or verdict, and wear it as an outline, squiggle or coloured text.
- **Do** set commands, rule ids, locations and result numbers in ui-monospace, and prose in the system sans.
- **Do** draw product surfaces as plain hairline frames shaped like the real tool, using the terminal palette for terminal-family frames.
- **Do** define a dark value for every new token and let `prefers-color-scheme` switch them.
- **Do** keep motion to short opacity and blur changes tied to a user action, and remove it under reduced motion.
- **Do** keep one primary (ink) button per action group, with a 44px minimum target and the 2px info-blue focus ring.

### Don't:
- **Don't** introduce a brand accent hue, gradients or a coloured primary button; ink is the primary.
- **Don't** fill severity chips or banners with solid red or green behind text.
- **Don't** add shadows to cards, buttons or frames; the popover lift is the only shadow.
- **Don't** render the drawn surfaces as glossy device mockups or give window chrome coloured traffic lights.
- **Don't** set headings or buttons in monospace, or command output in the sans.
- **Don't** use QNX logos or marks; the wordmark is the plain text "qnxport".
