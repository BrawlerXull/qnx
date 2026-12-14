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
  // ---- rules verified against QNX SDP 8.0 headers (tools/verify)
  ['inotify and malloc.h exist on QNX: not flagged', '#include <sys/inotify.h>\n#include <malloc.h>\nstruct mallinfo m;\n', []],
  ['any syscall() is an error (QNX has none)', 'long r = syscall(n, a);\n', ['1:QP020:error']],
  ['new missing headers', '#include <sys/random.h>\n#include <error.h>\n#include <asm/types.h>\n#include <systemd/sd-daemon.h>\n',
    ['1:QP018:error', '2:QP014:error', '3:QP001:error', '4:QP017:error']],
  ['getentropy/arc4random are missing on QNX 8.0', 'getentropy(b, 16); arc4random_buf(b, 16);\n', ['1:QP024:warning', '1:QP024:warning']],
  ['memfd/dup3/preadv', 'int a = memfd_create("x", 0); dup3(1, 2, 0); preadv(f, v, 1, 0);\n', ['1:QP028:warning', '1:QP034:warning', '1:QP035:warning']],
  ['Linux-only clock ids', 'clock_gettime(CLOCK_BOOTTIME, &t);\n', ['1:QP043:error']],
  ['d_type and domainname members', 'if (e->d_type == DT_DIR) {}\nputs(u.domainname);\n', ['1:QP047:error', '1:QP047:error', '2:QP048:error']],
  ['sun_path with 108', 'strncpy(a.sun_path, p, 108);\n', ['1:QP046:warning']],
  ['sun_path with sizeof is fine', 'strncpy(a.sun_path, p, sizeof(a.sun_path) - 1);\n', []],
  ['socket call without <sys/socket.h>', '#include <stdio.h>\nint s = socket(AF_INET, SOCK_STREAM, 0);\n', ['2:QP044:warning']],
  ['socket call with <sys/socket.h>', '#include <sys/socket.h>\nint s = socket(AF_INET, SOCK_STREAM, 0);\n', []],
  ['socket call with a local header is lower confidence', '#include "net.h"\nint s = socket(AF_INET, SOCK_STREAM, 0);\n', ['2:QP044:info']],
  ['QNX 7 io-pkt in strings', 'system("slay io-pkt-v6-hc");\n', ['1:QP049:warning']],
  ['FD_SET is info (FD_SETSIZE 256)', 'FD_SET(fd, &rd);\n', ['1:QP045:info']],
  ['qnxport-ignore on the same line', '#include <sys/epoll.h> // qnxport-ignore\n', []],
  ['qnxport-ignore-next-line with a rule id', '// qnxport-ignore-next-line QP002\n#include <sys/epoll.h>\n#include <sys/prctl.h>\n', ['3:QP003:error']],
  ['ignore with a different rule id keeps the finding', '#include <sys/epoll.h> // qnxport-ignore QP040\n', ['1:QP002:error']],
  ['ignore-begin/end region', '// qnxport-ignore-begin\n#include <sys/epoll.h>\n// qnxport-ignore-end\n#include <sys/prctl.h>\n', ['4:QP003:error']],
  ['ignore-file', '/* qnxport-ignore-file */\n#include <sys/epoll.h>\n#include <sys/prctl.h>\n', []],
  ['#ifdef HAVE_X guards are feature checks (info)', '#ifdef HAVE_EVENT_FD\n#include <sys/eventfd.h>\n#endif\n', ['2:QP006:info']],
  ['#if defined(HAVE_X) && … is a feature check', '#if defined(HAVE_BACKTRACE) && FOO\n#include <execinfo.h>\n#endif\n', ['2:QP009:info']],
  ['the #else of a feature check is live', '#ifdef HAVE_EPOLL_SOMETHING_ELSE\n#else\n#include <sys/epoll.h>\n#endif\n', ['3:QP002:error']],
  ['#ifndef HAVE_X is not a guard', '#ifndef HAVE_EVENT_FD\n#include <sys/eventfd.h>\n#endif\n', ['2:QP006:error']],
  ['a macro naming the same feature guards it', '#if defined(JEMALLOC_MADVISE_DONTDUMP)\nmadvise(p, n, MADV_DONTDUMP);\n#endif\n', ['2:QP027:info']],
  ['an unrelated macro does not', '#ifdef FEATURE_FOO\nmadvise(p, n, MADV_DONTDUMP);\n#endif\n', ['2:QP027:error']],
  ['project headers in <> lower QP044 confidence (nginx style)', '#include <ngx_config.h>\nint s = socket(AF_INET, SOCK_STREAM, 0);\n', ['2:QP044:info']],
  ['QNX 6 PCI API and QNX 4 calls are errors', '#include <hw/pci.h>\nint h = pci_attach(0);\nqnx_spawn(0);\nMsgKeyData(0, 0, 0, 0, 0);\n', ['1:QP080:error', '2:QP080:error', '3:QP081:error', '4:QP082:error']],
  ['QNX 4 code under !__QNXNTO__ is compiled out', '#if defined(__QNX__) && !defined(__QNXNTO__)\n#include <sys/kernel.h>\n#endif\n', ['2:QP081:info']],
  ['io-pkt drivers in strings', 'char *d = "devnp-e1000.so";\n', ['1:QP049:warning']],
    ['<sys/syscall.h> and sysinfo()/get_nprocs() calls', '#include <sys/syscall.h>\nint n = get_nprocs();\nsysinfo(&si);\n', ['1:QP020:error', '2:QP004:error', '3:QP004:error']],
  // Found porting Valkey 9.2 (examples/valkey)
  ['_XOPEN_SOURCE with no value; strict macro hides QNX extensions', '#define _XOPEN_SOURCE\n', ['1:QP090:info', '1:QP083:error']],
  ['_XOPEN_SOURCE 700 with _QNX_SOURCE is fine', '#define _XOPEN_SOURCE 700\n#define _QNX_SOURCE\n', []],
  ['IOV_MAX, struct timezone, FD_SETSIZE, bzero', 'struct iovec v[IOV_MAX];\nstruct timezone tz;\nint ok = n < FD_SETSIZE;\nvoid z(char *p) { bzero(p, 4); }\n',
    ['1:QP084:error', '2:QP088:warning', '3:QP089:warning', '4:QP086:warning']],
  ['own FD_SETSIZE is respected', '#define FD_SETSIZE 4096\nint ok = n < FD_SETSIZE;\n', []],
  ['names QNX headers already use', 'struct malloc_stats { int n; };\nstatic unsigned bswap32(unsigned x) { return x; }\nunsigned y = bswap32(1);\n',
    ['1:QP085:error', '2:QP085:error']],
  ['MIN() relied on from <sys/param.h>', '#include <sys/param.h>\nint m = MIN(1, 2);\n', ['2:QP087:warning']],
  ['MIN() defined locally', '#include <sys/param.h>\n#define MIN(a,b) ((a)<(b)?(a):(b))\nint m = MIN(1, 2);\n', []],
  ['fork() with a mutex held', 'void d(void) { pthread_mutex_lock(&m); if (fork() == 0) {} }\n', ['1:QP091:warning']],
  ['fork() with pthread_atfork() handlers', 'void d(void) { pthread_atfork(a, b, c); pthread_mutex_lock(&m); fork(); }\n', []],
  ['sysconf(_SC_PHYS_PAGES) builds but returns -1 on QNX', 'long p = sysconf(_SC_PHYS_PAGES);\n#ifdef _SC_PHYS_PAGES\n#endif\n', ['1:QP070:warning']],
    ['system headers alone do not', '#include <stdio.h>\n#include <netinet/in.h>\nint s = socket(AF_INET, SOCK_STREAM, 0);\n', ['3:QP044:warning']],
  // Found by the qnx-ports evaluation (docs/EVAL.md)
  ['<pty.h>, <elf.h>, <endian.h>; quoted project headers are left alone', '#include <pty.h>\n#include <elf.h>\n#include <endian.h>\n#include "util.h"\n',
    ['1:QP005:error', '2:QP010:error', '3:QP052:error']],
  ['struct timeval with only <time.h>', '#include <time.h>\nstruct timeval tv;\n', ['2:QP054:warning']],
  ['struct timeval with <sys/time.h>', '#include <sys/time.h>\nstruct timeval tv;\n', []],
  ['SOL_TCP, IP_PKTINFO, SA_RESTART', 'int s = SOL_TCP;\nint p = IP_PKTINFO;\nint f = SA_RESTART;\n', ['1:QP027:error', '2:QP027:error', '3:QP071:error']],
  ['own SA_RESTART fallback is respected', '#ifndef SA_RESTART\n#define SA_RESTART 0\n#endif\nint f = SA_RESTART;\n', []],
  ['Unix platform list without QNX', '#if defined(__APPLE__) || defined(__FreeBSD__)\n#include <unistd.h>\n#endif\n', ['1:QP053:info']],
  ['platform list that covers __unix__', '#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__unix__)\n#endif\n', []],
  ['C function min() clashes with the <stdlib.h> macro', '#include <stdlib.h>\nstatic int min(int a, int b) { return a < b ? a : b; }\n', ['2:QP085:error']],
];

const SKIP_WASM = !!process.env.QNXPORT_SKIP_WASM;
for (const [name, src, expected] of CASES) {
  test(`native: ${name}`, () => assert.deepStrictEqual(brief(nativeScanText(src)), expected));
  test(`wasm:   ${name}`, { skip: SKIP_WASM }, async () => assert.deepStrictEqual(brief(await wasmScanText(src)), expected));
}

test('UTF-16 columns (matches VS Code)', { skip: SKIP_WASM }, async () => {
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

test('fixture: native and wasm agree file-by-file', { skip: SKIP_WASM }, async () => {
  const fs = require('fs');
  for (const f of ['linuxy/server.c', 'platform/detect.c']) {
    const text = fs.readFileSync(path.join(FIX, f), 'utf8');
    assert.deepStrictEqual(brief(await wasmScanText(text)), brief(nativeScanText(text)));
  }
});

test('platform-specific files are downgraded', { skip: SKIP_WASM }, async () => {
  for (const name of ['src/unix/linux.c', 'src/ae_epoll.c', 'os/ngx_darwin_config.h', 'msvc_compat/stdint.h']) {
    const fs = nativeScanText('#include <sys/epoll.h>\n', name);
    assert.strictEqual(fs[0].severity, 'info', name);
    assert.strictEqual(fs[0].why, 'platform-file', name);
    assert.deepStrictEqual(brief(await wasmScanText('#include <sys/epoll.h>\n', name)), brief(fs));
  }
  assert.strictEqual(nativeScanText('#include <sys/epoll.h>\n', 'src/qnx_linux_compat.c')[0].severity, 'error');
  assert.strictEqual(nativeScanText('#include <sys/epoll.h>\n', 'src/window.c')[0].severity, 'error');
});

test('project: MIN() from a <sys/param.h> included by another header', () => {
  const fs = require('fs'), os = require('os');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'qp-'));
  fs.writeFileSync(path.join(d, 'config.h'), '#include <sys/param.h>\n');
  fs.writeFileSync(path.join(d, 'a.c'), '#include "config.h"\nint m(int a, int b) { return MIN(a, b); }\n');
  fs.writeFileSync(path.join(d, 'b.c'), '#define MIN(a,b) a\nint n = MIN(1, 2);\n');
  const s = nativeScanDir(d);
  assert.deepStrictEqual(s.findings.map(f => `${f.file}:${f.line + 1}:${f.ruleId}`), ['a.c:2:QP087']);
  fs.writeFileSync(path.join(d, 'util.h'), '#define MAX(a,b) a\n#define MIN(a,b) b\n');
  assert.deepStrictEqual(nativeScanDir(d).findings, []);
  fs.rmSync(d, { recursive: true });
});

test('fix: info findings only when their rule is named', () => {
  const fs = require('fs'), os = require('os');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'qp-'));
  fs.writeFileSync(path.join(d, 'f.h'), '#define _XOPEN_SOURCE\n');
  const all = execFileSync(BIN, ['fix', d]).toString();
  assert.match(all, /\+#define _XOPEN_SOURCE 700/);
  assert.doesNotMatch(all, /_QNX_SOURCE/);
  const named = execFileSync(BIN, ['fix', d, '--rule=QP090']).toString();
  assert.match(named, /\+#define _QNX_SOURCE/);
  fs.rmSync(d, { recursive: true });
});

test('project: dependencies that qnx-ports already ported', () => {
  const fs = require('fs'), os = require('os');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'qp-'));
  fs.mkdirSync(path.join(d, 'deps/lua'), { recursive: true });
  fs.mkdirSync(path.join(d, 'deps/memory'), { recursive: true });  // a common word: not trusted from a directory name
  fs.writeFileSync(path.join(d, 'CMakeLists.txt'), 'project(myapp C)\nfind_package(ZLIB REQUIRED)\npkg_check_modules(UV REQUIRED libuv>=1.40)\n');
  fs.writeFileSync(path.join(d, 'Makefile'), 'LDLIBS = -lm -lzstd -lpthread\n');
  fs.writeFileSync(path.join(d, 'a.c'), 'int main(void){return 0;}\n');
  const s = nativeScanDir(d);
  assert.deepStrictEqual(s.qnxPorts.map(p => `${p.port}:${p.via}`).sort(),
    ['libuv:pkg-config libuv', 'lua:deps/lua/', 'zlib:find_package(ZLIB)', 'zstd:-lzstd']);
  assert.ok(s.qnxPorts.every(p => !p.self && p.url.startsWith('https://github.com/qnx-ports/build-files/tree/')));
  fs.writeFileSync(path.join(d, 'CMakeLists.txt'), 'project(CURL C)\n');
  assert.deepStrictEqual(nativeScanDir(d).qnxPorts.filter(p => p.self).map(p => p.port), ['curl']);
  fs.rmSync(d, { recursive: true });
});

test('lsp: diagnostics as you type and the engine fixes as quick fixes', async () => {
  const { spawn } = require('child_process');
  const p = spawn(BIN, ['lsp']);
  let buf = Buffer.alloc(0);
  const msgs = [], waiters = [];
  p.stdout.on('data', d => {
    buf = Buffer.concat([buf, d]);
    for (;;) {
      const h = buf.indexOf('\r\n\r\n');
      if (h < 0) break;
      const n = +/Content-Length: (\d+)/i.exec(buf.slice(0, h).toString())[1];
      if (buf.length < h + 4 + n) break;
      msgs.push(JSON.parse(buf.slice(h + 4, h + 4 + n).toString()));
      buf = buf.slice(h + 4 + n);
      waiters.splice(0).forEach(w => w());
    }
  });
  const send = o => { const b = JSON.stringify({ jsonrpc: '2.0', ...o }); p.stdin.write(`Content-Length: ${Buffer.byteLength(b)}\r\n\r\n${b}`); };
  const until = async pred => { for (;;) { const m = msgs.find(pred); if (m) return m; await new Promise(r => waiters.push(r)); } };
  const uri = 'file:///tmp/a%20b/x.c';
  send({ id: 1, method: 'initialize', params: {} });
  assert.strictEqual((await until(m => m.id === 1)).result.capabilities.textDocumentSync.change, 1);
  send({ method: 'textDocument/didOpen', params: { textDocument: { uri, languageId: 'c', version: 1, text: '// é\n#include <sys/epoll.h>\nint t = CLOCK_BOOTTIME;\n' } } });
  const pub = await until(m => m.method === 'textDocument/publishDiagnostics');
  assert.deepStrictEqual(pub.params.diagnostics.map(d => [d.code, d.severity, d.range.start.line, d.range.start.character]),
    [['QP002', 1, 1, 10], ['QP043', 1, 2, 8]]);
  send({ id: 2, method: 'textDocument/codeAction', params: { textDocument: { uri }, range: pub.params.diagnostics[1].range, context: { diagnostics: pub.params.diagnostics } } });
  const actions = (await until(m => m.id === 2)).result;
  assert.deepStrictEqual(actions.map(a => [a.title, a.edit.changes[uri][0].newText]), [['Use CLOCK_MONOTONIC', 'CLOCK_MONOTONIC']]);
  send({ method: 'textDocument/didChange', params: { textDocument: { uri, version: 2 }, contentChanges: [{ text: 'int ok;\n' }] } });
  await until(m => m.method === 'textDocument/publishDiagnostics' && m.params.diagnostics.length === 0);
  send({ id: 3, method: 'shutdown' });
  await until(m => m.id === 3);
  send({ method: 'exit' });
  assert.strictEqual(await new Promise(r => p.on('exit', r)), 0);
});

test('init --qnx-ports: a recipe in the qnx-ports/build-files layout, with the flags the scan found', () => {
  const fs = require('fs'), os = require('os');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'qp-'));
  const src = path.join(d, 'netd'), out = path.join(d, 'recipe');
  fs.mkdirSync(src);
  fs.writeFileSync(path.join(src, 'CMakeLists.txt'), 'project(netd C)\nfind_package(ZLIB)\nadd_executable(netd main.c)\n');
  fs.writeFileSync(path.join(src, 'main.c'), '#define _XOPEN_SOURCE 700\n#include <sys/socket.h>\nint main(void){return socket(0,0,0);}\n');
  execFileSync(BIN, ['init', src, '--qnx-ports=' + out]);
  const files = ['Makefile', 'common.mk', 'nto-aarch64-le/Makefile', 'nto-x86_64-o/Makefile', 'qnx.nto.toolchain.cmake', 'README.md'];
  for (const f of files) assert.ok(fs.existsSync(path.join(out, f)), f);
  const mk = fs.readFileSync(path.join(out, 'common.mk'), 'utf8');
  assert.match(mk, /^NAME=netd$/m);
  assert.match(mk, /CFLAGS \+= \$\(FLAGS\) -D_QNX_SOURCE/);
  assert.match(mk, /LDFLAGS \+= -Wl,--build-id=md5 -lsocket/);
  assert.match(mk, /cmake \$\(CMAKE_ARGS\) \$\(QNX_PROJECT_ROOT\)/);
  const readme = fs.readFileSync(path.join(out, 'README.md'), 'utf8');
  assert.match(readme, /make -C build-files\/ports\/zlib install/);
  assert.match(readme, /no `install\(\)` rules/);
  assert.ok(!fs.existsSync(path.join(src, '.qnxport.json')), 'the project itself is left alone');
  // an edited file (marker removed) is kept; generated ones are refreshed
  fs.writeFileSync(path.join(out, 'common.mk'), 'mine\n');
  execFileSync(BIN, ['init', src, '--qnx-ports=' + out]);
  assert.strictEqual(fs.readFileSync(path.join(out, 'common.mk'), 'utf8'), 'mine\n');
  fs.rmSync(d, { recursive: true });
});

test('project: configure checks for libsocket functions fail on QNX (silent feature loss)', () => {
  const fs = require('fs'), os = require('os');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'qp-'));
  fs.writeFileSync(path.join(d, 'CMakeLists.txt'),
    'project(n C)\ninclude(CheckSymbolExists)\ncheck_symbol_exists(recvmsg "sys/socket.h" HAVE_RECVMSG)\ncheck_function_exists(getifaddrs HAVE_IFADDRS)\n');
  fs.writeFileSync(path.join(d, 'configure.ac'), 'AC_INIT([n],[1])\nAC_CHECK_FUNCS([strlcpy inet_pton])\n');
  fs.writeFileSync(path.join(d, 'a.c'), 'int x;\n');
  const f = nativeScanDir(d).findings.filter(x => x.ruleId === 'QP067');
  assert.deepStrictEqual(f.map(x => `${x.file}:${x.line + 1}:${x.note}`),
    ['CMakeLists.txt:3:checked here without libsocket: recvmsg, getifaddrs', 'configure.ac:2:checked here without libsocket: inet_pton']);
  const diff = execFileSync(BIN, ['fix', d]).toString();
  assert.match(diff, /\+  list\(APPEND CMAKE_REQUIRED_LIBRARIES socket\)/);
  // already handled anywhere in the project: quiet
  fs.writeFileSync(path.join(d, 'qnx.cmake'), 'list(APPEND CMAKE_REQUIRED_LIBRARIES socket)\n');
  assert.deepStrictEqual(nativeScanDir(d).findings.filter(x => x.ruleId === 'QP067'), []);
  fs.rmSync(d, { recursive: true });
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

test('project: inotify needs libfsnotify', () => {
  const fs = require('fs'), os = require('os');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'qp-'));
  fs.writeFileSync(path.join(d, 'w.c'), '#include <sys/inotify.h>\nint main(void){return inotify_init();}\n');
  fs.writeFileSync(path.join(d, 'CMakeLists.txt'), 'add_executable(w w.c)\n');
  assert.ok(nativeScanDir(d).findings.some(f => f.ruleId === 'QP065'));
  fs.writeFileSync(path.join(d, 'CMakeLists.txt'), 'add_executable(w w.c)\ntarget_link_libraries(w fsnotify)\n');
  assert.ok(!nativeScanDir(d).findings.some(f => f.ruleId === 'QP065'));
  fs.rmSync(d, { recursive: true });
});

test('every rule has an id, title, suggestion and a unique id', () => {
  const rules = JSON.parse(execFileSync(BIN, ['rules', '--json']));
  const ids = new Set();
  for (const r of rules) {
    assert.match(r.id, /^QP\d{3}$/);
    assert.ok(r.title && r.suggestion, r.id);
    assert.ok(!ids.has(r.id), 'duplicate ' + r.id);
    ids.add(r.id);
  }
  assert.ok(rules.length >= 50);
});

test('fix: diff applies with git, --write is idempotent and clears the errors', () => {
  const fs = require('fs'), os = require('os');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'qp-'));
  fs.writeFileSync(path.join(d, 'CMakeLists.txt'), 'cmake_minimum_required(VERSION 3.16)\nproject(demo\n  LANGUAGES C)\nadd_executable(demo main.c)\n');
  fs.writeFileSync(path.join(d, 'main.c'), [
    '#ifndef DEMO_H', '#include <time.h>', '#include <sys/vfs.h>', '#include <netinet/in.h>', '',
    'int main(void) {', '  struct timespec ts;', '  clock_gettime(CLOCK_BOOTTIME, &ts);',
    '#ifdef CLOCK_MONOTONIC_RAW', '  clock_gettime(CLOCK_MONOTONIC_RAW, &ts);', '#endif',
    '  return socket(AF_INET, SOCK_STREAM, 0);', '}', '#endif', ''].join('\n'));
  const diff = execFileSync(BIN, ['fix', d, '--no-color'], { stdio: ['ignore', 'pipe', 'ignore'] }).toString();
  assert.match(diff, /\+#include <sys\/statvfs.h>/);
  assert.match(diff, /\+  clock_gettime\(CLOCK_MONOTONIC, &ts\);/);
  assert.match(diff, /\+  link_libraries\(socket\)/);
  assert.doesNotMatch(diff, /-  clock_gettime\(CLOCK_MONOTONIC_RAW/, 'guarded code is left alone');
  execFileSync('git', ['apply', '--check', '-'], { cwd: d, input: diff });

  execFileSync(BIN, ['fix', d, '--write'], { stdio: 'ignore' });
  const main = fs.readFileSync(path.join(d, 'main.c'), 'utf8');
  assert.match(main, /#include <netinet\/in.h>\n#include <sys\/socket.h>\n/, 'include goes after the last one, inside the guard');
  const after = nativeScanDir(d).findings.filter(f => f.severity !== 'info');
  assert.deepStrictEqual(after.map(f => f.ruleId), []);
  const again = execFileSync(BIN, ['fix', d], { stdio: ['ignore', 'pipe', 'ignore'] }).toString();
  assert.strictEqual(again, '');
  fs.rmSync(d, { recursive: true });
});

test('fixes are exported with editor positions (wasm) and in SARIF', { skip: SKIP_WASM }, async () => {
  const src = 'int f(void){ struct timespec t; return clock_gettime(CLOCK_BOOTTIME, &t); }\n';
  const w = (await wasmScanText(src, 'a.c')).find(f => f.ruleId === 'QP043');
  assert.deepStrictEqual(w.fixes, [{ label: 'Use CLOCK_MONOTONIC', file: 'a.c', line: 0, col: src.indexOf('CLOCK_BOOTTIME'), endLine: 0, endCol: src.indexOf('CLOCK_BOOTTIME') + 14, text: 'CLOCK_MONOTONIC' }]);
  const sarif = JSON.parse(require('child_process').spawnSync(BIN, ['scan', '--stdin', '--filename=a.c', '--format=sarif'], { input: src }).stdout.toString());
  const r = sarif.runs[0].results.find(x => x.ruleId === 'QP043');
  assert.strictEqual(r.fixes[0].artifactChanges[0].replacements[0].insertedContent.text, 'CLOCK_MONOTONIC');
});

test('report: readiness score, markdown and a self-contained HTML page', () => {
  const fs = require('fs'), os = require('os');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'qp-'));
  fs.writeFileSync(path.join(d, 'a.c'), '#include <sys/epoll.h>\n');
  fs.writeFileSync(path.join(d, 'b.c'), '#include <stdio.h>\n');
  const out = execFileSync(BIN, ['report', d]).toString();
  assert.match(out, /QNX readiness 50%/);
  const html = fs.readFileSync(path.join(d, 'QNX_PORTING.html'), 'utf8');
  assert.match(html, /^<!DOCTYPE html>/);
  assert.match(html, /50%<\/b>/);
  assert.match(html, /<mark>sys\/epoll.h<\/mark>/);
  assert.doesNotMatch(html, /<(script|link)\b|https?:\/\/(?!www\.qnx\.com)/, 'no scripts or external assets');
  assert.match(fs.readFileSync(path.join(d, 'QNX_PORTING.md'), 'utf8'), /\*\*50%\*\*/);
  const json = JSON.parse(require('child_process').spawnSync(BIN, ['scan', d, '--format=json']).stdout);
  assert.deepStrictEqual(json.readiness, { score: 50, filesWithErrors: 1, autoFixable: 0, manual: 1 });
  fs.rmSync(d, { recursive: true });
});

test('mcp: handshake, tools, a scan and errors over JSON-RPC', () => {
  const msgs = [
    { jsonrpc: '2.0', id: 1, method: 'initialize', params: { protocolVersion: '2025-06-18', capabilities: {}, clientInfo: { name: 't', version: '1' } } },
    { jsonrpc: '2.0', method: 'notifications/initialized' },
    { jsonrpc: '2.0', id: 'two', method: 'tools/list' },
    { jsonrpc: '2.0', id: 3, method: 'tools/call', params: { name: 'qnx_check_code', arguments: { code: '#include <sys/epoll.h>\n// ✓ 😀\n', filename: 'x.c' } } },
    { jsonrpc: '2.0', id: 4, method: 'tools/call', params: { name: 'qnx_explain_rule', arguments: { rule_id: 'QP043' } } },
    { jsonrpc: '2.0', id: 5, method: 'tools/call', params: { name: 'qnx_explain_rule', arguments: {} } },
    { jsonrpc: '2.0', id: 6, method: 'nope' },
  ];
  const out = execFileSync(BIN, ['mcp'], { input: msgs.map(m => JSON.stringify(m)).join('\n') + '\n' }).toString();
  const res = out.trim().split('\n').map(l => JSON.parse(l));
  assert.deepStrictEqual(res.map(r => r.id), [1, 'two', 3, 4, 5, 6], 'one reply per request, none for notifications');
  assert.strictEqual(res[0].result.serverInfo.name, 'qnxport');
  const names = res[1].result.tools.map(t => t.name);
  for (const n of ['qnx_scan', 'qnx_check_code', 'qnx_fix', 'qnx_build', 'qnx_run', 'qnx_target', 'qnx_target_exec']) assert.ok(names.includes(n), n);
  for (const t of res[1].result.tools) assert.strictEqual(t.inputSchema.type, 'object');
  assert.match(res[2].result.content[0].text, /QP002/);
  assert.strictEqual(res[2].result.isError, false);
  assert.match(res[3].result.content[0].text, /CLOCK_MONOTONIC/);
  assert.strictEqual(res[4].result.isError, true);
  assert.strictEqual(res[5].error.code, -32601);
});

test('project: QNX 8.0 dropped 32-bit targets and the _cpp variant', () => {
  const fs = require('fs'), os = require('os');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'qp-'));
  fs.writeFileSync(path.join(d, 'm.c'), 'int main(void){return 0;}\n');
  fs.writeFileSync(path.join(d, 'Makefile'), 'A=qcc -Vgcc_ntoarmv7le\nB=q++ -Vgcc_ntox86_cpp\nC=qcc -Vgcc_ntox86_64\nD=q++ -Vgcc_ntoaarch64le_cxx\nE=q++ -Vgcc_ntoaarch64le_gpp\n');
  assert.deepStrictEqual(nativeScanDir(d).findings.filter(f => f.ruleId === 'QP066').map(f => f.line + 1), [1, 2]);
  fs.rmSync(d, { recursive: true });
});

test('evaluation rules: fixes, regcomp without libregex, CMake platform lists', () => {
  const fs = require('fs'), os = require('os');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'qp-'));
  fs.writeFileSync(path.join(d, 'x.c'), '#include <pty.h>\n#include <elf.h>\n#include <time.h>\nstruct timeval tv;\nint s = SOL_TCP;\n');
  const diff = execFileSync(BIN, ['fix', d]).toString();
  for (const l of ['+#include <unix.h>', '+#include <sys/elf.h>', '+#include <sys/time.h>', '+int s = IPPROTO_TCP;']) assert.ok(diff.includes(l), l);
  fs.rmSync(path.join(d, 'x.c'));
  fs.writeFileSync(path.join(d, 'r.c'), '#include <regex.h>\nint main(void){regex_t r; return regcomp(&r, "a", 0);}\n');
  fs.writeFileSync(path.join(d, 'CMakeLists.txt'), 'project(r C)\nadd_executable(r r.c)\nif(CMAKE_SYSTEM_NAME MATCHES "Linux|Darwin|FreeBSD")\nendif()\n');
  assert.deepStrictEqual(brief(nativeScanDir(d).findings).sort(), ['2:QP069:error', '3:QP068:warning']);
  fs.writeFileSync(path.join(d, 'CMakeLists.txt'), 'project(r C)\nadd_executable(r r.c)\ntarget_link_libraries(r regex)\nif(CMAKE_SYSTEM_NAME MATCHES "Linux|Darwin|FreeBSD|QNX")\nendif()\n');
  assert.deepStrictEqual(brief(nativeScanDir(d).findings), []);
  fs.rmSync(d, { recursive: true });
});

test('project: -lpthread/-ldl/-lrt/-lutil fail to link on QNX 8.0, except in branches QNX never takes', () => {
  const fs = require('fs'), os = require('os');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'qp-'));
  fs.writeFileSync(path.join(d, 'a.c'), 'int main(void){return 0;}\n');
  fs.writeFileSync(path.join(d, 'CMakeLists.txt'), 'project(a C)\nadd_executable(a a.c)\ntarget_link_libraries(a pthread)\n' +
    'target_link_libraries(a Threads::Threads ${CMAKE_DL_LIBS})\nif(APPLE)\n  target_link_libraries(a dl)\nelseif(UNIX AND NOT APPLE)\n' +
    '  target_link_libraries(a rt)\nendif()\nif(NOT QNX)\n  target_link_libraries(a util)\nendif()\n');
  fs.writeFileSync(path.join(d, 'Makefile'), 'LDLIBS = -lm -lpthread\n# LDLIBS += -ldl\nifeq ($(uname_S),Linux)\n  LDLIBS += -ldl -lrt\nelse\n  LDLIBS += -lutil\nendif\n' +
    'linux:\n\t$(MAKE) all MYLIBS="-ldl"\n');
  fs.writeFileSync(path.join(d, 'Makefile.am'), 'if LINUX\nx_LDFLAGS += -lutil\nendif\n');
  const f = nativeScanDir(d).findings.filter(x => x.ruleId === 'QP061').map(x => `${x.file}:${x.line + 1}:${x.severity}`);
  assert.deepStrictEqual(f.sort(), ['CMakeLists.txt:11:info', 'CMakeLists.txt:3:error', 'CMakeLists.txt:6:info', 'CMakeLists.txt:8:error',
    'Makefile.am:2:info', 'Makefile:1:error', 'Makefile:4:info', 'Makefile:6:error', 'Makefile:9:info']);
  fs.rmSync(d, { recursive: true });
});
