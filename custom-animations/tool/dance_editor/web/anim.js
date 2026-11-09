// NFL 2K5 Dance Editor -- animation core: quaternions, the 2K5 player
// skeleton, key interpolation, the evaluation pipeline (base motion -> keys ->
// limb amplify -> looseness -> bounce -> joint limits -> foot locks) and
// two-bone IK. Quaternions are [w, x, y, z]; positions are centimetres in the
// game's skeleton space (+x = the dancer's left, +y up, +z the way he faces).

export const NB = 25;
export const RATE = 15;
// packed clip channel c -> skeleton bone (bones 16/21 are derived wrist twists, not stored)
export const CH_BONE = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 17, 18, 19, 20, 22, 23, 24];
export const MIRROR = [0, 5, 6, 7, 8, 1, 2, 3, 4, 9, 10, 11, 12, 18, 19, 20, 21, 22, 13, 14, 15, 16, 17, 24, 23];
export const NAMES = ['Pelvis', 'Left thigh', 'Left shin', 'Left foot', 'Left toes', 'Right thigh', 'Right shin',
  'Right foot', 'Right toes', 'Waist', 'Chest', 'Neck', 'Head', 'Left shoulder', 'Left upper arm', 'Left forearm',
  'Left wrist twist', 'Left hand', 'Right shoulder', 'Right upper arm', 'Right forearm', 'Right wrist twist',
  'Right hand', 'Left pad', 'Right pad'];
// timeline / inspector order
export const EDITABLE = [0, 9, 10, 11, 12, 1, 2, 3, 4, 5, 6, 7, 8, 13, 14, 15, 17, 18, 19, 20, 22];
export const GROUPS = {
  hips: { label: 'Hips', bones: [0] }, spine: { label: 'Waist + chest', bones: [9, 10] },
  head: { label: 'Neck + head', bones: [11, 12] },
  lleg: { label: 'Left leg', bones: [1, 2, 3, 4] }, rleg: { label: 'Right leg', bones: [5, 6, 7, 8] },
  larm: { label: 'Left arm', bones: [13, 14, 15, 17] }, rarm: { label: 'Right arm', bones: [18, 19, 20, 22] },
};
// overlap depth for "looseness": how far down the chain from the hips
const DEPTH = { 9: 1, 10: 2, 11: 3, 12: 4, 13: 3, 18: 3, 23: 3, 24: 3, 14: 4, 19: 4, 15: 5, 20: 5, 17: 6, 22: 6 };
export const FLOOR = -15.5;                 // ground under the toe joints (retail dances stand them ~13 cm below root origin)

export let PARENT = [], LOC = [];
export const LIMBS = {};                    // IK chains
export const HINGE = {};                    // knee/elbow hinge axis + limits (degrees)

export function initSkeleton(bones) {
  PARENT = bones.map(b => b.parent);
  LOC = bones.map(b => b.local_cm.slice());
  const add = (a, b) => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
  // name: [parent of upper, upper, mid, end bone, lower vector (mid frame), end-rotation bone]
  const mk = (pp, up, mid, end, lower) => ({ pp, up, mid, end, upper0: LOC[mid].slice(), lower0: lower,
    a: vlen(LOC[mid]), b: vlen(lower), n0: vnorm(vcross(LOC[mid], lower)) });
  LIMBS.lfoot = mk(0, 1, 2, 3, LOC[3]);
  LIMBS.rfoot = mk(0, 5, 6, 7, LOC[7]);
  LIMBS.lhand = mk(13, 14, 15, 17, add(LOC[16], LOC[17]));
  LIMBS.rhand = mk(18, 19, 20, 22, add(LOC[21], LOC[22]));
  // hinge: rotation of the mid bone about n0 (positive = more bend). Rest knees ~11 deg, elbows ~13 deg.
  HINGE[2] = { n: LIMBS.lfoot.n0, lo: -13, hi: 150 };
  HINGE[6] = { n: LIMBS.rfoot.n0, lo: -13, hi: 150 };
  HINGE[15] = { n: LIMBS.lhand.n0, lo: -16, hi: 150 };
  HINGE[20] = { n: LIMBS.rhand.n0, lo: -16, hi: 150 };
}

// ------------------------------------------------------------------ vectors / quaternions
export const vadd = (a, b) => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
export const vsub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
export const vscale = (a, s) => [a[0] * s, a[1] * s, a[2] * s];
export const vdot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
export const vcross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
export const vlen = a => Math.hypot(a[0], a[1], a[2]);
export const vnorm = a => { const l = vlen(a) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
export const vlerp = (a, b, t) => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t];
export const QI = () => [1, 0, 0, 0];

export function qmul(a, b) {
  return [a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
    a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
    a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1],
    a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0]];
}
export const qconj = q => [q[0], -q[1], -q[2], -q[3]];
export function qnorm(q) { const l = Math.hypot(q[0], q[1], q[2], q[3]) || 1; return [q[0] / l, q[1] / l, q[2] / l, q[3] / l]; }
export function qrot(q, v) {
  const [w, x, y, z] = q;
  const tx = 2 * (y * v[2] - z * v[1]), ty = 2 * (z * v[0] - x * v[2]), tz = 2 * (x * v[1] - y * v[0]);
  return [v[0] + w * tx + (y * tz - z * ty), v[1] + w * ty + (z * tx - x * tz), v[2] + w * tz + (x * ty - y * tx)];
}
export function qaxis(axis, deg) {
  const h = deg * Math.PI / 360, s = Math.sin(h), n = vnorm(axis);
  return [Math.cos(h), n[0] * s, n[1] * s, n[2] * s];
}
export function qslerp(a, b, t) {
  let d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  let bb = b;
  if (d < 0) { d = -d; bb = [-b[0], -b[1], -b[2], -b[3]]; }
  if (d > 0.9995) return qnorm([a[0] + (bb[0] - a[0]) * t, a[1] + (bb[1] - a[1]) * t, a[2] + (bb[2] - a[2]) * t, a[3] + (bb[3] - a[3]) * t]);
  const th = Math.acos(d), s = Math.sin(th), wa = Math.sin((1 - t) * th) / s, wb = Math.sin(t * th) / s;
  return [a[0] * wa + bb[0] * wb, a[1] * wa + bb[1] * wb, a[2] * wa + bb[2] * wb, a[3] * wa + bb[3] * wb];
}
export function qangle(q) { return 2 * Math.acos(Math.min(1, Math.abs(q[0]))) * 180 / Math.PI; }
// q^k about its own axis (k may be > 1: exaggerate)
export function qpow(q, k) {
  if (q[0] < 0) q = [-q[0], -q[1], -q[2], -q[3]];
  const s = Math.hypot(q[1], q[2], q[3]);
  if (s < 1e-9) return QI();
  let ang = 2 * Math.atan2(s, q[0]) * k;
  ang = Math.max(-Math.PI * 0.98, Math.min(Math.PI * 0.98, ang));
  const h = Math.sin(ang / 2) / s;
  return [Math.cos(ang / 2), q[1] * h, q[2] * h, q[3] * h];
}
export function qToMat(q) {
  const [w, x, y, z] = q;
  return [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
    [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
    [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]];
}
export function matToQ(m) {
  const tr = m[0][0] + m[1][1] + m[2][2];
  let w, x, y, z;
  if (tr > 0) { const s = Math.sqrt(tr + 1) * 2; w = s / 4; x = (m[2][1] - m[1][2]) / s; y = (m[0][2] - m[2][0]) / s; z = (m[1][0] - m[0][1]) / s; }
  else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) { const s = Math.sqrt(1 + m[0][0] - m[1][1] - m[2][2]) * 2; w = (m[2][1] - m[1][2]) / s; x = s / 4; y = (m[0][1] + m[1][0]) / s; z = (m[0][2] + m[2][0]) / s; }
  else if (m[1][1] > m[2][2]) { const s = Math.sqrt(1 + m[1][1] - m[0][0] - m[2][2]) * 2; w = (m[0][2] - m[2][0]) / s; x = (m[0][1] + m[1][0]) / s; y = s / 4; z = (m[1][2] + m[2][1]) / s; }
  else { const s = Math.sqrt(1 + m[2][2] - m[0][0] - m[1][1]) * 2; w = (m[1][0] - m[0][1]) / s; x = (m[0][2] + m[2][0]) / s; y = (m[1][2] + m[2][1]) / s; z = s / 4; }
  return qnorm([w, x, y, z]);
}
// rotation whose columns are (v, n, v x n) -- v, n orthonormal
function basis(v, n) {
  v = vnorm(v); n = vnorm(vsub(n, vscale(v, vdot(n, v))));
  const c = vcross(v, n);
  return [[v[0], n[0], c[0]], [v[1], n[1], c[1]], [v[2], n[2], c[2]]];
}
function mmulT(a, b) {        // a * b^T
  const r = [[0, 0, 0], [0, 0, 0], [0, 0, 0]];
  for (let i = 0; i < 3; i++) for (let j = 0; j < 3; j++) r[i][j] = a[i][0] * b[j][0] + a[i][1] * b[j][1] + a[i][2] * b[j][2];
  return r;
}
// Euler XYZ (degrees) <-> quaternion, q = Rx * Ry * Rz
export function eulerToQ(e) { return qmul(qmul(qaxis([1, 0, 0], e[0]), qaxis([0, 1, 0], e[1])), qaxis([0, 0, 1], e[2])); }
export function qToEuler(q) {
  const m = qToMat(q), d = 180 / Math.PI;
  const y = Math.asin(Math.max(-1, Math.min(1, m[0][2])));
  return [Math.atan2(-m[1][2], m[2][2]) * d, y * d, Math.atan2(-m[0][1], m[0][0]) * d];
}
export const mirrorQ = q => [q[0], q[1], -q[2], -q[3]];

// ------------------------------------------------------------------ forward kinematics
export function fk(local, root) {
  const W = new Array(NB), pos = new Array(NB);
  for (let i = 0; i < NB; i++) {
    const p = PARENT[i];
    if (p < 0) { W[i] = local[i]; pos[i] = root.slice(); }
    else { W[i] = qnorm(qmul(W[p], local[i])); pos[i] = vadd(pos[p], qrot(W[p], LOC[i])); }
  }
  return { W, pos };
}

// ------------------------------------------------------------------ keys
// Easing between keys: each key has ei (ease into it) and eo (ease out of it);
// both on = smooth, both off = linear. step = hold the value until the next key.
export function easeU(u, eo, ei) {
  const m0 = eo ? 0 : 1, m1 = ei ? 0 : 1;
  const u2 = u * u, u3 = u2 * u;
  return (u3 - 2 * u2 + u) * m0 + (-2 * u3 + 3 * u2) + (u3 - u2) * m1;
}
function bracket(keys, f) {
  if (!keys || !keys.length) return null;
  if (f <= keys[0].f) return [keys[0], keys[0], 0];
  const last = keys[keys.length - 1];
  if (f >= last.f) return [last, last, 0];
  let i = 0;
  while (i < keys.length - 2 && keys[i + 1].f <= f) i++;
  const k0 = keys[i], k1 = keys[i + 1];
  if (k0.step) return [k0, k0, 0];
  return [k0, k1, easeU((f - k0.f) / (k1.f - k0.f), k0.eo !== false, k1.ei !== false)];
}
export function keyQ(keys, f) {
  const b = bracket(keys, f);
  if (!b) return null;
  return b[0] === b[1] ? b[0].q : qslerp(b[0].q, b[1].q, b[2]);
}
export function keyRoot(keys, f) {
  const b = bracket(keys, f);
  if (!b) return null;
  const [k0, k1, u] = b;
  return { p: vlerp(k0.p, k1.p, u), yaw: k0.yaw + (k1.yaw - k0.yaw) * u };
}
export function sortKeys(arr) { arr.sort((a, b) => a.f - b.f); return arr; }

// ------------------------------------------------------------------ joint limits
// Twist about the hinge axis is clamped; the rest (swing) is kept. Within the
// limits nothing changes, so imported motion stays exactly as it was.
export function hingeClamp(b, q) {
  const h = HINGE[b];
  if (!h) return q;
  const n = h.n, v = [q[1], q[2], q[3]], d = vdot(v, n);
  let tw = qnorm([q[0], n[0] * d, n[1] * d, n[2] * d]);
  if (tw[0] < 0) tw = tw.map(x => -x);
  const ang = 2 * Math.atan2(vdot([tw[1], tw[2], tw[3]], n), tw[0]) * 180 / Math.PI;
  const c = Math.max(h.lo, Math.min(h.hi, ang));
  if (Math.abs(c - ang) < 1e-6) return q;
  const swing = qmul(q, qconj(tw));
  return qnorm(qmul(swing, qaxis(n, c)));
}
export function hingeAngle(b, q) {
  const h = HINGE[b]; if (!h) return 0;
  const n = h.n, d = vdot([q[1], q[2], q[3]], n);
  let tw = qnorm([q[0], n[0] * d, n[1] * d, n[2] * d]);
  if (tw[0] < 0) tw = tw.map(x => -x);
  return 2 * Math.atan2(vdot([tw[1], tw[2], tw[3]], n), tw[0]) * 180 / Math.PI;
}

// ------------------------------------------------------------------ two-bone IK
// Returns new WORLD rotations of the upper and mid bones that put the chain end
// at target T, bending in the limb's current hinge plane (knees stay forward,
// elbows back). `W` and `pos` are the chain's current FK.
export function solveLimb(limb, W, pos, T) {
  const L = LIMBS[limb];
  const S = pos[L.up];
  let n = qrot(W[L.up], L.n0);                       // current hinge axis in world
  let e = vsub(T, S);
  let dist = vlen(e);
  const maxR = (L.a + L.b) * 0.997, minR = Math.abs(L.a - L.b) + 0.15 * Math.min(L.a, L.b);
  const eh = dist > 1e-6 ? vscale(e, 1 / dist) : [0, -1, 0];
  dist = Math.max(minR, Math.min(maxR, dist));
  n = vsub(n, vscale(eh, vdot(n, eh)));
  if (vlen(n) < 1e-4) n = vcross(eh, [0, 0, 1]);
  n = vnorm(n);
  const d = vnorm(vcross(eh, n));                    // the way the joint bends out
  const cosA = Math.max(-1, Math.min(1, (L.a * L.a + dist * dist - L.b * L.b) / (2 * L.a * dist)));
  const sinA = Math.sqrt(Math.max(0, 1 - cosA * cosA));
  const K = vadd(S, vadd(vscale(eh, L.a * cosA), vscale(d, L.a * sinA)));
  const Tc = vadd(S, vscale(eh, dist));
  const Wu = matToQ(mmulT(basis(vsub(K, S), n), basis(L.upper0, L.n0)));
  const Wm = matToQ(mmulT(basis(vsub(Tc, K), n), basis(L.lower0, L.n0)));
  return { Wu, Wm, knee: K, end: Tc };
}

// ------------------------------------------------------------------ project
export function blankProject(seconds = 4, name = 'New dance') {
  const N = Math.max(2, Math.round(seconds * RATE) + 1);
  const pose = standPose();
  return newProject(name, Array.from({ length: N }, () => pose.map(q => q.slice())),
    Array.from({ length: N }, () => [0, 90.5, 0]), { kind: 'blank' });
}
export function standPose() {
  const p = Array.from({ length: NB }, QI);
  // arms down at the sides, soft elbows, knees a touch bent
  p[14] = qaxis([0, 0, 1], -70); p[19] = qaxis([0, 0, 1], 70);
  p[15] = qaxis(LIMBS.lhand.n0, 18); p[20] = qaxis(LIMBS.rhand.n0, 18);
  p[1] = qaxis([1, 0, 0], -8); p[5] = qaxis([1, 0, 0], -8);
  p[2] = qaxis([1, 0, 0], 14); p[6] = qaxis([1, 0, 0], 14);
  p[3] = qaxis([1, 0, 0], -6); p[7] = qaxis([1, 0, 0], -6);
  return p;
}
export function newProject(name, bones, root, source) {
  return {
    format: 'nfl2k5-dance-project', version: 1, name, label: name, slot: null,
    rate: RATE, frames: bones.length, base: { rot: bones, root }, source,
    keys: {}, locks: [],
    mods: { bounce: 1, loose: 0, speed: 1, amp: { hips: 1, spine: 1, head: 1, lleg: 1, rleg: 1, larm: 1, rarm: 1 } },
    video: { id: null, name: null, offset: 0, scale: 1.9, useMap: true }, vmap: null, created: Date.now(),
  };
}
// resample a dense source to the editor's 15 fps
export function resample(bones, root, rate) {
  if (Math.abs(rate - RATE) < 1e-6) return { bones, root };
  const N = bones.length, dur = (N - 1) / rate, M = Math.floor(dur * RATE + 1e-6) + 1;
  const ob = [], or = [];
  for (let k = 0; k < M; k++) {
    const c = k / RATE * rate, a = Math.min(N - 1, Math.floor(c)), b = Math.min(N - 1, a + 1), u = c - a;
    ob.push(bones[a].map((q, i) => qslerp(q, bones[b][i], u)));
    or.push(vlerp(root[a], root[b], u));
  }
  return { bones: ob, root: or };
}

// ------------------------------------------------------------------ evaluation pipeline
function meanQ(list) {
  const r = list[0].slice();
  const acc = [0, 0, 0, 0];
  for (const q of list) {
    const s = (q[0] * r[0] + q[1] * r[1] + q[2] * r[2] + q[3] * r[3]) < 0 ? -1 : 1;
    for (let i = 0; i < 4; i++) acc[i] += q[i] * s;
  }
  return qnorm(acc);
}
function smoothSeries(y, radius) {
  const N = y.length, out = new Array(N);
  const sig = radius / 2;
  for (let i = 0; i < N; i++) {
    let s = 0, w = 0;
    for (let j = -radius; j <= radius; j++) {
      const k = Math.max(0, Math.min(N - 1, i + j)), g = Math.exp(-(j * j) / (2 * sig * sig));
      s += y[k] * g; w += g;
    }
    out[i] = s / w;
  }
  return out;
}

export function evaluate(P) {
  const N = P.frames, base = P.base, keys = P.keys || {}, mods = P.mods;
  // 1. base motion + keys (the layer the user edits)
  const s1 = new Array(N), r1 = new Array(N), keep = new Array(N);
  const trackBones = Object.keys(keys).filter(k => k !== 'root' && keys[k].length).map(Number);
  for (let f = 0; f < N; f++) {
    const loc = base.rot[f].map(q => q.slice());
    for (const b of trackBones) loc[b] = qnorm(qmul(loc[b], keyQ(keys[b], f)));
    let root = base.root[f].slice();
    const rk = keys.root && keys.root.length ? keyRoot(keys.root, f) : null;
    if (rk) {
      root = vadd(root, rk.p);
      if (rk.yaw) loc[0] = qnorm(qmul(qaxis([0, 1, 0], rk.yaw), loc[0]));
    }
    s1[f] = loc; r1[f] = root;
  }
  // feet for "keep" locks: the dance's own planted feet (base root and pelvis, legs as keyed)
  const hasKeep = (P.locks || []).some(l => l.mode === 'keep');
  if (hasKeep) {
    for (let f = 0; f < N; f++) {
      const loc = s1[f].slice(); loc[0] = base.rot[f][0];
      const r = fk(loc, base.root[f]);
      keep[f] = [{ p: r.pos[3], q: r.W[3] }, { p: r.pos[7], q: r.W[7] }];
    }
  }
  // 2. per-limb amplify about each bone's average pose over the dance
  let s2 = s1;
  const amp = mods.amp || {};
  const ampBones = [];
  for (const g in GROUPS) if (Math.abs((amp[g] ?? 1) - 1) > 1e-3) for (const b of GROUPS[g].bones) ampBones.push([b, amp[g]]);
  if (ampBones.length) {
    s2 = s1.map(l => l.slice());
    for (const [b, k] of ampBones) {
      const m = meanQ(s1.map(l => l[b])), mi = qconj(m);
      for (let f = 0; f < N; f++) s2[f][b] = qnorm(qmul(m, qpow(qmul(mi, s1[f][b]), k)));
    }
  }
  // 3. looseness: overlapping action -- bones further up the chain follow later
  let s3 = s2;
  const loose = mods.loose || 0;
  if (loose > 1e-3) {
    s3 = s2.map(l => l.slice());
    for (const b in DEPTH) {
      const delay = loose * 0.55 * DEPTH[b];
      for (let f = 0; f < N; f++) {
        const t = Math.max(0, f - delay), a = Math.floor(t), c = Math.min(N - 1, a + 1);
        s3[f][b] = qslerp(s2[a][b], s2[c][b], t - a);
      }
    }
  }
  // 4. bounce: scale the hips' up-and-down around their smoothed height
  let r4 = r1;
  const bounce = mods.bounce ?? 1;
  if (Math.abs(bounce - 1) > 1e-3) {
    const y = r1.map(r => r[1]), sm = smoothSeries(y, 5);
    r4 = r1.map((r, f) => [r[0], sm[f] + (y[f] - sm[f]) * bounce, r[2]]);
  }
  // 5. joint limits (knees and elbows never bend backwards)
  const loc5 = s3.map(l => l.map((q, b) => (HINGE[b] ? hingeClamp(b, q) : q)));
  // 6. foot locks: a planted foot does not slide
  const final = loc5;
  const locks = P.locks || [];
  const lockW = Array.from({ length: N }, () => [0, 0]);
  if (locks.length) {
    for (let f = 0; f < N; f++) {
      for (const lk of locks) {
        const a = lk.a, b = lk.b, ramp = 2;
        let w = 0;
        if (f >= a && f <= b) w = 1;
        else if (f < a && f >= a - ramp) w = 1 - (a - f) / (ramp + 1);
        else if (f > b && f <= b + ramp) w = 1 - (f - b) / (ramp + 1);
        if (w > lockW[f][lk.side]) lockW[f][lk.side] = w;
      }
    }
    // pin targets come from the pose before locks at the lock's first frame
    const pinT = locks.map(lk => {
      if (lk.mode === 'keep') return null;
      const r = fk(final[lk.a], r4[lk.a]);
      const e = lk.side === 0 ? 3 : 7;
      return { p: r.pos[e], q: r.W[e] };
    });
    for (let f = 0; f < N; f++) {
      for (let side = 0; side < 2; side++) {
        const w = lockW[f][side];
        if (w <= 0) continue;
        // the lock covering f (or the nearest one for the ramps)
        let best = null, bd = 1e9;
        locks.forEach((lk, i) => {
          if (lk.side !== side) return;
          const dd = f < lk.a ? lk.a - f : f > lk.b ? f - lk.b : 0;
          if (dd < bd) { bd = dd; best = i; }
        });
        const lk = locks[best];
        const tgt = lk.mode === 'keep' ? keep[f][side] : pinT[best];
        const limb = side === 0 ? 'lfoot' : 'rfoot', L = LIMBS[limb];
        const r = fk(final[f], r4[f]);
        const T = vlerp(r.pos[L.end], tgt.p, w);
        const qd = r.W[L.end], qt = tgt.q;
        if (vlen(vsub(T, r.pos[L.end])) < 0.05 && Math.abs(qd[0] * qt[0] + qd[1] * qt[1] + qd[2] * qt[2] + qd[3] * qt[3]) > 0.999999) continue;   // already planted: leave the leg exactly as it is
        const sol = solveLimb(limb, r.W, r.pos, T);
        const footW = qslerp(r.W[L.end], tgt.q, w);
        const Wp = r.W[L.pp];
        final[f][L.up] = qnorm(qmul(qconj(Wp), sol.Wu));
        final[f][L.mid] = hingeClamp(L.mid, qnorm(qmul(qconj(sol.Wu), sol.Wm)));
        final[f][L.end] = qnorm(qmul(qconj(sol.Wm), footW));
      }
    }
  }
  return { N, s1, r1, local: final, root: r4, lockW };
}

// pose at a fractional frame from an evaluation (for smooth playback)
export function poseAt(E, t) {
  const N = E.N;
  t = Math.max(0, Math.min(N - 1, t));
  const a = Math.floor(t), b = Math.min(N - 1, a + 1), u = t - a;
  if (u < 1e-4) return { local: E.local[a], root: E.root[a] };
  return { local: E.local[a].map((q, i) => qslerp(q, E.local[b][i], u)), root: vlerp(E.root[a], E.root[b], u) };
}

// the clip the game gets: 15 fps, speed applied, channels in packed order
export function bake(P, E) {
  const sp = Math.max(0.25, Math.min(4, P.mods.speed || 1));
  const N = E.N, M = Math.floor((N - 1) / sp + 1e-6) + 1;
  const rot = [], traj = [];
  let prev = null;
  for (let k = 0; k < M; k++) {
    const p = poseAt(E, Math.min(N - 1, k * sp));
    const ch = CH_BONE.map(b => p.local[b].slice());
    if (prev) ch.forEach((q, c) => { if (q[0] * prev[c][0] + q[1] * prev[c][1] + q[2] * prev[c][2] + q[3] * prev[c][3] < 0) ch[c] = q.map(v => -v); });
    prev = ch;
    rot.push(ch);
    traj.push([p.root[0] * 10, p.root[1] * 10, p.root[2] * 10]);
  }
  return { rate_hz: RATE, rotations_wxyz: rot, trajectory_mm: traj, frames: M };
}
export function clipBytes(slot, frames) {
  const nameBytes = 2 * (slot || 'ANM_CELEBRATE_USER_L_25').length + 2;
  const root = (0x20 + nameBytes + 3) & ~3, traj = root + 0x34 + 4;
  const rot = (traj + 8 * frames + 3) & ~3;
  return 32 + rot + 4 * 23 * frames;
}
export function bakedFrames(P) {
  const sp = Math.max(0.25, Math.min(4, P.mods.speed || 1));
  return Math.floor((P.frames - 1) / sp + 1e-6) + 1;
}

// ------------------------------------------------------------------ mirror
export function mirrorPose(local, root) {
  const out = new Array(NB);
  for (let i = 0; i < NB; i++) out[MIRROR[i]] = mirrorQ(local[i]);
  return { local: out, root: [-root[0], root[1], root[2]] };
}
export function mirrorProject(P) {
  const rot = P.base.rot.map(l => { const o = new Array(NB); for (let i = 0; i < NB; i++) o[MIRROR[i]] = mirrorQ(l[i]); return o; });
  const root = P.base.root.map(r => [-r[0], r[1], r[2]]);
  const keys = {};
  for (const t in P.keys) {
    if (t === 'root') keys.root = P.keys.root.map(k => ({ ...k, p: [-k.p[0], k.p[1], k.p[2]], yaw: -k.yaw }));
    else keys[MIRROR[+t]] = P.keys[t].map(k => ({ ...k, q: mirrorQ(k.q) }));
  }
  const locks = P.locks.map(l => ({ ...l, side: 1 - l.side }));
  const amp = { ...P.mods.amp };
  [amp.lleg, amp.rleg] = [P.mods.amp.rleg, P.mods.amp.lleg];
  [amp.larm, amp.rarm] = [P.mods.amp.rarm, P.mods.amp.larm];
  return { ...P, base: { rot, root }, keys, locks, mods: { ...P.mods, amp } };
}

// ------------------------------------------------------------------ planted-foot detection
export function detectPlants(P, E, contacts) {
  const N = E.N, out = [];
  for (let side = 0; side < 2; side++) {
    const planted = new Array(N).fill(false);
    if (contacts && contacts.length === N) {
      for (let f = 0; f < N; f++) planted[f] = !!contacts[f][side];
    } else {
      const e = side === 0 ? 3 : 7;
      const P3 = [];
      for (let f = 0; f < N; f++) P3.push(fk(E.s1[f], E.r1[f]).pos[e]);
      const low = Math.min(...P3.map(p => p[1]));
      for (let f = 0; f < N; f++) {
        const a = P3[Math.max(0, f - 1)], b = P3[Math.min(N - 1, f + 1)];
        const sp = Math.hypot(b[0] - a[0], b[2] - a[2]) / 2;
        planted[f] = P3[f][1] < low + 5 && sp < 1.2;
      }
    }
    let f = 0;
    while (f < N) {
      if (!planted[f]) { f++; continue; }
      let g = f;
      while (g + 1 < N && planted[g + 1]) g++;
      if (g - f >= 2) out.push({ side, a: f, b: g, mode: 'keep' });
      f = g + 1;
    }
  }
  return out;
}
