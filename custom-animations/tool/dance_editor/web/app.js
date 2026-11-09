// NFL 2K5 Dance Editor -- the app: state, editing, undo, video sync, open/save, install.
import * as K from './anim.js';
import { View } from './view.js';
import { Timeline, TRACKS, trackName } from './timeline.js';

const $ = id => document.getElementById(id);
const S = {
  info: null, P: null, E: null, frame: 0, playing: false, selTrack: null, handle: null,
  loop: { on: false, a: 0, b: 0 }, spread: 6, undo: [], redo: [], keyClip: null, poseClip: null,
  dirty: false, projectName: null, contacts: null, linked: true, follow: false,
};
window.DE = S;   // handy in the browser console

// ------------------------------------------------------------------ server calls
async function api(path, body) {
  const r = await fetch(path, body === undefined ? {} : { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
  const j = await r.json();
  if (!r.ok || j.ok === false && j.error) throw new Error(j.error || r.statusText);
  return j;
}
let statusTimer = null;
function status(msg, bad = false) {
  const el = $('status'); el.textContent = msg; el.className = 'status' + (bad ? ' bad' : '');
  clearTimeout(statusTimer); statusTimer = setTimeout(() => { el.textContent = ''; }, bad ? 12000 : 6000);
}

// ------------------------------------------------------------------ evaluate + draw
let view, tl;
const frameInt = () => Math.max(0, Math.min(S.P.frames - 1, Math.round(S.frame)));
function evaluate() { S.E = K.evaluate(S.P); view.setPath(S.E.root); }
function refresh(full = true) {
  evaluate();
  showFrame();
  if (full) { inspector(); meter(); }
}
function showFrame() {
  const pose = K.poseAt(S.E, S.frame);
  const r = K.fk(pose.local, pose.root);
  S.fkNow = r;
  if (S.follow) { view.followRoot = pose.root; view.orbit.target.x += (pose.root[0] - view.orbit.target.x) * 0.25; view.orbit.target.z += (pose.root[2] - view.orbit.target.z) * 0.25; }
  view.show(r, S.E.lockW[frameInt()]);
  tl.set(S);
  const f = frameInt();
  if (document.activeElement !== $('tFrame')) $('tFrame').value = f;
  $('tLast').textContent = S.P.frames - 1;
  $('tTime').textContent = (f / K.RATE).toFixed(2) + ' s';
  syncVideo();
}
function markDirty() { S.dirty = true; $('dirty').textContent = ' (not saved)'; }

// ------------------------------------------------------------------ undo
function snap() { return { keys: JSON.stringify(S.P.keys), locks: JSON.stringify(S.P.locks), mods: JSON.stringify(S.P.mods), base: S.P.base, frames: S.P.frames }; }
function restore(s) { S.P.keys = JSON.parse(s.keys); S.P.locks = JSON.parse(s.locks); S.P.mods = JSON.parse(s.mods); S.P.base = s.base; S.P.frames = s.frames; }
function pushUndo() { S.undo.push(snap()); if (S.undo.length > 200) S.undo.shift(); S.redo = []; markDirty(); }
function undo() { if (!S.undo.length) return status('Nothing to undo'); S.redo.push(snap()); restore(S.undo.pop()); tl.sel.clear(); refresh(); modsUI(); status('Undone'); }
function redo() { if (!S.redo.length) return status('Nothing to redo'); S.undo.push(snap()); restore(S.redo.pop()); tl.sel.clear(); refresh(); modsUI(); status('Redone'); }

// ------------------------------------------------------------------ keys
const isRoot = t => t === 'root';
function curValue(t, f) {
  const keys = S.P.keys[t];
  if (isRoot(t)) return K.keyRoot(keys, f) || { p: [0, 0, 0], yaw: 0 };
  return K.keyQ(keys, f) || K.QI();
}
// set the key on track t at frame f; with "blend over" on, anchor keys keep the
// change local to the frames around f
function setKey(t, f, value, spread = S.spread) {
  const keys = S.P.keys[t] || (S.P.keys[t] = []);
  const N = S.P.frames;
  if (spread > 0) {
    for (const g of [f - spread, f + spread]) {
      if (g < 0 || g > N - 1) continue;
      const lo = Math.min(f, g), hi = Math.max(f, g);
      if (keys.some(k => k.f >= lo && k.f <= hi && k.f !== f)) continue;
      const v = curValue(t, g);
      keys.push(isRoot(t) ? { f: g, p: v.p.slice(), yaw: v.yaw } : { f: g, q: v.slice() });
    }
  }
  let k = keys.find(k => k.f === f);
  if (!k) { k = { f }; keys.push(k); }
  if (isRoot(t)) { k.p = value.p.slice(); k.yaw = value.yaw; } else k.q = K.qnorm(value);
  K.sortKeys(keys);
}
function keysCopy(t) { return JSON.parse(JSON.stringify(S.P.keys[t] || [])); }

// the layer-1 local a bone should have so its final (shown) local becomes `want`
function s1For(b, f, want) {
  const delta = K.qmul(K.qconj(S.E.local[f][b]), want);
  let q = K.qnorm(K.qmul(S.E.s1[f][b], delta));
  if (K.HINGE[b]) q = K.hingeClamp(b, q);
  return q;
}
const offsetFor = (b, f, s1) => K.qnorm(K.qmul(K.qconj(S.P.base.rot[f][b]), s1));

// ------------------------------------------------------------------ gizmo drags
let drag = null;
const cb = {
  pick(bone) {
    if (bone == null) { selectTrack(null); return; }
    selectTrack(String(bone));
  },
  pickHandle(h) {
    S.handle = h; view.select(S.selTrack == null ? null : +S.selTrack, h);
    $('vhint').textContent = 'Drag the arrows to move the ' + { lfoot: 'left foot', rfoot: 'right foot', lhand: 'left hand', rhand: 'right hand' }[h] + '. The leg or arm bends to reach it.';
  },
  dragStart(d) {
    if (!d || !S.P) return;
    stopPlay();
    const f = frameInt();
    pushUndo();
    drag = { d, f, keys: JSON.parse(JSON.stringify(S.P.keys)), E: S.E, fk: K.fk(S.E.local[f], S.E.root[f]) };
    if (d.kind === 'move' && d.handle === 'root') drag.root0 = curValue('root', f);
    if (d.kind === 'move' && d.handle !== 'root') {
      const side = d.handle.startsWith('l') ? 0 : 1;
      if (d.handle.endsWith('foot') && S.E.lockW[f][side] > 0.5) status('This foot is locked to the floor here; unlock it (Feet on the floor) to move it.', true);
    }
  },
  dragRotate(d, Wq) {
    if (!drag) return;
    const f = drag.f, b = d.bone, E = drag.E;
    S.P.keys = JSON.parse(JSON.stringify(drag.keys));
    const p = K.PARENT[b];
    const want = p < 0 ? Wq : K.qmul(K.qconj(drag.fk.W[p]), Wq);
    const delta = K.qmul(K.qconj(E.local[f][b]), want);
    let s1 = K.qnorm(K.qmul(E.s1[f][b], delta));
    if (K.HINGE[b]) s1 = K.hingeClamp(b, s1);
    setKey(String(b), f, offsetFor(b, f, s1));
    evaluate(); showFrame();
  },
  dragMove(d, pos) {
    if (!drag) return;
    const f = drag.f, E = drag.E;
    S.P.keys = JSON.parse(JSON.stringify(drag.keys));
    if (d.handle === 'root') {
      const d0 = drag.fk.pos[0], r0 = drag.root0;
      setKey('root', f, { p: K.vadd(r0.p, K.vsub(pos, d0)), yaw: r0.yaw });
    } else {
      const L = K.LIMBS[d.handle], r = drag.fk;
      const sol = K.solveLimb(d.handle, r.W, r.pos, pos);
      const want = {};
      want[L.up] = K.qmul(K.qconj(r.W[L.pp]), sol.Wu);
      want[L.mid] = K.qmul(K.qconj(sol.Wu), sol.Wm);
      want[L.end] = K.qmul(K.qconj(sol.Wm), r.W[L.end]);   // hand / foot keeps its angle in the world
      for (const b of [L.up, L.mid, L.end]) {
        const delta = K.qmul(K.qconj(E.local[f][b]), want[b]);
        let s1 = K.qnorm(K.qmul(E.s1[f][b], delta));
        if (K.HINGE[b]) s1 = K.hingeClamp(b, s1);
        setKey(String(b), f, offsetFor(b, f, s1));
      }
    }
    evaluate(); showFrame();
  },
  dragEnd() { drag = null; refresh(); },
};

// ------------------------------------------------------------------ selection + inspector
function selectTrack(t, fromTimeline = false) {
  S.selTrack = t;
  const bone = t == null || isRoot(t) ? (isRoot(t) ? 0 : null) : +t;
  S.handle = null;
  view.select(bone);
  $('partName').textContent = t == null ? 'none' : trackName(t);
  $('vhint').textContent = t == null ? 'Click a body part to pick it. Drag empty space to orbit, wheel to zoom, right-drag to pan.'
    : view.mode === 'rotate' ? 'Drag the coloured rings to turn the ' + trackName(t).toLowerCase() + '. Red/green/blue = its X/Y/Z.'
      : 'Move tool: drag a yellow (hand) or blue (foot) ball, or the hips arrows when the pelvis is picked.';
  inspector();
  tl.draw();
}
function sliderRow(parent, label, min, max, step, value, oninput, title = '') {
  const l = document.createElement('label'); l.textContent = label; l.title = title;
  const r = document.createElement('input'); r.type = 'range'; r.min = min; r.max = max; r.step = step; r.value = value;
  const o = document.createElement('output'); o.textContent = (+value).toFixed(step < 1 ? 2 : 0);
  r.addEventListener('pointerdown', () => pushUndo());
  r.addEventListener('keydown', () => pushUndo());
  r.addEventListener('input', () => { o.textContent = (+r.value).toFixed(step < 1 ? 2 : 0); oninput(+r.value); });
  r.addEventListener('dblclick', () => { pushUndo(); const d = r.dataset.def; if (d !== undefined) { r.value = d; r.dispatchEvent(new Event('input')); } });
  parent.append(l, r, o);
  return r;
}
function inspector() {
  const box = $('partBody');
  box.innerHTML = '';
  const t = S.selTrack;
  if (t == null || !S.P) { box.innerHTML = '<div class="muted">Click a body part in the 3D view or a row in the timeline.</div>'; return; }
  const f = frameInt();
  const keys = S.P.keys[t] || [];
  const here = keys.find(k => k.f === f);
  const info = document.createElement('div'); info.className = 'muted';
  info.textContent = keys.length ? `${keys.length} key(s) on this part${here ? ' - one at this frame' : ''}.` : 'No keys yet: any change adds one at this frame.';
  box.append(info);
  const grid = document.createElement('div'); grid.className = 'sliders'; box.append(grid);
  if (isRoot(t) || t === '0') {
    const h = document.createElement('div'); h.className = 'h'; h.textContent = 'Whole body (root): height, move, turn (cm / degrees)'; grid.append(h);
    const v = curValue('root', f);
    const set = (i, val) => { const c = curValue('root', f); const p = c.p.slice(); let yaw = c.yaw; if (i < 3) p[i] = val; else yaw = val; setKey('root', f, { p, yaw }); refresh(false); tl.draw(); };
    [['Height', 1, -40, 40], ['Side (left +)', 0, -60, 60], ['Forward', 2, -60, 60]].forEach(([n, i, a, b]) => { const r = sliderRow(grid, n, a, b, 0.5, v.p[i], x => set(i, x)); r.dataset.def = 0; });
    const ry = sliderRow(grid, 'Turn', -180, 180, 1, v.yaw, x => set(3, x)); ry.dataset.def = 0;
  }
  if (!isRoot(t)) {
    const b = +t;
    const h = document.createElement('div'); h.className = 'h'; h.textContent = 'Turn this part at this frame (degrees from the dance)'; grid.append(h);
    const e = K.qToEuler(curValue(t, f));
    const set = () => { setKey(t, f, K.eulerToQ([+rx.value, +ry.value, +rz.value])); refresh(false); tl.draw(); };
    const rx = sliderRow(grid, 'X (red ring)', -120, 120, 1, e[0], set);
    const ry = sliderRow(grid, 'Y (green ring)', -120, 120, 1, e[1], set);
    const rz = sliderRow(grid, 'Z (blue ring)', -120, 120, 1, e[2], set);
    [rx, ry, rz].forEach(r => { r.dataset.def = 0; });
    if (K.HINGE[b]) {
      const hn = document.createElement('div'); hn.className = 'muted'; hn.style.gridColumn = '1/-1';
      hn.textContent = `Bend now ${K.hingeAngle(b, S.E.local[f][b]).toFixed(0)} deg (limit ${K.HINGE[b].lo}..${K.HINGE[b].hi}: it cannot bend backwards).`;
      grid.append(hn);
    }
    const nd = document.createElement('div'); nd.className = 'nudges'; box.append(nd);
    const nudge = (label, axis, deg, title) => {
      const bt = document.createElement('button'); bt.textContent = label; bt.title = title || '';
      bt.onclick = () => {
        pushUndo();
        const cur = S.E.s1[f][b];
        let s1 = K.qnorm(K.qmul(cur, K.qaxis(axis, deg)));
        if (K.HINGE[b]) s1 = K.hingeClamp(b, s1);
        setKey(t, f, offsetFor(b, f, s1)); refresh();
      };
      nd.append(bt);
    };
    if (b === 1 || b === 5) { nudge('Knee higher', [1, 0, 0], -8, 'Lift the thigh up in front'); nudge('Knee lower', [1, 0, 0], 8); }
    if (b === 2 || b === 6 || b === 15 || b === 20) { nudge('Bend more', K.HINGE[b].n, 8); nudge('Straighten', K.HINGE[b].n, -8); }
    nudge('X -5', [1, 0, 0], -5); nudge('X +5', [1, 0, 0], 5); nudge('Y -5', [0, 1, 0], -5); nudge('Y +5', [0, 1, 0], 5); nudge('Z -5', [0, 0, 1], -5); nudge('Z +5', [0, 0, 1], 5);
    const rs = document.createElement('button'); rs.textContent = 'Reset part here'; rs.title = 'Back to the dance as loaded, at this frame';
    rs.onclick = () => { pushUndo(); setKey(t, f, K.QI()); refresh(); };
    nd.append(rs);
  }
  const bt = document.createElement('div'); bt.className = 'nudges'; box.append(bt);
  const clr = document.createElement('button'); clr.textContent = 'Clear all keys on this part';
  clr.onclick = () => { if (!keys.length) return; pushUndo(); delete S.P.keys[t]; tl.sel.clear(); refresh(); };
  bt.append(clr);
  easeUI();
}

// ------------------------------------------------------------------ key ops (timeline)
function selectedKeys() {
  return [...tl.sel].map(id => { const [t, f] = id.split('|'); const k = (S.P.keys[t] || []).find(k => k.f === +f); return k ? { t, k } : null; }).filter(Boolean);
}
function easeUI() {
  const sel = selectedKeys();
  const here = sel.length ? sel : (S.selTrack != null ? [(S.P.keys[S.selTrack] || []).find(k => k.f === frameInt())].filter(Boolean).map(k => ({ t: S.selTrack, k })) : []);
  for (const id of ['kEaseIn', 'kEaseOut', 'kHold']) $(id).disabled = !here.length;
  if (here.length) {
    $('kEaseIn').checked = here[0].k.ei !== false; $('kEaseOut').checked = here[0].k.eo !== false; $('kHold').checked = !!here[0].k.step;
  }
  return here;
}
function setEase(field, on) {
  const here = easeUI();
  if (!here.length) return;
  pushUndo();
  for (const { k } of here) { if (field === 'step') k.step = on; else k[field] = on; }
  refresh();
}
function addKeyAt(t, f) {
  if (t == null) return status('Pick a body part first');
  pushUndo();
  const v = curValue(t, f);
  setKey(t, f, isRoot(t) ? v : v, 0);
  tl.sel.clear(); tl.sel.add(t + '|' + f);
  refresh();
  status('Key added: ' + trackName(t) + ' at frame ' + f);
}
function deleteKeys() {
  const sel = selectedKeys();
  if (!sel.length) return status('Select keys on the timeline first (click a diamond; shift-click for more)');
  pushUndo();
  for (const { t, k } of sel) { S.P.keys[t] = S.P.keys[t].filter(x => x !== k); if (!S.P.keys[t].length) delete S.P.keys[t]; }
  tl.sel.clear(); refresh();
  status(sel.length + ' key(s) deleted');
}
function moveKeys(ids, df) {
  pushUndo();
  const N = S.P.frames, moved = new Set();
  const byTrack = {};
  for (const id of ids) { const [t, f] = id.split('|'); (byTrack[t] = byTrack[t] || []).push(+f); }
  for (const t in byTrack) {
    const keys = S.P.keys[t] || [];
    const mv = keys.filter(k => byTrack[t].includes(k.f));
    const dest = new Set(mv.map(k => Math.max(0, Math.min(N - 1, k.f + df))));
    S.P.keys[t] = keys.filter(k => mv.includes(k) || !dest.has(k.f));
    for (const k of mv) { k.f = Math.max(0, Math.min(N - 1, k.f + df)); moved.add(t + '|' + k.f); }
    K.sortKeys(S.P.keys[t]);
  }
  tl.sel = moved;
  refresh();
}
function copyKeys() {
  const sel = selectedKeys();
  if (!sel.length) return status('Select keys to copy (or use Copy pose)');
  const f0 = Math.min(...sel.map(s => s.k.f));
  S.keyClip = sel.map(({ t, k }) => ({ t, df: k.f - f0, k: JSON.parse(JSON.stringify(k)) }));
  status(sel.length + ' key(s) copied');
}
function pasteKeys() {
  if (!S.keyClip) return status('Copy some keys first');
  pushUndo();
  const f = frameInt(), N = S.P.frames;
  tl.sel.clear();
  for (const { t, df, k } of S.keyClip) {
    const g = f + df; if (g > N - 1) continue;
    const keys = S.P.keys[t] || (S.P.keys[t] = []);
    const nk = { ...JSON.parse(JSON.stringify(k)), f: g };
    S.P.keys[t] = K.sortKeys(keys.filter(x => x.f !== g).concat([nk]));
    tl.sel.add(t + '|' + g);
  }
  refresh();
  status('Pasted at frame ' + f);
}

// ------------------------------------------------------------------ pose tools
function keyWholePose() {
  pushUndo();
  const f = frameInt();
  for (const t of TRACKS) setKey(t, f, curValue(t, f), 0);
  refresh(); status('Every part keyed at frame ' + f);
}
function copyPose() {
  const f = frameInt();
  S.poseClip = { s1: S.E.s1[f].map(q => q.slice()), root: curValue('root', f), from: f };
  status('Pose at frame ' + f + ' copied');
}
function pastePose() {
  if (!S.poseClip) return status('Copy a pose first');
  pushUndo();
  const f = frameInt();
  for (const b of K.EDITABLE) setKey(String(b), f, offsetFor(b, f, S.poseClip.s1[b]));
  setKey('root', f, S.poseClip.root);
  refresh(); status('Pose from frame ' + S.poseClip.from + ' pasted at frame ' + f);
}
function mirrorPoseHere() {
  pushUndo();
  const f = frameInt();
  const m = K.mirrorPose(S.E.s1[f], S.E.r1[f]);
  for (const b of K.EDITABLE) setKey(String(b), f, offsetFor(b, f, m.local[b]));
  const base = S.P.base.root[f];
  setKey('root', f, { p: K.vsub(m.root, base), yaw: 0 });
  refresh(); status('Mirrored the pose at frame ' + f);
}
function mirrorAll() {
  pushUndo();
  const vmap = S.P.vmap;
  S.P = K.mirrorProject(S.P); S.P.vmap = vmap;
  refresh(); modsUI(); status('Whole dance mirrored (left <-> right)');
}

// ------------------------------------------------------------------ foot locks
function lockFoot(side) {
  pushUndo();
  const f = frameInt(), N = S.P.frames;
  const a = S.loop.on ? S.loop.a : f, b = S.loop.on ? S.loop.b : Math.min(N - 1, f + 10);
  S.P.locks.push({ side, a, b, mode: 'pin' });
  refresh(); locksUI();
  status(`${side ? 'Right' : 'Left'} foot pinned to the floor, frames ${a}-${b}`);
}
function autoPlant() {
  pushUndo();
  const locks = K.detectPlants(S.P, S.E, S.contacts);
  S.P.locks = S.P.locks.filter(l => l.mode !== 'keep').concat(locks);
  refresh(); locksUI();
  status(locks.length + ' planted-foot range(s) found' + (S.contacts ? ' (from the dance\'s own foot contacts)' : ''));
}
function locksUI() {
  const box = $('lockList'); box.innerHTML = '';
  if (!S.P || !S.P.locks.length) { box.innerHTML = '<div class="muted">No locks. A locked foot stays put while the body moves.</div>'; return; }
  S.P.locks.forEach((lk, i) => {
    const d = document.createElement('div'); d.className = 'lk';
    const s = document.createElement('span');
    s.textContent = `${lk.side ? 'Right' : 'Left'} foot, frames ${lk.a}-${lk.b}`;
    const sel = document.createElement('select');
    sel.innerHTML = '<option value="pin">pinned where it is</option><option value="keep">as the dance has it</option>';
    sel.value = lk.mode; sel.title = 'Pinned: stays where it was at the first frame. As the dance has it: follows the planted foot of the loaded dance, so the loosen sliders cannot make it slide.';
    sel.onchange = () => { pushUndo(); lk.mode = sel.value; refresh(); };
    const go = document.createElement('button'); go.textContent = 'go'; go.title = 'Jump to the start'; go.onclick = () => { S.frame = lk.a; showFrame(); };
    const x = document.createElement('button'); x.textContent = 'x'; x.title = 'Remove this lock';
    x.onclick = () => { pushUndo(); S.P.locks.splice(i, 1); refresh(); locksUI(); };
    d.append(s, sel, go, x); box.append(d);
  });
}

// ------------------------------------------------------------------ loosen sliders
function modsUI() {
  const box = $('modSliders'); box.innerHTML = '';
  if (!S.P) return;
  const m = S.P.mods;
  const add = (label, get, set, min, max, step, title, def = 1) => {
    const r = sliderRow(box, label, min, max, step, get(), v => { set(v); refresh(false); meter(); }, title);
    r.dataset.def = def;
  };
  add('Bounce', () => m.bounce, v => { m.bounce = v; }, 0, 3, 0.05, 'Up-and-down of the hips: 1 = as is, 2 = twice as bouncy, 0 = flat');
  add('Looseness', () => m.loose, v => { m.loose = v; }, 0, 2, 0.05, 'Overlap: the chest, head and arms follow the hips a little later, like a loose body. 0 = off', 0);
  add('Speed', () => m.speed, v => { m.speed = v; }, 0.5, 2, 0.05, 'Plays the whole dance faster (above 1) or slower; the game clip gets shorter or longer');
  const h = document.createElement('div'); h.className = 'h'; h.textContent = 'Bigger moves per body part (1 = as is, 1.5 = half again as big)'; box.append(h);
  for (const g in K.GROUPS) add(K.GROUPS[g].label, () => m.amp[g] ?? 1, v => { m.amp[g] = v; }, 0, 2.5, 0.05, 'Exaggerate (above 1) or calm down (below 1) the ' + K.GROUPS[g].label.toLowerCase());
}

// ------------------------------------------------------------------ video
const video = () => $('video');
function videoTime(f) {
  const V = S.P.video;
  if (V.useMap && S.P.vmap && S.P.vmap.length) {
    const m = S.P.vmap, a = Math.max(0, Math.min(m.length - 1, Math.floor(f))), b = Math.min(m.length - 1, a + 1);
    return m[a] + (m[b] - m[a]) * (f - a) + V.offset;
  }
  return V.offset + (f / K.RATE) * V.scale;
}
function videoRate(f) {
  const V = S.P.video, sp = S.P.mods.speed || 1;
  if (V.useMap && S.P.vmap && S.P.vmap.length > 1) {
    const m = S.P.vmap, a = Math.max(0, Math.min(m.length - 2, Math.floor(f)));
    return Math.max(0.1, Math.min(8, (m[a + 1] - m[a]) * K.RATE * sp));
  }
  return Math.max(0.1, Math.min(8, V.scale * sp));
}
function syncVideo() {
  const v = video();
  if (!v.src || !S.linked || !S.P) return;
  const vt = videoTime(S.frame);
  if (S.playing) {
    const rate = videoRate(S.frame);
    if (Math.abs(v.playbackRate - rate) > 0.01) v.playbackRate = rate;
    if (Math.abs(v.currentTime - vt) > 0.25) v.currentTime = Math.max(0, vt);
    if (v.paused) v.play().catch(() => {});
  } else {
    if (!v.paused) v.pause();
    if (Math.abs(v.currentTime - vt) > 0.01) v.currentTime = Math.max(0, vt);
  }
}
function setVideo(id, name, url) {
  const v = video();
  if (url) { v.src = url; S.P.video.id = id; S.P.video.name = name; $('novideo').style.display = 'none'; }
  else { v.removeAttribute('src'); v.load(); S.P.video.id = null; $('novideo').style.display = ''; }
  v.onloadeddata = () => syncVideo();
}
function videoUI() {
  const V = S.P.video;
  $('vScale').value = V.scale; $('vOffset').value = (+V.offset).toFixed(2);
  $('vMap').checked = !!(V.useMap && S.P.vmap); $('vMap').disabled = !S.P.vmap;
  const sel = $('videoSel');
  sel.innerHTML = '<option value="">(no video)</option>' + S.info.videos.map(v => `<option value="${v.id}">${v.name}</option>`).join('');
  sel.value = V.id != null && S.info.videos[V.id] ? String(V.id) : '';
}

// ------------------------------------------------------------------ playback
let lastT = 0;
function tick(t) {
  requestAnimationFrame(tick);
  if (!S.playing || !S.P) { lastT = t; return; }
  const dt = Math.min(0.25, (t - lastT) / 1000); lastT = t;
  const N = S.P.frames;
  S.frame += dt * K.RATE * (S.P.mods.speed || 1);
  const a = S.loop.on ? S.loop.a : 0, b = S.loop.on ? S.loop.b : N - 1;
  if (S.frame > b || S.frame < a) { S.frame = a + ((S.frame - a) % Math.max(1, b - a)); if (S.frame < a) S.frame = a; if (S.loop.on || S.frame > b) S.frame = a; const v = video(); if (v.src && S.linked) v.currentTime = Math.max(0, videoTime(S.frame)); }
  showFrame();
}
function play() { if (!S.P) return; S.playing = true; $('tPlay').textContent = 'Pause'; lastT = performance.now(); }
function stopPlay() { if (!S.playing) return; S.playing = false; $('tPlay').textContent = 'Play'; S.frame = frameInt(); showFrame(); inspector(); }
function setFrame(f) { stopPlay(); S.frame = Math.max(0, Math.min(S.P.frames - 1, f)); showFrame(); inspector(); }

// ------------------------------------------------------------------ install meter / install
function slotLabel(s) {
  const tag = s.row ? `row "${s.row}"` : 'free';
  return `${s.name.replace('ANM_CELEBRATE_', '')} - ${tag}${s.refused ? ' (a mod pack uses it)' : ''}`;
}
function installUI() {
  const sel = $('iSlot');
  sel.innerHTML = S.info.slots.map(s => `<option value="${s.name}" ${s.refused ? 'disabled' : ''}>${slotLabel(s)}</option>`).join('');
  let slot = S.P.slot;
  if (!slot || !S.info.slots.some(s => s.name === slot)) {
    const free = S.info.slots.find(s => !s.row && !s.refused);
    slot = free ? free.name : S.info.slots[0].name;
  }
  sel.value = slot;
  $('iLabel').value = S.P.label || '';
  meter();
}
function meter() {
  if (!S.P) return;
  const slot = $('iSlot').value || S.P.slot;
  const n = K.bakedFrames(S.P), bytes = K.clipBytes(slot, n), lim = S.info.slot_bytes;
  const pct = Math.min(100, 100 * bytes / lim);
  $('meterBar').style.width = pct + '%';
  $('meterBar').style.background = bytes > lim ? 'var(--bad)' : pct > 90 ? 'var(--warn)' : 'var(--go)';
  const maxF = Math.floor((lim - (bytes - 100 * n)) / 100);
  $('meterText').textContent = `Game clip: ${n} frames at 15 fps = ${((n - 1) / K.RATE).toFixed(2)} s, ${bytes.toLocaleString()} of ${lim.toLocaleString()} bytes` +
    (bytes > lim ? ` - TOO LONG: at most ${maxF} frames (${((maxF - 1) / K.RATE).toFixed(1)} s). Raise Speed or trim.` : '');
  $('bInstall').disabled = bytes > lim;
}
async function install() {
  stopPlay();
  const slot = $('iSlot').value, label = $('iLabel').value.trim();
  const s = S.info.slots.find(x => x.name === slot);
  const n = K.bakedFrames(S.P), bytes = K.clipBytes(slot, n);
  if (bytes > S.info.slot_bytes) return status('Too long for a clip slot', true);
  if (!label) return status('Give it a menu name first', true);
  const replacing = s && s.row ? `This replaces the clip in the menu row "${s.row}"` + (s.row !== label ? ` and renames the row to "${label}"` : '') + '.' : `This puts it in a free slot and adds a menu row "${label}".`;
  const ok = await confirmBox('Install to game', `<p>${replacing}</p><p>The disc files are not touched: the clip goes in the custom celebration bank (<code>original\\VC_53450030.celebrations</code>), with the other custom dances kept.</p>`, 'Install');
  if (!ok) return;
  const msg = $('installMsg');
  msg.className = 'msg'; msg.textContent = 'Building the clip and installing...';
  $('bInstall').disabled = true;
  try {
    const bake = K.bake(S.P, S.E);
    const r = await api('/api/install', { slot, label, project: S.projectName, ...bake });
    if (!r.ok) throw new Error(r.error);
    S.P.slot = slot; S.P.label = label;
    S.info = await api('/api/info');
    installUI();
    msg.className = 'msg ok';
    msg.innerHTML = `Installed "${r.label}" in ${r.slot}: ${r.frames} frames at 15 fps (${r.seconds.toFixed(2)} s), ${r.bytes.toLocaleString()} bytes; read back from the game's celebration bank and it matches.` +
      (r.kept ? ` The other ${r.kept} custom dance(s) are still installed.` : '') +
      `<span class="hint"><b>See it in the game:</b> ${r.game_running ? 'NFL 2K5 is running - close it and start it again (the bank is read at start-up). ' : 'Start NFL 2K5 (SOFTDRINK on is fine). '}` +
      `Go to <b>Features &gt; Celebrations</b> and pick <b>${r.label}</b> (custom row ${r.row - 37}, after the 37 built-in ones).` +
      (r.rows_changed ? ' The menu list changed, so the game must be restarted to show it.' : '') + '</span>';
    status('Installed ' + r.label);
    document.title = 'NFL 2K5 Dance Editor';
  } catch (e) {
    msg.className = 'msg bad'; msg.textContent = 'Install failed: ' + e.message;
    status('Install failed', true);
  } finally { meter(); }
}

// ------------------------------------------------------------------ open / new / save
function modal(title, html) {
  $('mTitle').textContent = title; $('mBody').innerHTML = html; $('modal').classList.remove('hidden');
  return $('mBody');
}
function closeModal() { $('modal').classList.add('hidden'); }
function confirmBox(title, html, okText = 'OK') {
  return new Promise(res => {
    const b = modal(title, html + `<div class="row" style="justify-content:flex-end;margin-top:14px"><button id="cNo">Cancel</button><button id="cYes" class="go">${okText}</button></div>`);
    b.querySelector('#cYes').onclick = () => { closeModal(); res(true); };
    b.querySelector('#cNo').onclick = () => { closeModal(); res(false); };
  });
}
function askName(title, def) {
  return new Promise(res => {
    const b = modal(title, `<div class="row"><label>Name <input id="nName" type="text" style="width:320px" value="${(def || '').replace(/"/g, '')}"></label></div><div class="row" style="justify-content:flex-end"><button id="nNo">Cancel</button><button id="nYes" class="go">Save</button></div>`);
    const i = b.querySelector('#nName'); i.focus(); i.select();
    const done = v => { closeModal(); res(v); };
    b.querySelector('#nYes').onclick = () => done(i.value.trim());
    b.querySelector('#nNo').onclick = () => done(null);
    i.onkeydown = e => { if (e.key === 'Enter') done(i.value.trim()); };
  });
}
function confirmDiscard() {
  return S.dirty ? confirmBox('Unsaved changes', '<p>The current dance has changes that are not saved. Continue anyway?</p>', 'Continue') : Promise.resolve(true);
}
async function loadSource(q) { return api('/api/source?' + new URLSearchParams(q)); }
function projectFromSource(src, name) {
  const rs = K.resample(src.bones_wxyz, src.root_cm, src.rate_hz);
  const P = K.newProject(name, rs.bones, rs.root, src.source);
  if (src.video_time_s && Math.abs(src.rate_hz - K.RATE) < 1e-6) P.vmap = src.video_time_s;
  S.contacts = src.contacts && Math.abs(src.rate_hz - K.RATE) < 1e-6 ? src.contacts : null;
  return P;
}
async function openDance(d, kind) {
  if (!await confirmDiscard()) return;
  status('Loading ' + d.label + '...');
  const src = kind === 'json' ? await loadSource({ kind: 'json', path: d.json }) : await loadSource({ kind, slot: d.slot });
  const P = projectFromSource(src, d.label);
  P.slot = d.slot; P.label = d.label;
  if (S.contacts) P.locks = [];
  setProject(P, null);
  if (S.contacts) { S.P.locks = K.detectPlants(S.P, S.E, S.contacts); refresh(); locksUI(); }
  if (d.video) { const v = S.info.videos.find(v => v.path.toLowerCase() === d.video.toLowerCase()); if (v) { setVideo(v.id, v.name, '/video/' + v.id); videoUI(); } }
  status(`Opened ${d.label} (${kind === 'json' ? 'from its source ' + d.json : 'from the clip in the game'}): ${S.P.frames} frames`);
}
function setProject(P, name) {
  stopPlay();
  S.P = P; S.projectName = name; S.frame = 0; S.undo = []; S.redo = []; S.dirty = false; $('dirty').textContent = '';
  S.loop = { on: false, a: 0, b: P.frames - 1 }; $('tLoop').checked = false;
  tl.sel.clear(); S.selTrack = null;
  $('danceTitle').textContent = (name ? name + ' - ' : '') + (P.label || P.name);
  $('tFrame').max = P.frames - 1;
  evaluate();
  selectTrack(null);
  modsUI(); locksUI(); videoUI(); installUI();
  if (P.video && P.video.id != null && S.info.videos[P.video.id]) setVideo(P.video.id, P.video.name, '/video/' + P.video.id); else setVideo(null);
  refresh();
}
async function openDialog() {
  S.info = await api('/api/info');
  const d = S.info;
  let h = '<h3>Dances in the game (Features &gt; Celebrations)</h3><table>';
  d.dances.forEach((x, i) => {
    h += `<tr><td><b>${x.label}</b><br><span class="muted">${x.slot.replace('ANM_CELEBRATE_', '')} - custom row ${x.row - 37}${x.installed ? '' : ' - not installed yet'}</span></td><td class="r">` +
      (x.json ? `<button data-open="${i}" data-kind="json" title="${x.json}">Edit its source</button> ` : '') +
      (x.installed ? `<button data-open="${i}" data-kind="installed" title="Decode the clip the game plays now">Edit the clip in the game</button>` : '') + '</td></tr>';
  });
  h += '</table><h3>Your saved projects</h3>';
  h += d.projects.length ? '<table>' + d.projects.map(p => `<tr><td>${p.name}</td><td class="muted">${new Date(p.modified * 1000).toLocaleString()}</td><td class="r"><button data-proj="${p.name}">Open</button></td></tr>`).join('') + '</table>' : '<p class="muted">None yet. Save puts them in custom-animations\\projects.</p>';
  h += `<h3>Start from one of the game's own celebrations</h3><div class="row"><select id="oRetail">${d.retail_clips.map(n => `<option>${n}</option>`).join('')}</select><button id="oRetailGo">Copy it</button></div>`;
  const b = modal('Open', h);
  b.querySelectorAll('[data-open]').forEach(el => el.onclick = () => { closeModal(); openDance(d.dances[+el.dataset.open], el.dataset.kind).catch(e => status(e.message, true)); });
  b.querySelectorAll('[data-proj]').forEach(el => el.onclick = () => { closeModal(); openProject(el.dataset.proj).catch(e => status(e.message, true)); });
  b.querySelector('#oRetailGo').onclick = async () => {
    const slot = b.querySelector('#oRetail').value; closeModal();
    if (!await confirmDiscard()) return;
    const src = await loadSource({ kind: 'retail', slot });
    const P = projectFromSource(src, 'New dance'); P.slot = null; P.label = 'New dance';
    setProject(P, null); status('Copied the game\'s ' + slot + ' as a new dance; pick a free slot before installing');
  };
}
async function openProject(name) {
  if (!await confirmDiscard()) return;
  const P = await api('/api/project?name=' + encodeURIComponent(name));
  S.contacts = P.contacts || null;
  setProject(P, name);
  status('Opened project ' + name);
}
async function newDialog() {
  const h = `<p>A new dance starts from a standing pose, or from a copy of what is open now. Pick a free clip slot in "Put it in the game" before installing.</p>
  <div class="row"><label>Length <input type="number" id="nSec" value="4" min="1" max="16" step="0.5"> seconds</label><button id="nBlank" class="go">Blank standing pose</button></div>
  <div class="row"><button id="nCopy">Copy of the current dance</button></div>
  <p class="muted">Copies of the five custom dances or the game's own ones: Open, load it, then use this "Copy" button. The game plays clips of up to about 16.8 s.</p>`;
  const b = modal('New dance', h);
  b.querySelector('#nBlank').onclick = async () => {
    const sec = Math.max(1, Math.min(16.5, +b.querySelector('#nSec').value || 4)); closeModal();
    if (!await confirmDiscard()) return;
    S.contacts = null; setProject(K.blankProject(sec, 'New dance'), null);
    status('Blank dance, ' + sec + ' s: pick parts and pose them, frame by frame');
  };
  b.querySelector('#nCopy').onclick = () => {
    closeModal();
    const P = JSON.parse(JSON.stringify(S.P));
    P.slot = null; P.label = (S.P.label || 'Dance') + ' copy'; P.name = P.label;
    const c = S.contacts; setProject(P, null); S.contacts = c;
    status('Copied: this is a new dance now; pick a free slot before installing');
  };
}
async function save(asNew = false) {
  let name = S.projectName;
  if (!name || asNew) { name = await askName('Save project', S.P.label || 'My dance'); if (!name) return; }
  S.P.name = name; S.P.contacts = S.contacts; S.P.saved = Date.now();
  const r = await api('/api/project', { name, project: S.P });
  S.projectName = name; S.dirty = false; $('dirty').textContent = '';
  $('danceTitle').textContent = name + ' - ' + (S.P.label || name);
  status('Saved ' + r.path);
}

// ------------------------------------------------------------------ help
function help() {
  modal('How to use the Dance Editor', `
  <p>Make a celebration, tune it against a video, press <b>Install to game</b>, then pick it in <b>Features &gt; Celebrations</b>.</p>
  <h3>1. Open a dance</h3>
  <p><b>Open</b> lists the custom dances in the game. "Edit its source" loads the editable original (Carnell Stomp comes with its video timing and its planted feet); "Edit the clip in the game" decodes exactly what the game plays. <b>New</b> starts a blank standing dancer or a copy.</p>
  <h3>2. Look and play</h3>
  <ul><li><kbd>Space</kbd> plays/pauses, <kbd>Left</kbd>/<kbd>Right</kbd> step one frame (15 frames = 1 second, the game's rate).</li>
  <li>Camera buttons: Front, Side, Back, Top, 3/4. Drag to orbit, wheel to zoom, right-drag to pan.</li>
  <li>Tick <b>Loop range</b> and set <b>[ start</b> / <b>end ]</b> (or shift-drag on the top bar of the timeline) to repeat one move.</li></ul>
  <h3>3. Change a move</h3>
  <ul><li><b>Rotate part</b> (<kbd>R</kbd>): click a body part, drag the coloured rings. Or use the sliders and buttons (e.g. <b>Knee higher</b>) under "Selected part".</li>
  <li><b>Move hands/feet</b> (<kbd>G</kbd>): drag the yellow (hands) or blue (feet) balls; the arm or leg bends to reach. Pick the pelvis to move the whole body.</li>
  <li>Every change makes a <b>key</b> (diamond) at this frame. "Edits blend over" decides how far it fades into the frames around it: 0.4 s changes one move; "whole dance" changes it everywhere.</li>
  <li>Timeline: click a diamond to select (shift-click for more), drag to move, <kbd>Delete</kbd> to remove, <kbd>Ctrl+C</kbd>/<kbd>Ctrl+V</kbd> to copy to another frame, double-click a row to add a key. <b>Ease in/out</b> make a key start or stop softly; <b>Hold</b> freezes until the next key.</li>
  <li>Knees and elbows cannot bend backwards. <b>Mirror pose</b> swaps left/right for this moment, <b>Mirror whole dance</b> for all of it.</li></ul>
  <h3>4. Loosen it up</h3>
  <p><b>Bounce</b> = more up-and-down, <b>Looseness</b> = arms, chest and head follow a little late (loose body), <b>Speed</b> = faster/slower, and the per-part sliders make a leg or an arm move bigger (higher knees: Left/Right leg above 1). Double-click a slider to reset it.</p>
  <h3>5. Feet on the floor</h3>
  <p>A locked foot (red bar on the foot row) stays put while the hips move, so bounce and bigger moves do not make it skate. <b>Auto-plant feet</b> finds the planted steps.</p>
  <h3>6. Reference video</h3>
  <p>Pick a video; it follows the timeline. The slowed tutorial is about <b>1.9x slow</b>. To line it up: untick <b>Linked</b>, scrub the video to the moment that matches the current frame, press <b>Match video here</b>.</p>
  <h3>7. Put it in the game</h3>
  <p>Choose the menu name and a clip slot (a row's own slot replaces that dance; a "free" slot adds a new row), then <b>Install to game</b>. It is built at 15 fps in the game's own format and checked against the slot size (about 16.8 s at most). Restart the game if it is running, then <b>Features &gt; Celebrations</b>. SOFTDRINK on is fine. The disc files are never changed.</p>
  <h3>Keys</h3>
  <div class="helpgrid"><div><kbd>Space</kbd> play/pause</div><div><kbd>K</kbd> key the selected part</div><div><kbd>Ctrl+Z</kbd>/<kbd>Ctrl+Y</kbd> undo/redo</div><div><kbd>Ctrl+S</kbd> save</div><div><kbd>R</kbd> rotate tool, <kbd>G</kbd> move tool</div><div><kbd>[</kbd> <kbd>]</kbd> loop start/end</div><div><kbd>Home</kbd> first frame</div><div><kbd>F1</kbd> this help</div></div>
  `);
}

// ------------------------------------------------------------------ wiring
function wire() {
  $('bOpen').onclick = () => openDialog().catch(e => status(e.message, true));
  $('bNew').onclick = newDialog;
  $('bSave').onclick = () => save(false).catch(e => status(e.message, true));
  $('bSaveAs').onclick = () => save(true).catch(e => status(e.message, true));
  $('bUndo').onclick = undo; $('bRedo').onclick = redo;
  $('bHelp').onclick = help; $('mClose').onclick = closeModal;
  $('modal').addEventListener('pointerdown', e => { if (e.target === $('modal')) closeModal(); });
  $('bInstall').onclick = install;
  $('bInstallTop').onclick = () => { $('cardInstall').open = true; $('cardInstall').scrollIntoView({ behavior: 'smooth' }); install(); };
  document.querySelectorAll('[data-cam]').forEach(b => b.onclick = () => view.preset(b.dataset.cam));
  $('follow').onchange = e => { S.follow = e.target.checked; view.followRoot = S.follow ? S.E.root[frameInt()] : null; };
  const setMode = m => {
    view.setMode(m); $('mRotate').classList.toggle('on', m === 'rotate'); $('mMove').classList.toggle('on', m === 'move');
    selectTrack(S.selTrack);
  };
  $('mRotate').onclick = () => setMode('rotate'); $('mMove').onclick = () => setMode('move');
  $('tPlay').onclick = () => (S.playing ? stopPlay() : play());
  $('tStart').onclick = () => setFrame(S.loop.on ? S.loop.a : 0);
  $('tPrev').onclick = () => setFrame(frameInt() - 1); $('tNext').onclick = () => setFrame(frameInt() + 1);
  $('tFrame').onchange = e => setFrame(+e.target.value || 0);
  $('tLoop').onchange = e => { S.loop.on = e.target.checked; tl.draw(); };
  $('tLoopA').onclick = () => { S.loop.a = frameInt(); if (S.loop.b <= S.loop.a) S.loop.b = Math.min(S.P.frames - 1, S.loop.a + 15); S.loop.on = true; $('tLoop').checked = true; tl.draw(); };
  $('tLoopB').onclick = () => { S.loop.b = frameInt(); if (S.loop.a >= S.loop.b) S.loop.a = Math.max(0, S.loop.b - 15); S.loop.on = true; $('tLoop').checked = true; tl.draw(); };
  $('kAdd').onclick = () => addKeyAt(S.selTrack, frameInt());
  $('kDel').onclick = deleteKeys; $('kCopy').onclick = copyKeys; $('kPaste').onclick = pasteKeys;
  $('kEaseIn').onchange = e => setEase('ei', e.target.checked);
  $('kEaseOut').onchange = e => setEase('eo', e.target.checked);
  $('kHold').onchange = e => setEase('step', e.target.checked);
  $('spread').onchange = e => { S.spread = +e.target.value; };
  $('bKeyPose').onclick = keyWholePose; $('bCopyPose').onclick = copyPose; $('bPastePose').onclick = pastePose;
  $('bMirrorPose').onclick = mirrorPoseHere; $('bMirrorAll').onclick = mirrorAll;
  $('bLockL').onclick = () => lockFoot(0); $('bLockR').onclick = () => lockFoot(1); $('bAutoPlant').onclick = autoPlant;
  $('bModsReset').onclick = () => { pushUndo(); S.P.mods = { bounce: 1, loose: 0, speed: 1, amp: Object.fromEntries(Object.keys(K.GROUPS).map(g => [g, 1])) }; modsUI(); refresh(); };
  $('iSlot').onchange = () => { const s = S.info.slots.find(x => x.name === $('iSlot').value); if (s && s.row && !$('iLabel').value) $('iLabel').value = s.row; meter(); };
  // video
  $('videoSel').onchange = e => { const id = e.target.value; if (id === '') setVideo(null); else { const v = S.info.videos[+id]; setVideo(v.id, v.name, '/video/' + v.id); } markDirty(); };
  $('videoFile').onchange = e => { const f = e.target.files[0]; if (!f) return; setVideo(null); const v = video(); v.src = URL.createObjectURL(f); S.P.video.name = f.name; $('novideo').style.display = 'none'; status('Video: ' + f.name + ' (picked files are not remembered in the project)'); };
  $('vScale').onchange = e => { S.P.video.scale = Math.max(0.1, +e.target.value || 1); markDirty(); syncVideo(); };
  $('vOffset').onchange = e => { S.P.video.offset = +e.target.value || 0; markDirty(); syncVideo(); };
  $('vMap').onchange = e => { S.P.video.useMap = e.target.checked; syncVideo(); };
  $('vLinked').onchange = e => { S.linked = e.target.checked; video().controls = !S.linked; if (S.linked) syncVideo(); };
  $('vMatch').onclick = () => {
    const v = video(); if (!v.src) return status('Pick a video first', true);
    const f = frameInt();
    S.P.video.offset = +(v.currentTime - (videoTime(f) - S.P.video.offset)).toFixed(3);
    $('vOffset').value = S.P.video.offset.toFixed(2);
    S.linked = true; $('vLinked').checked = true; v.controls = false; markDirty(); syncVideo();
    status(`Video lined up: frame ${f} = video ${v.currentTime.toFixed(2)} s`);
  };
  // keyboard
  window.addEventListener('keydown', e => {
    if (!$('modal').classList.contains('hidden')) { if (e.key === 'Escape') closeModal(); return; }
    const tag = (e.target.tagName || '').toLowerCase();
    if ((tag === 'input' && e.target.type !== 'range' && e.target.type !== 'checkbox') || tag === 'select' || tag === 'textarea') return;
    const k = e.key.toLowerCase();
    if (e.ctrlKey && k === 'z') { e.preventDefault(); undo(); }
    else if (e.ctrlKey && (k === 'y' || (e.shiftKey && k === 'z'))) { e.preventDefault(); redo(); }
    else if (e.ctrlKey && k === 's') { e.preventDefault(); save(false).catch(er => status(er.message, true)); }
    else if (e.ctrlKey && k === 'c') { e.preventDefault(); copyKeys(); }
    else if (e.ctrlKey && k === 'v') { e.preventDefault(); pasteKeys(); }
    else if (e.ctrlKey) return;
    else if (k === ' ') { e.preventDefault(); S.playing ? stopPlay() : play(); }
    else if (k === 'arrowleft') { e.preventDefault(); setFrame(frameInt() - (e.shiftKey ? 5 : 1)); }
    else if (k === 'arrowright') { e.preventDefault(); setFrame(frameInt() + (e.shiftKey ? 5 : 1)); }
    else if (k === 'home') setFrame(S.loop.on ? S.loop.a : 0);
    else if (k === 'end') setFrame(S.loop.on ? S.loop.b : S.P.frames - 1);
    else if (k === 'delete' || k === 'backspace') deleteKeys();
    else if (k === 'k') addKeyAt(S.selTrack, frameInt());
    else if (k === 'r') setMode('rotate');
    else if (k === 'g' || k === 't') setMode('move');
    else if (k === '[') $('tLoopA').click();
    else if (k === ']') $('tLoopB').click();
    else if (k === 'f1') { e.preventDefault(); help(); }
    else if (k === 'escape') { tl.sel.clear(); selectTrack(null); }
  });
  window.addEventListener('beforeunload', e => { if (S.dirty) { e.preventDefault(); e.returnValue = ''; } });
}

async function main() {
  S.info = await api('/api/info');
  K.initSkeleton(S.info.skeleton);
  view = new View($('viewport'), cb);
  S.view = view; S.cb = cb;
  tl = new Timeline($('tl'), {
    scrub: f => setFrame(f),
    setLoop: (a, b) => { S.loop = { on: true, a, b }; $('tLoop').checked = true; tl.draw(); },
    selectTrack: (t, keep) => selectTrack(t, keep),
    selectionChanged: () => easeUI(),
    moveKeys, addKey: (t, f) => { setFrame(f); addKeyAt(t, f); },
  });
  wire();
  requestAnimationFrame(tick);
  const carnell = S.info.dances.find(d => /carnell/i.test(d.label)) || S.info.dances[0];
  if (carnell) await openDance(carnell, carnell.json ? 'json' : 'installed');
  else setProject(K.blankProject(4), null);
  if (S.info.game_running) status('NFL 2K5 is running: installs work after you close it (it reads the dances at start-up).');
}
main().catch(e => { console.error(e); status('Start-up failed: ' + e.message, true); });
