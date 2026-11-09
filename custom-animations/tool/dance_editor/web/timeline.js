// NFL 2K5 Dance Editor -- timeline: one row per bone (and the root), key
// diamonds, foot-lock bars, loop range, scrubbing, select / drag / delete keys.
import { NAMES, EDITABLE } from './anim.js';

const LABEL_W = 132, HEAD_H = 22, ROW_H = 17;
export const TRACKS = ['root', ...EDITABLE.map(String)];
export const trackName = t => (t === 'root' ? 'Root (move/turn)' : NAMES[+t]);

export class Timeline {
  constructor(canvas, cb) {
    this.c = canvas; this.cb = cb; this.ctx = canvas.getContext('2d');
    this.sel = new Set();           // 'track|frame'
    this.drag = null;
    canvas.addEventListener('pointerdown', e => this.down(e));
    window.addEventListener('pointermove', e => this.move(e));
    window.addEventListener('pointerup', e => this.up(e));
    canvas.addEventListener('dblclick', e => this.dbl(e));
    new ResizeObserver(() => this.draw()).observe(canvas.parentElement);
  }
  set(state) { this.s = state; this.draw(); }
  get N() { return this.s ? this.s.P.frames : 1; }
  fx(f) { const w = this.c.width / this.dpr - LABEL_W - 10; return LABEL_W + 4 + (f / Math.max(1, this.N - 1)) * w; }
  xf(x) { const w = this.c.width / this.dpr - LABEL_W - 10; return Math.round(((x - LABEL_W - 4) / w) * (this.N - 1)); }
  rowY(i) { return HEAD_H + i * ROW_H; }
  local(e) { const r = this.c.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; }
  hitKey(x, y) {
    const i = Math.floor((y - HEAD_H) / ROW_H);
    if (i < 0 || i >= TRACKS.length) return null;
    const t = TRACKS[i], keys = this.s.P.keys[t] || [];
    let best = null, bd = 7;
    for (const k of keys) { const d = Math.abs(this.fx(k.f) - x); if (d < bd) { bd = d; best = k; } }
    return best ? { t, k: best } : null;
  }
  down(e) {
    if (!this.s) return;
    const [x, y] = this.local(e);
    this.c.setPointerCapture?.(e.pointerId);
    if (x < LABEL_W) {
      const i = Math.floor((y - HEAD_H) / ROW_H);
      if (i >= 0 && i < TRACKS.length) this.cb.selectTrack(TRACKS[i]);
      return;
    }
    const hit = y > HEAD_H ? this.hitKey(x, y) : null;
    if (hit) {
      const id = hit.t + '|' + hit.k.f;
      if (e.shiftKey || e.ctrlKey) { if (this.sel.has(id)) this.sel.delete(id); else this.sel.add(id); }
      else if (!this.sel.has(id)) { this.sel.clear(); this.sel.add(id); }
      this.drag = { kind: 'keys', x0: x, df: 0 };
      this.cb.selectionChanged();
      if (hit.t !== 'root') this.cb.selectTrack(hit.t, true);
      this.draw();
      return;
    }
    if (y <= HEAD_H && e.shiftKey) { this.drag = { kind: 'loop', a: this.xf(x) }; return; }
    if (!e.shiftKey && !e.ctrlKey) { this.sel.clear(); this.cb.selectionChanged(); }
    this.drag = { kind: 'scrub' };
    this.cb.scrub(Math.max(0, Math.min(this.N - 1, this.xf(x))));
  }
  move(e) {
    if (!this.drag || !this.s) return;
    const [x] = this.local(e);
    if (this.drag.kind === 'scrub') this.cb.scrub(Math.max(0, Math.min(this.N - 1, this.xf(x))));
    else if (this.drag.kind === 'loop') { const b = this.xf(x); this.cb.setLoop(Math.min(this.drag.a, b), Math.max(this.drag.a, b)); }
    else if (this.drag.kind === 'keys') {
      const pxPer = (this.c.width / this.dpr - LABEL_W - 10) / Math.max(1, this.N - 1);
      this.drag.df = Math.round((x - this.drag.x0) / pxPer);
      this.draw();
    }
  }
  up() {
    if (!this.drag) return;
    if (this.drag.kind === 'keys' && this.drag.df) this.cb.moveKeys([...this.sel], this.drag.df);
    this.drag = null;
    this.draw();
  }
  dbl(e) {
    const [x, y] = this.local(e);
    const i = Math.floor((y - HEAD_H) / ROW_H);
    if (x > LABEL_W && i >= 0 && i < TRACKS.length) this.cb.addKey(TRACKS[i], Math.max(0, Math.min(this.N - 1, this.xf(x))));
  }
  draw() {
    const c = this.c, s = this.s;
    const dpr = (this.dpr = window.devicePixelRatio || 1);
    const W = c.parentElement.clientWidth, H = HEAD_H + TRACKS.length * ROW_H + 4;
    if (c.width !== Math.round(W * dpr) || c.height !== Math.round(H * dpr)) {
      c.width = Math.round(W * dpr); c.height = Math.round(H * dpr); c.style.width = W + 'px'; c.style.height = H + 'px';
    }
    const g = this.ctx;
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.fillStyle = '#171a1f'; g.fillRect(0, 0, W, H);
    if (!s) return;
    const N = this.N;
    // loop range
    if (s.loop.on) {
      g.fillStyle = 'rgba(80,160,255,0.13)';
      g.fillRect(this.fx(s.loop.a), 0, this.fx(s.loop.b) - this.fx(s.loop.a), H);
    }
    // header ticks (frames + seconds)
    g.font = '10px Segoe UI, sans-serif'; g.textBaseline = 'middle';
    for (let f = 0; f < N; f++) {
      const x = this.fx(f);
      const sec = f % 15 === 0;
      if (sec || f % 5 === 0) {
        g.fillStyle = sec ? '#8a93a3' : '#4a515e';
        g.fillRect(Math.round(x), sec ? 2 : 12, 1, sec ? HEAD_H - 2 : HEAD_H - 12);
        if (sec) { g.fillStyle = '#c8cfdb'; g.fillText((f / 15) + 's', x + 3, 8); }
      }
    }
    // rows
    TRACKS.forEach((t, i) => {
      const y = this.rowY(i);
      const isSel = t === String(s.selTrack);
      g.fillStyle = isSel ? '#2c3444' : i % 2 ? '#1b1f25' : '#1e2229';
      g.fillRect(0, y, W, ROW_H);
      g.fillStyle = isSel ? '#ffd34d' : '#aab3c2';
      g.fillText(trackName(t), 8, y + ROW_H / 2);
    });
    g.fillStyle = '#2a2f38'; g.fillRect(LABEL_W, 0, 1, H);
    // foot locks on the foot rows
    for (const lk of s.P.locks || []) {
      const i = TRACKS.indexOf(lk.side === 0 ? '3' : '7');
      const y = this.rowY(i);
      g.fillStyle = lk.mode === 'keep' ? 'rgba(255,90,90,0.28)' : 'rgba(255,60,60,0.5)';
      g.fillRect(this.fx(lk.a), y + 3, Math.max(2, this.fx(lk.b) - this.fx(lk.a)), ROW_H - 6);
    }
    // keys
    TRACKS.forEach((t, i) => {
      const keys = s.P.keys[t] || [];
      const y = this.rowY(i) + ROW_H / 2;
      for (const k of keys) {
        const id = t + '|' + k.f, sel = this.sel.has(id);
        const f = sel && this.drag && this.drag.kind === 'keys' ? Math.max(0, Math.min(N - 1, k.f + this.drag.df)) : k.f;
        const x = this.fx(f), r = 5;
        g.beginPath(); g.moveTo(x, y - r); g.lineTo(x + r, y); g.lineTo(x, y + r); g.lineTo(x - r, y); g.closePath();
        g.fillStyle = sel ? '#ffd34d' : k.step ? '#ff8a5c' : (k.ei === false && k.eo === false) ? '#8fd3ff' : '#e9eef6';
        g.fill(); g.strokeStyle = '#0d0f12'; g.stroke();
      }
    });
    // playhead
    const px = this.fx(s.frame);
    g.fillStyle = '#ff4d6a'; g.fillRect(Math.round(px) - 1, 0, 2, H);
    g.beginPath(); g.moveTo(px - 6, 0); g.lineTo(px + 6, 0); g.lineTo(px, 9); g.closePath(); g.fill();
  }
}
