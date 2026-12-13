// Runs inside the VS Code extension host: real diagnostics, real code actions.
const assert = require('assert');
const vscode = require('vscode');

const SRC = [
  '#include <sys/epoll.h>',
  '#include <time.h>',
  '#if defined(__linux__)',
  '#include <sys/prctl.h>',
  '#endif',
  'int f(void) { struct timespec t; return clock_gettime(CLOCK_BOOTTIME, &t); }',
  '',
].join('\n');

async function diagnosticsFor(uri, pred, ms = 15000) {
  const end = Date.now() + ms;
  for (;;) {
    const d = vscode.languages.getDiagnostics(uri).filter(x => x.source === 'qnxport');
    if (pred(d)) return d;
    if (Date.now() > end) throw new Error('timed out; diagnostics: ' + JSON.stringify(d.map(x => [x.code, x.message])));
    await new Promise(r => setTimeout(r, 100));
  }
}
const idOf = d => (typeof d.code === 'object' ? String(d.code.value) : String(d.code));

async function run() {
  const doc = await vscode.workspace.openTextDocument({ language: 'c', content: SRC });
  await vscode.window.showTextDocument(doc);
  const ext = vscode.extensions.all.find(e => e.packageJSON.name === 'qnxport-vscode');
  assert.ok(ext, 'extension is installed');
  await ext.activate();

  // 1. Diagnostics from the WebAssembly engine, as you type
  const diags = await diagnosticsFor(doc.uri, d => d.some(x => idOf(x) === 'QP043'));
  const byId = Object.fromEntries(diags.map(d => [idOf(d), d]));
  assert.strictEqual(byId.QP002.severity, vscode.DiagnosticSeverity.Error, 'epoll include is an error');
  assert.deepStrictEqual([byId.QP002.range.start.line, byId.QP002.range.start.character], [0, 10]);
  assert.strictEqual(byId.QP003.severity, vscode.DiagnosticSeverity.Information, 'compiled-out code is info');
  assert.ok((byId.QP003.tags || []).includes(vscode.DiagnosticTag.Unnecessary), 'compiled-out code is faded');

  // 2. The engine's exact fix is offered as the preferred quick fix, and applying it clears the error
  const actions = await vscode.commands.executeCommand('vscode.executeCodeActionProvider', doc.uri, byId.QP043.range);
  const fix = actions.find(a => a.title === 'Use CLOCK_MONOTONIC');
  assert.ok(fix && fix.isPreferred, 'preferred engine fix: ' + actions.map(a => a.title).join(' | '));
  assert.ok(await vscode.workspace.applyEdit(fix.edit));
  assert.match(doc.getText(), /clock_gettime\(CLOCK_MONOTONIC, &t\)/);
  await diagnosticsFor(doc.uri, d => !d.some(x => idOf(x) === 'QP043') && d.some(x => idOf(x) === 'QP002'));

  // 3. Editing updates diagnostics (debounced)
  const edit = new vscode.WorkspaceEdit();
  edit.delete(doc.uri, new vscode.Range(0, 0, 1, 0));
  await vscode.workspace.applyEdit(edit);
  await diagnosticsFor(doc.uri, d => !d.some(x => idOf(x) === 'QP002'));
  console.log('qnxport VS Code integration: all checks passed');
}

module.exports = { run };
