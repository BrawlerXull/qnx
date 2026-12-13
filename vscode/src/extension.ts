import * as vscode from 'vscode';
import * as path from 'path';
import * as fs from 'fs';
import { execFile } from 'child_process';
import { Engine, Finding, Fix } from './engine';

const SOURCE = 'qnxport';
const SOURCE_EXT = new Set(['.c', '.h', '.cc', '.cpp', '.cxx', '.c++', '.hpp', '.hh', '.hxx', '.h++', '.inl', '.ipp', '.tcc']);

let engine: Engine;
let diagnostics: vscode.DiagnosticCollection;
let status: vscode.StatusBarItem;
let terminal: vscode.Terminal | undefined;
let extPath = '';
const pending = new Map<string, NodeJS.Timeout>();

const SEVERITY: Record<Finding['severity'], vscode.DiagnosticSeverity> = {
  error: vscode.DiagnosticSeverity.Error,
  warning: vscode.DiagnosticSeverity.Warning,
  info: vscode.DiagnosticSeverity.Information,
};

// ------------------------------------------------------------------ diagnostics
/** Engine fixes per diagnostic, with the file each one edits. */
const FIXES = new WeakMap<vscode.Diagnostic, { uri: vscode.Uri; fix: Fix }[]>();

function toDiagnostic(f: Finding, uri: vscode.Uri, rootDir?: string): vscode.Diagnostic {
  const d = new vscode.Diagnostic(
    new vscode.Range(f.line, f.col, f.line, Math.max(f.endCol, f.col + 1)),
    `${f.title}. ${f.suggestion}`,
    SEVERITY[f.severity],
  );
  d.source = SOURCE;
  d.code = f.docs ? { value: f.ruleId, target: vscode.Uri.parse(f.docs) } : f.ruleId;
  if (f.inactive) d.tags = [vscode.DiagnosticTag.Unnecessary];  // fades code the QNX build never sees
  if (f.fixes?.length) {
    FIXES.set(d, f.fixes.map(fix => ({
      uri: fix.file === f.file || !rootDir ? uri : vscode.Uri.file(path.join(rootDir, fix.file)),
      fix,
    })));
  }
  return d;
}

const isSource = (doc: vscode.TextDocument) => doc.uri.scheme !== 'output' &&
  (SOURCE_EXT.has(path.extname(doc.fileName).toLowerCase()) || doc.languageId === 'c' || doc.languageId === 'cpp');
const cfg = () => vscode.workspace.getConfiguration('qnxport');

function lint(doc: vscode.TextDocument) {
  if (!cfg().get<boolean>('enable', true) || !isSource(doc)) return;
  const showInactive = cfg().get<boolean>('showCompiledOut', true);
  const findings = engine.scan(doc.getText(), doc.fileName).filter(f => showInactive || !f.inactive);
  diagnostics.set(doc.uri, findings.map(f => toDiagnostic(f, doc.uri)));
  updateStatus();
}

function lintSoon(doc: vscode.TextDocument) {
  const key = doc.uri.toString();
  clearTimeout(pending.get(key));
  pending.set(key, setTimeout(() => { pending.delete(key); lint(doc); }, 150));
}

function updateStatus() {
  let errors = 0, warnings = 0;
  diagnostics.forEach((_, ds) => ds.forEach(d => {
    if (d.severity === vscode.DiagnosticSeverity.Error) errors++;
    else if (d.severity === vscode.DiagnosticSeverity.Warning) warnings++;
  }));
  status.text = errors + warnings ? `$(circuit-board) QNX $(error) ${errors} $(warning) ${warnings}` : '$(circuit-board) QNX $(check)';
  status.tooltip = new vscode.MarkdownString('**qnxport** — QNX 8.0 portability\n\nClick to scan the whole workspace.');
  status.show();
}

// ------------------------------------------------------------------ native CLI
function cliPath(): string | undefined {
  const configured = cfg().get<string>('path', '');
  if (configured) return configured;
  const bundled = path.join(extPath, 'bin', `${process.platform}-${process.arch}`, process.platform === 'win32' ? 'qnxport.exe' : 'qnxport');
  if (fs.existsSync(bundled)) return bundled;
  for (const dir of (process.env.PATH ?? '').split(path.delimiter)) {
    const p = path.join(dir, 'qnxport');
    if (fs.existsSync(p)) return p;
  }
  return undefined;
}

function root(): string | undefined {
  const f = vscode.workspace.workspaceFolders?.[0];
  if (!f) vscode.window.showErrorMessage('qnxport: open a folder first.');
  return f?.uri.fsPath;
}

const quote = (a: string) => (/^[\w@%+=:,./-]+$/.test(a) ? a : `'${a.replace(/'/g, `'\\''`)}'`);

function runInTerminal(args: string[]) {
  const dir = root();
  const cli = cliPath();
  if (!dir) return;
  if (!cli) {
    vscode.window.showErrorMessage('qnxport CLI not found. Build it (native/) or set "qnxport.path".', 'Open Settings')
      .then(c => c && vscode.commands.executeCommand('workbench.action.openSettings', 'qnxport.path'));
    return;
  }
  if (!terminal || terminal.exitStatus) terminal = vscode.window.createTerminal({ name: 'QNX', cwd: dir, iconPath: new vscode.ThemeIcon('circuit-board') });
  terminal.show();
  terminal.sendText([cli, ...args].map(quote).join(' '));
}

// ------------------------------------------------------------------ workspace scan
async function scanWorkspace() {
  const dir = root();
  if (!dir) return;
  await vscode.window.withProgress({ location: vscode.ProgressLocation.Notification, title: 'qnxport: scanning workspace…' }, async () => {
    let findings: Finding[] = [];
    let files = 0, millis = 0, buildSystem = '';
    const cli = cliPath();
    if (cli) {
      // Native engine: parallel, and includes build-system rules (CMake, autotools, libsocket).
      const out = await new Promise<string>((res, rej) =>
        execFile(cli, ['scan', dir, '--format=json'], { maxBuffer: 256 * 1024 * 1024 }, (err, stdout) =>
          stdout ? res(stdout) : rej(err)));
      const scan = JSON.parse(out);
      findings = scan.findings; files = scan.filesScanned; millis = scan.millis; buildSystem = scan.buildSystem;
    } else {
      // Fallback: WebAssembly engine over every source file (no build-system rules).
      const t0 = Date.now();
      const uris = await vscode.workspace.findFiles('**/*.{c,h,cc,cpp,cxx,hpp,hh,hxx,inl,ipp}', '{**/node_modules/**,**/build*/**,**/.git/**}');
      for (const u of uris) {
        const text = Buffer.from(await vscode.workspace.fs.readFile(u)).toString('utf8');
        findings.push(...engine.scan(text, path.relative(dir, u.fsPath)));
      }
      files = uris.length; millis = Date.now() - t0; buildSystem = 'n/a (install the CLI for build rules)';
    }
    diagnostics.clear();
    const byFile = new Map<string, vscode.Diagnostic[]>();
    for (const f of findings) {
      const abs = path.join(dir, f.file);
      byFile.set(abs, [...(byFile.get(abs) ?? []), toDiagnostic(f, vscode.Uri.file(abs), dir)]);
    }
    for (const [file, ds] of byFile) diagnostics.set(vscode.Uri.file(file), ds);
    updateStatus();
    const e = findings.filter(f => f.severity === 'error').length, w = findings.filter(f => f.severity === 'warning').length;
    const choice = await vscode.window.showInformationMessage(
      `qnxport: ${e} errors, ${w} warnings in ${files} files (${Math.round(millis)} ms · ${buildSystem}).`, 'Open Problems', 'Write Report');
    if (choice === 'Open Problems') vscode.commands.executeCommand('workbench.actions.view.problems');
    if (choice === 'Write Report') vscode.commands.executeCommand('qnxport.report');
  });
}

async function writeReport() {
  const dir = root();
  const cli = cliPath();
  if (!dir) return;
  if (!cli) return runInTerminal(['report']);
  await new Promise<void>(res => execFile(cli, ['report', dir], () => res()));
  const uri = vscode.Uri.file(path.join(dir, 'QNX_PORTING.md'));
  await vscode.commands.executeCommand('markdown.showPreview', uri);
}

async function init() {
  const pick = await vscode.window.showQuickPick(
    [
      { label: 'aarch64le', description: 'ARM64 — fast QEMU on Apple Silicon, Raspberry Pi 4/5' },
      { label: 'x86_64', description: 'Intel/AMD — QEMU on x86 hosts' },
    ],
    { placeHolder: 'QNX target architecture' });
  if (pick) runInTerminal(['init', '.', `--arch=${pick.label}`]);
}

// ------------------------------------------------------------------ quick fixes
class QnxFixes implements vscode.CodeActionProvider {
  static kinds = [vscode.CodeActionKind.QuickFix];

  provideCodeActions(doc: vscode.TextDocument, _r: vscode.Range, ctx: vscode.CodeActionContext): vscode.CodeAction[] {
    const out: vscode.CodeAction[] = [];
    for (const d of ctx.diagnostics) {
      if (d.source !== SOURCE) continue;
      const id = typeof d.code === 'object' ? String(d.code.value) : String(d.code);
      const line = doc.lineAt(d.range.start.line);

      for (const { uri, fix } of FIXES.get(d) ?? []) {  // exact fixes from the engine come first
        const a = new vscode.CodeAction(fix.label, vscode.CodeActionKind.QuickFix);
        a.diagnostics = [d];
        a.isPreferred = true;
        a.edit = new vscode.WorkspaceEdit();
        a.edit.replace(uri, new vscode.Range(fix.line, fix.col, fix.endLine, fix.endCol), fix.text);
        out.push(a);
      }

      if (id === 'QP051') {
        // Insert an `#elif defined(__QNX__)` branch just before the `#else` that leads to #error.
        for (let ln = line.lineNumber - 1; ln >= 0; ln--) {
          const t = doc.lineAt(ln).text;
          if (/^\s*#\s*else\b/.test(t)) {
            const a = new vscode.CodeAction('Add a `#elif defined(__QNX__)` branch', vscode.CodeActionKind.QuickFix);
            a.diagnostics = [d];
            a.isPreferred = true;
            a.edit = new vscode.WorkspaceEdit();
            a.edit.insert(doc.uri, new vscode.Position(ln, 0), '#elif defined(__QNX__)\n/* TODO(qnxport): QNX implementation */\n');
            out.push(a);
            break;
          }
          if (/^\s*#\s*(if|ifdef|ifndef)\b/.test(t)) break;
        }
      } else if (['include', 'call', 'flag'].some(k => this.kindOf(id) === k)) {
        const a = new vscode.CodeAction('Exclude this line from QNX builds (#ifndef __QNX__)', vscode.CodeActionKind.QuickFix);
        a.diagnostics = [d];
        a.edit = new vscode.WorkspaceEdit();
        a.edit.insert(doc.uri, line.range.start, `#ifndef __QNX__  /* qnxport ${id} */\n`);
        a.edit.insert(doc.uri, line.range.end, '\n#endif');
        out.push(a);
      }
      if (typeof d.code === 'object') {
        const a = new vscode.CodeAction(`Open QNX documentation (${id})`, vscode.CodeActionKind.QuickFix);
        a.command = { command: 'vscode.open', title: 'Open docs', arguments: [d.code.target] };
        out.push(a);
      }
    }
    return out;
  }

  private kinds = new Map<string, string>();
  private kindOf(id: string) {
    if (!this.kinds.size) for (const r of engine.rules()) this.kinds.set(r.id, r.kind);
    return this.kinds.get(id);
  }
}

// ------------------------------------------------------------------ activation
export async function activate(ctx: vscode.ExtensionContext) {
  extPath = ctx.extensionPath;
  engine = await Engine.load(ctx.extensionPath);
  diagnostics = vscode.languages.createDiagnosticCollection(SOURCE);
  status = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Left, 50);
  status.command = 'qnxport.scanWorkspace';
  ctx.subscriptions.push(diagnostics, status);

  const selector: vscode.DocumentSelector = [{ language: 'c' }, { language: 'cpp' }];
  ctx.subscriptions.push(
    vscode.languages.registerCodeActionsProvider(selector, new QnxFixes(), { providedCodeActionKinds: QnxFixes.kinds }),
    vscode.workspace.onDidOpenTextDocument(lint),
    vscode.workspace.onDidChangeTextDocument(e => lintSoon(e.document)),
    vscode.workspace.onDidCloseTextDocument(d => diagnostics.delete(d.uri)),
    vscode.workspace.onDidChangeConfiguration(e => e.affectsConfiguration('qnxport') && vscode.workspace.textDocuments.forEach(lint)),
    vscode.commands.registerCommand('qnxport.scanWorkspace', scanWorkspace),
    vscode.commands.registerCommand('qnxport.report', writeReport),
    vscode.commands.registerCommand('qnxport.init', init),
    vscode.commands.registerCommand('qnxport.build', () => runInTerminal(['build'])),
    vscode.commands.registerCommand('qnxport.buildAndRun', () => runInTerminal(['run'])),
    vscode.commands.registerCommand('qnxport.doctor', () => runInTerminal(['doctor'])),
  );
  vscode.workspace.textDocuments.forEach(lint);
  updateStatus();
}

export function deactivate() {
  terminal?.dispose();
}
