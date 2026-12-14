# Product

<!-- impeccable:product-schema 1 -->

## Platform

web

## Stack

Static HTML/CSS with no framework and no build step (confirmed). The site is the landing page plus the existing WebAssembly playground (`docs/playground/`), deployed to Vercel (project `qnxport`) and mirrored on GitHub Pages.

## Users

- **Primary for the website: QNX Global Hackathon 2026 judges** (confirmed). They evaluate a Developer Tooling & Host Tools entry in minutes and need to see what it does, that it works, and where the proof is.
- C/C++ developers bringing Linux code to QNX 8.0, often embedded or automotive engineers who must estimate and carry out a port.

## Product Purpose

qnxport tells you what will break when Linux-flavoured C/C++ is built for QNX 8.0, why, and what to use instead, then helps fix, build and run it on a QNX target. Success: a developer goes from "will this build on QNX?" to a running binary on a QNX 8.0 target with less guesswork.

## Positioning

Every claim it makes about QNX is checked by compiling and linking with the real QNX SDP 8.0 compiler (qcc) and on a live QNX 8.0 target, not written from memory. One C++ engine is the same in the CLI, the VS Code extension, the LSP server, the browser (WebAssembly) and on QNX itself. It was measured against what QNX engineers actually changed in 72 real qnx-ports projects.

## Operating Context

Terminal (`qnxport scan`, `fix`, `build`, `run`, `target up`), VS Code and other LSP editors, CI (SARIF, GitHub code scanning, pre-commit), the browser playground, AI agents over MCP. The QNX SDP runs in Docker on macOS or Linux; the target is QNX 8.0 under QEMU.

## Capabilities and Constraints

- 78 rules; `#if` evaluated from QNX's point of view (three-valued preprocessor); feature-check and platform-file inference.
- `fix` emits git-applyable diffs; `init --qnx-ports` writes a qnx-ports/build-files recipe; points at existing ports in qnx-ports.
- Crash backtraces from cores on the target.
- Reads tokens and the preprocessor, not types; inference is heuristic. Recall measured, precision not.

## Evidence on Hand

- docs/VERIFIED.md: 257 compile, link and run-time checks against SDP 8.0 and a live target, 0 mismatches.
- docs/EVAL.md: 72 qnx-ports projects; blind recall 26% of changed C/C++ files vs 14% for a `__linux__` grep (32% after rules mined from the same data, labelled not blind).
- examples/valkey: Valkey 9.2.2 built with qcc and serving on QNX 8.0.
- README results table: curl, redis, libuv, nginx, systemd, Valkey scan times and counts.
- docs/EVIDENCE.md: captured output of live runs. docs/CODELAB.md tutorial.
- No users, testimonials, customers or adoption figures exist: never invent them.

## Brand Commitments

Name "qnxport". Plain, factual, technical voice; honest about limits. Not affiliated with BlackBerry QNX: do not use QNX logos or imply endorsement.

## Product Principles

1. Ground truth over memory: show the verification, not adjectives.
2. Say what to use instead, not just what is wrong.
3. Same engine everywhere.
4. Honest about limits and about what was measured.
