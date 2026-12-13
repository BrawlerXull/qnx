// Tests run against BOTH engines: the native CLI and the WebAssembly build.
const test = require('node:test');
const assert = require('node:assert');
const path = require('path');
const { execFileSync } = require('child_process');

const BIN = path.join(__dirname, '../native/build/qnxport');
const WASM = path.join(__dirname, '../native/build/qnxport-wasm.js');
const FIX = path.join(__dirname, 'fixtures');

function nativeScanText(text, name = 'x.c') {
  let out;
  try { out = execFileSync(BIN, ['scan', '--stdin', `--filename=${name}`, '--format=json'], { input: text }); }
  catch (e) { if (e.status !== 1) throw e; out = e.stdout; } // exit 1 = errors found
  return JSON.parse(out).findings;
}
function nativeScanDir(dir) {
  try { return JSON.parse(execFileSync(BIN, ['scan', dir, '--format=json'])); }
  catch (e) { return JSON.parse(e.stdout); } // exit 1 when errors are found
}

let wasm;
async function wasmScanText(text, name = 'x.c') {
  if (!wasm) wasm = await require(WASM)();
  const s = v => { const n = wasm.lengthBytesUTF8(v) + 1, p = wasm._malloc(n); wasm.stringToUTF8(v, p, n); return p; };
  const t = s(text), f = s(name);
  const r = wasm._qp_scan(t, f);
  const out = JSON.parse(wasm.UTF8ToString(r));
  wasm._qp_free(r); wasm._free(t); wasm._free(f);
  return out.findings;
}

const brief = fs => fs.map(f => `${f.line + 1}:${f.ruleId}:${f.severity}`);

const CASES = [
  ['Linux headers are errors', '#include <sys/epoll.h>\n#include <linux/if.h>\n', ['1:QP002:error', '2:QP001:error']],
  ['comments and strings are ignored', '// #include <sys/epoll.h>\n/* epoll_wait( */\nputs("epoll_wait(");\n', []],
  ['/proc paths inside strings are found', 'f = fopen("/proc/self/exe", "r");\n', ['1:QP040:warning']],
  ['raw strings are understood', 'const char *p = R"x(/proc/meminfo)x";\n', ['1:QP040:warning']],
  ['code under #ifdef __linux__ is compiled out', '#if defined(__linux__)\n#include <sys/epoll.h>\n#endif\n', ['1:QP050:info', '2:QP002:info']],
  ['#else of a Linux branch is live on QNX', '#ifdef __linux__\n#else\n#include <sys/prctl.h>\n#endif\n#ifdef __QNX__\n#endif\n', ['3:QP003:error']],
  ['#ifndef __linux__ is live on QNX', '#ifndef __linux__\nint x = epoll_wait(0,0,0,0);\n#endif\n', ['2:QP021:warning']],
  ['#error reached on QNX', '#if defined(_WIN32)\n#elif defined(__APPLE__)\n#else\n#error "unsupported"\n#endif\n', ['4:QP051:error']],
  ['#error not reached when QNX has a branch', '#if defined(__linux__)\n#elif defined(__QNX__)\n#else\n#error "unsupported"\n#endif\n', []],
  ['#error under unknown condition is a warning', '#if HAVE_FOO\n#elif defined(__APPLE__)\n#else\n#error "no"\n#endif\n', ['4:QP051:warning']],
  ['__has_include of a missing header is false', '#if __has_include(<sys/epoll.h>)\nint y = epoll_wait(0,0,0,0);\n#endif\n#ifdef __QNX__\n#endif\n', ['2:QP021:info']],
  ['member calls are not flagged', 'int a = obj.clone(); int b = p->clone(); int c = clone(f, s, 0, 0);\n', ['1:QP026:warning']],
  ['Linux-only flags guarded by #ifdef FLAG are compiled out', '#ifdef MAP_POPULATE\nint f = MAP_POPULATE;\n#endif\n', ['2:QP027:info']],
  ['syscall(SYS_x) is an error', 'long t = syscall(SYS_gettid);\n', ['1:QP020:error']],
  ['macro bodies are scanned', '#define WAIT(fd) epoll_wait(fd, 0, 0, 0)\n', ['1:QP021:warning']],
  ['line splices keep directives together', '#if defined(_WIN32) || \\\n    defined(__APPLE__)\n#else\n#error "x"\n#endif\n', ['4:QP051:error']],
  ['SYS_* macros are undefined on QNX', '#if defined(USE_SYSCALL) && defined(SYS_write)\nlong r = syscall(SYS_write, 1, b, n);\n#endif\n', ['2:QP020:info']],
  ['project platform macros (NGX_LINUX) are false on QNX', '#if (NGX_LINUX)\nlong t = syscall(SYS_gettid);\n#endif\n', ['2:QP020:info']],
  ['feature macros (HAVE_SYS_EPOLL_H) are false on QNX', '#ifdef HAVE_SYS_EPOLL_H\n#include <sys/epoll.h>\n#endif\n', ['2:QP002:info']],
  ['#ifndef of a platform macro is live', '#ifndef NGX_LINUX\n#include <sys/prctl.h>\n#endif\n', ['2:QP003:error']],
  ['QNX-named macros are never guessed', '#ifdef HAVE_QNX_EPOLL\n#include <sys/epoll.h>\n#endif\n', ['2:QP002:error']],
  ['qnxport-ignore on the same line', '#include <sys/epoll.h> // qnxport-ignore\n', []],
  ['qnxport-ignore-next-line with a rule id', '// qnxport-ignore-next-line QP002\n#include <sys/epoll.h>\n#include <sys/prctl.h>\n', ['3:QP003:error']],
  ['ignore with a different rule id keeps the finding', '#include <sys/epoll.h> // qnxport-ignore QP040\n', ['1:QP002:error']],
  ['ignore-begin/end region', '// qnxport-ignore-begin\n#include <sys/epoll.h>\n// qnxport-ignore-end\n#include <sys/prctl.h>\n', ['4:QP003:error']],
  ['ignore-file', '/* qnxport-ignore-file */\n#include <sys/epoll.h>\n#include <sys/prctl.h>\n', []],
];

for (const [name, src, expected] of CASES) {
  test(`native: ${name}`, () => assert.deepStrictEqual(brief(nativeScanText(src)), expected));
  test(`wasm:   ${name}`, async () => assert.deepStrictEqual(brief(await wasmScanText(src)), expected));
}

test('UTF-16 columns (matches VS Code)', async () => {
  const src = 'const char *s = "é😀"; f = fopen("/proc/stat", "r");\n';
  const [n] = nativeScanText(src);
  const [w] = await wasmScanText(src);
  assert.strictEqual(n.col, src.indexOf('"/proc'));
  assert.strictEqual(w.col, n.col);
});

test('project: libsocket, pthread, make', () => {
  const s = nativeScanDir(path.join(FIX, 'linuxy'));
  const ids = s.findings.map(f => f.ruleId);
  assert.ok(ids.includes('QP060'));
  assert.ok(ids.includes('QP061'));
  assert.strictEqual(s.buildSystem, 'make');
});

test('project: CMake UNIX-AND-NOT-APPLE, old config.sub', () => {
  const s = nativeScanDir(path.join(FIX, 'platform'));
  const ids = s.findings.map(f => f.ruleId);
  assert.ok(ids.includes('QP062'));
  assert.ok(ids.includes('QP063'));
  assert.strictEqual(s.buildSystem, 'cmake');
});

test('fixture: native and wasm agree file-by-file', async () => {
  const fs = require('fs');
  for (const f of ['linuxy/server.c', 'platform/detect.c']) {
    const text = fs.readFileSync(path.join(FIX, f), 'utf8');
    assert.deepStrictEqual(brief(await wasmScanText(text)), brief(nativeScanText(text)));
  }
});

test('platform-specific files are downgraded', async () => {
  for (const name of ['src/unix/linux.c', 'src/ae_epoll.c', 'os/ngx_darwin_config.h', 'msvc_compat/stdint.h']) {
    const fs = nativeScanText('#include <sys/epoll.h>\n', name);
    assert.strictEqual(fs[0].severity, 'info', name);
    assert.strictEqual(fs[0].why, 'platform-file', name);
    assert.deepStrictEqual(brief(await wasmScanText('#include <sys/epoll.h>\n', name)), brief(fs));
  }
  assert.strictEqual(nativeScanText('#include <sys/epoll.h>\n', 'src/qnx_linux_compat.c')[0].severity, 'error');
  assert.strictEqual(nativeScanText('#include <sys/epoll.h>\n', 'src/window.c')[0].severity, 'error');
});

test('.qnxportignore excludes paths', () => {
  const fs = require('fs'), os = require('os');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'qp-'));
  fs.mkdirSync(path.join(d, 'vendor/lib'), { recursive: true });
  fs.mkdirSync(path.join(d, 'src'));
  fs.writeFileSync(path.join(d, 'vendor/lib/a.c'), '#include <sys/epoll.h>\n');
  fs.writeFileSync(path.join(d, 'src/b.c'), '#include <sys/epoll.h>\n');
  fs.writeFileSync(path.join(d, 'src/gen_c.c'), '#include <sys/epoll.h>\n');
  fs.writeFileSync(path.join(d, '.qnxportignore'), '# vendored\nvendor/\n*gen_*.c\n');
  const s = nativeScanDir(d);
  assert.deepStrictEqual(s.findings.map(f => f.file), ['src/b.c']);
  assert.strictEqual(s.filesScanned, 1);
  fs.rmSync(d, { recursive: true });
});
