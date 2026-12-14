// Fills the five frames from one finding at a time: the same engine output, shown the way each surface shows it.
// Text is qnxport's real output for examples/codelab/sensor-hub/sensor_hub.c (help trimmed to its first sentences).
const FINDINGS = {
  epoll: {
    rule: 'QP002', title: 'epoll is Linux-only', loc: 'sensor_hub.c:13:11', ln: 13,
    code: '#include <sys/epoll.h>', tok: [10, 21],
    help: 'QNX has no epoll in libc. Use poll()/select() for portable code, or ionotify() with pulses delivered to a channel for an event-driven QNX-native design.',
    fix: null,
    ln0: 12, code0: '#include <netinet/in.h>', ln2: 14, code2: '#include <sys/syscall.h>',
  },
  timerfd: {
    rule: 'QP006', title: 'eventfd / timerfd / signalfd headers do not exist', loc: 'sensor_hub.c:16:11', ln: 16,
    code: '#include <sys/timerfd.h>', tok: [10, 23],
    help: 'Wake-ups: pipe() or MsgSendPulse(). Timers: timer_create() with SIGEV_PULSE (or TimerTimeout()). Signals: sigwaitinfo() in a dedicated thread.',
    fix: null,
    ln0: 15, code0: '#include <sys/sysinfo.h>', ln2: 17, code2: '',
  },
  syscall: {
    rule: 'QP020', title: 'syscall() does not exist on QNX', loc: 'sensor_hub.c:14:11', ln: 14,
    code: '#include <sys/syscall.h>', tok: [10, 23],
    help: 'QNX is a microkernel with no Linux syscall table. Call the libc function instead, e.g. gettid() from <process.h> for SYS_gettid.',
    fix: null,
    ln0: 13, code0: '#include <sys/epoll.h>', ln2: 15, code2: '#include <sys/sysinfo.h>',
  },
};

const strip = document.getElementById('strip');

function show(key, animate) {
  const f = FINDINGS[key];
  const val = {
    ...f,
    caret: ' '.repeat(f.tok[0]) + '^' + '~'.repeat(f.tok[1] - f.tok[0] - 1),
    pre: f.code.slice(0, f.tok[0]), tok: f.code.slice(f.tok[0], f.tok[1]), post: f.code.slice(f.tok[1]),
  };
  strip.querySelectorAll('[data-k]').forEach(el => { el.textContent = val[el.dataset.k] ?? ''; });
  strip.querySelectorAll('.qf, .fixbtn').forEach(el => { el.hidden = !f.fix; });
  if (animate) { strip.classList.remove('swap'); void strip.offsetWidth; strip.classList.add('swap'); }
}

const radios = [...document.querySelectorAll('.pick [role=radio]')];
function select(btn, focus) {
  radios.forEach(r => { const on = r === btn; r.setAttribute('aria-checked', on); r.tabIndex = on ? 0 : -1; });
  if (focus) btn.focus();
  show(btn.dataset.f, true);
}
radios.forEach((r, i) => {
  r.tabIndex = i ? -1 : 0;
  r.addEventListener('click', () => select(r));
  r.addEventListener('keydown', e => {
    const d = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key];
    if (!d) return;
    e.preventDefault();
    select(radios[(i + d + radios.length) % radios.length], true);
  });
});
show('epoll', false);

document.querySelectorAll('[data-copy]').forEach(b => b.addEventListener('click', async () => {
  const text = document.getElementById(b.dataset.copy).textContent;
  try { await navigator.clipboard.writeText(text); } catch { return; }
  const label = b.querySelector('span');
  b.dataset.done = ''; label.textContent = 'Copied';
  setTimeout(() => { delete b.dataset.done; label.textContent = 'Copy'; }, 1600);
}));
