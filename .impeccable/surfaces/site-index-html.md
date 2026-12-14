---
version: 1
slug: "site-index-html"
primary_target: "site/index.html"
related_targets: []
---

# Landing page (site/index.html)

Scope: the qnxport website's front page; the playground lives at /playground/. Mode: Persuade.
Audience: hackathon judges first, then C/C++ developers porting Linux code to QNX 8.0.
Action: try the playground, install the CLI, open the repo and its evidence (VERIFIED, EVAL, Valkey port, codelab).
Constraints: inherit the playground's visual system; static HTML/CSS, no framework; no invented users, testimonials or numbers; not affiliated with BlackBerry QNX, no QNX logos.

## Direction contract

THESIS: One engine, five places. The page proves qnxport is a single C++ engine by showing the same finding (QP002, epoll) rendered in each place it runs. It refuses the category default of hero slogan + three feature cards + logo strip.

OWN-WORLD: The playground's world: near-white #fbfbfa ground (dark #141416), ink #1d1d1f, hairline #e6e6e3, system sans, ui-monospace for anything that is output. Colour only through the severity vocabulary: error red, warning amber, info blue, good green, worn as outlined pill chips and squiggles. Panels are plain hairline frames styled as the real surfaces (terminal, editor, browser, SSH session), never glossy device mockups.

STORY: The visitor learns qnxport answers "will this build on QNX 8.0?" and says what to use instead; believes it because the same engine gives the same answer everywhere and every claim is checked with qcc and on a live target (257 checks, 72-port evaluation, Valkey running on QNX); then tries the playground or installs.

FIRST VIEWPORT: Top bar: qnxport wordmark, links (Playground, Docs, GitHub). Left column: headline "Will it build on QNX 8.0?", one-sentence answer, install command with copy, primary action "Try it in the browser". Right/below: the five-frame strip begins in view: terminal, VS Code, Neovim LSP, browser, QNX target, each showing the epoll finding.

FORM: Chosen structure "One engine, everywhere", position 6 on my ordered list of 7, dealt on re-roll 1. seed:63c31ed596cfb0fd. Signature interaction: a selector of three findings (epoll, timerfd, syscall(); adapted from -lpthread/CLOCK_BOOTTIME because editor frames show only source diagnostics and the terminal frames must fit the real one-line source+caret output) that swaps the finding in all five frames at once; motion is a single synchronized crossfade, disabled under reduced motion.

FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance
