# qnxport in your editor

VS Code (and its forks: Cursor, Windsurf, Antigravity) use the extension in `vscode/`, which runs the engine as WebAssembly.
Every other editor uses `qnxport lsp`, a Language Server Protocol server on stdio. It runs the same engine, so the
results are identical: diagnostics as you type, code QNX never compiles faded, and the engine's fixes offered as quick fixes.

qnxport is meant to run **next to** your C/C++ language server (clangd, ccls), not instead of it.

The examples assume `qnxport` is on your `PATH` (`make -C native && sudo cp native/build/qnxport /usr/local/bin/`).

## Neovim (0.11+)

```lua
vim.lsp.config('qnxport', {
  cmd = { 'qnxport', 'lsp' },
  filetypes = { 'c', 'cpp', 'objc', 'objcpp' },
  root_markers = { '.qnxport.json', 'CMakeLists.txt', '.git' },
})
vim.lsp.enable('qnxport')
```

Quick fixes: `vim.lsp.buf.code_action()` (`gra` by default).

## Helix

`~/.config/helix/languages.toml`:

```toml
[language-server.qnxport]
command = "qnxport"
args = ["lsp"]

[[language]]
name = "c"
language-servers = ["clangd", "qnxport"]

[[language]]
name = "cpp"
language-servers = ["clangd", "qnxport"]
```

## Emacs (eglot, Emacs 30+)

eglot runs one server per buffer, so add qnxport through `eglot-server-programs` with the multiplexer of your choice, or on its own:

```elisp
(with-eval-after-load 'eglot
  (add-to-list 'eglot-server-programs
               '((c-mode c++-mode c-ts-mode c++-ts-mode) . ("qnxport" "lsp"))))
```

With lsp-mode, register it as an add-on server so it runs alongside clangd:

```elisp
(with-eval-after-load 'lsp-mode
  (lsp-register-client
   (make-lsp-client :new-connection (lsp-stdio-connection '("qnxport" "lsp"))
                    :activation-fn (lsp-activate-on "c" "cpp")
                    :add-on? t
                    :server-id 'qnxport)))
```

## Sublime Text (LSP package)

`Preferences › Package Settings › LSP › Settings`:

```json
{
  "clients": {
    "qnxport": {
      "enabled": true,
      "command": ["qnxport", "lsp"],
      "selector": "source.c | source.c++"
    }
  }
}
```

## CLion and other JetBrains IDEs

Install the [LSP4IJ](https://plugins.jetbrains.com/plugin/23257-lsp4ij) plugin, then *Settings › Languages & Frameworks ›
Language Servers › +*: name `qnxport`, command `qnxport lsp`, and under *Mappings › File name patterns* add `*.c`, `*.h`,
`*.cpp`, `*.hpp`, `*.cc`.

## Kate

*Settings › Configure Kate › LSP Client › User Server Settings*:

```json
{
  "servers": {
    "c": { "command": ["qnxport", "lsp"], "highlightingModeRegex": "^(C|ANSI C89)$" },
    "cpp": { "command": ["qnxport", "lsp"], "highlightingModeRegex": "^C\\+\\+$" }
  }
}
```

(This replaces clangd for those modes in Kate; Kate runs one server per language.)

## What the server does

| LSP | qnxport |
|---|---|
| `textDocument/didOpen`, `didChange` (full sync) | scans the buffer, publishes diagnostics |
| `textDocument/publishDiagnostics` | severity, rule id as `code`, link to the QNX docs as `codeDescription`, `Unnecessary` tag on code QNX never compiles |
| `textDocument/codeAction` | the engine's fixes as preferred `quickfix` actions |

Project-wide checks (link libraries in build files, `MIN()` from `<sys/param.h>` across files, already-ported
dependencies) need the whole tree: run `qnxport scan`, `qnxport report` or the GitHub Action for those.
