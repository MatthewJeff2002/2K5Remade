// NFL 2K5 Dance Editor -- 3D viewport (three.js): a shaded stand-in body on
// the 2K5 skeleton, click-to-select bones, rotate gizmo, IK handles, camera presets.
import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { TransformControls } from 'three/addons/controls/TransformControls.js';
import * as K from './anim.js';

const V3 = a => new THREE.Vector3(a[0], a[1], a[2]);
const Q3 = q => new THREE.Quaternion(q[1], q[2], q[3], q[0]);
const UP = new THREE.Vector3(0, 1, 0);
const HANDLES = { lfoot: 3, rfoot: 7, lhand: 17, rhand: 22 };

export class View {
  constructor(el, cb) {
    this.el = el; this.cb = cb;
    this.renderer = new THREE.WebGLRenderer({ antialias: true, preserveDrawingBuffer: true });
    this.renderer.setPixelRatio(Math.min(2, window.devicePixelRatio || 1));
    this.renderer.shadowMap.enabled = true;
    el.appendChild(this.renderer.domElement);
    this.scene = new THREE.Scene();
    this.scene.background = new THREE.Color(0x1d2127);
    this.camera = new THREE.PerspectiveCamera(34, 1, 5, 5000);
    this.orbit = new OrbitControls(this.camera, this.renderer.domElement);
    this.orbit.target.set(0, 80, 0);
    this.orbit.enableDamping = true;
    this.preset('front');
    this.lights();
    this.ground();
    this.buildBody();
    this.selected = null; this.hover = null; this.mode = 'rotate';
    this.proxy = new THREE.Object3D(); this.scene.add(this.proxy);
    this.gizmo = new TransformControls(this.camera, this.renderer.domElement);
    this.gizmo.setSize(0.85);
    this.gizmo.addEventListener('dragging-changed', e => {
      this.orbit.enabled = !e.value;
      if (e.value) { this.beginDrag(); this.cb.dragStart?.(this.drag); }
      else { const d = this.drag; this.drag = null; this.cb.dragEnd?.(d); this.placeProxy(); }
    });
    this.gizmo.addEventListener('objectChange', () => {
      if (!this.drag) return;
      if (this.drag.kind === 'rotate') this.cb.dragRotate?.(this.drag, [this.proxy.quaternion.w, this.proxy.quaternion.x, this.proxy.quaternion.y, this.proxy.quaternion.z]);
      else this.cb.dragMove?.(this.drag, [this.proxy.position.x, this.proxy.position.y, this.proxy.position.z]);
    });
    this.scene.add(this.gizmo);
    this.ray = new THREE.Raycaster();
    const dom = this.renderer.domElement;
    let down = null;
    dom.addEventListener('pointerdown', e => { down = [e.clientX, e.clientY]; });
    dom.addEventListener('pointerup', e => {
      if (!down || this.gizmo.dragging) return;
      const moved = Math.hypot(e.clientX - down[0], e.clientY - down[1]);
      down = null;
      if (moved > 4 || e.button !== 0) return;
      const hit = this.pick(e);
      if (hit && hit.handle) this.cb.pickHandle?.(hit.handle);
      else this.cb.pick?.(hit ? hit.bone : null);
    });
    dom.addEventListener('pointermove', e => {
      if (this.gizmo.dragging) return;
      const hit = this.pick(e);
      const h = hit ? (hit.handle ? 'h:' + hit.handle : hit.bone) : null;
      if (h !== this.hover) { this.hover = h; this.paint(); dom.style.cursor = h != null ? 'pointer' : 'default'; }
    });
    new ResizeObserver(() => this.resize()).observe(el);
    this.resize();
    const loop = () => { requestAnimationFrame(loop); this.orbit.update(); this.renderer.render(this.scene, this.camera); };
    loop();
  }

  lights() {
    this.scene.add(new THREE.HemisphereLight(0xdfe8ff, 0x3a3328, 1.6));
    const d = new THREE.DirectionalLight(0xffffff, 2.2);
    d.position.set(120, 320, 220); d.castShadow = true;
    d.shadow.mapSize.set(2048, 2048);
    Object.assign(d.shadow.camera, { left: -200, right: 200, top: 200, bottom: -200, near: 10, far: 900 });
    this.scene.add(d);
    const r = new THREE.DirectionalLight(0x9fb7ff, 0.7); r.position.set(-200, 120, -150); this.scene.add(r);
  }

  ground() {
    const g = new THREE.Mesh(new THREE.CircleGeometry(420, 64), new THREE.MeshStandardMaterial({ color: 0x2f6b3a, roughness: 0.95 }));
    g.rotation.x = -Math.PI / 2; g.position.y = K.FLOOR; g.receiveShadow = true;
    this.scene.add(g);
    const grid = new THREE.GridHelper(800, 16, 0xa8d8b0, 0x5f9a68);
    grid.position.y = K.FLOOR + 0.05; grid.material.transparent = true; grid.material.opacity = 0.35;
    this.scene.add(grid);
    // yard-line style stripe and a "front" arrow so the facing is obvious
    const arrow = new THREE.Mesh(new THREE.ConeGeometry(7, 18, 3), new THREE.MeshBasicMaterial({ color: 0xffffff, transparent: true, opacity: 0.5 }));
    arrow.rotation.x = Math.PI / 2; arrow.position.set(0, K.FLOOR + 0.2, 70); this.scene.add(arrow);
    this.pathLine = new THREE.Line(new THREE.BufferGeometry(), new THREE.LineBasicMaterial({ color: 0xffe066, transparent: true, opacity: 0.6 }));
    this.scene.add(this.pathLine);
    this.lockRings = [0, 1].map(() => {
      const m = new THREE.Mesh(new THREE.RingGeometry(9, 12, 32), new THREE.MeshBasicMaterial({ color: 0xff4d4d, transparent: true, opacity: 0.85, side: THREE.DoubleSide }));
      m.rotation.x = -Math.PI / 2; m.visible = false; this.scene.add(m); return m;
    });
  }

  buildBody() {
    const C = {
      left: 0xf29a3a, right: 0xb85d1c, jersey: 0x2c5aa0, pants: 0xd8d8d0, helmet: 0xe8e8ee, mask: 0x333333,
      skin: 0x8a5a3c, shoe: 0x202020, joint: 0x444a55,
    };
    this.mats = {};
    const mat = (key, color) => (this.mats[key] = this.mats[key] || new THREE.MeshStandardMaterial({ color, roughness: 0.55, metalness: 0.05 }));
    this.parts = [];
    const cyl = new THREE.CylinderGeometry(1, 1, 1, 18, 1);
    const sph = new THREE.SphereGeometry(1, 24, 16);
    const box = new THREE.BoxGeometry(1, 1, 1);
    const add = (geo, m, owner, update) => {
      const mesh = new THREE.Mesh(geo, m.clone());
      mesh.castShadow = true; mesh.userData.bone = owner; mesh.userData.base = m.color.getHex();
      this.scene.add(mesh); this.parts.push({ mesh, update, owner });
    };
    const seg = (a, b, r, owner, color, rb = r) => {
      add(cyl, mat('c' + color, color), owner, (mesh, P) => {
        const pa = V3(P.pos[a]), pb = V3(P.pos[b]), d = pb.clone().sub(pa), len = d.length();
        mesh.position.copy(pa).add(pb).multiplyScalar(0.5);
        mesh.quaternion.setFromUnitVectors(UP, d.normalize());
        mesh.scale.set((r + rb) / 2, len, (r + rb) / 2);
      });
      add(sph, mat('c' + color, color), owner, (mesh, P) => { mesh.position.copy(V3(P.pos[b])); mesh.scale.setScalar(rb * 1.02); });
    };
    const ell = (bone, owner, color, off, scl, geo = sph) => {
      add(geo, mat('c' + color, color), owner, (mesh, P) => {
        const q = Q3(P.W[bone]);
        mesh.position.copy(V3(P.pos[bone])).add(V3(off).applyQuaternion(q));
        mesh.quaternion.copy(q); mesh.scale.set(scl[0], scl[1], scl[2]);
      });
    };
    // legs
    seg(1, 2, 7.6, 1, C.pants, 6.2); seg(2, 3, 6.0, 2, C.left, 4.6);
    seg(5, 6, 7.6, 5, C.pants, 6.2); seg(6, 7, 6.0, 6, C.right, 4.6);
    ell(3, 3, C.shoe, [1.2, -6.2, 3.4], [9.5, 7.5, 21], box); ell(7, 7, C.shoe, [-1.2, -6.2, 3.4], [9.5, 7.5, 21], box);
    ell(4, 4, C.left, [0, -1.6, 4.2], [9, 4.6, 8.5], box); ell(8, 8, C.right, [0, -1.6, 4.2], [9, 4.6, 8.5], box);
    // hips / torso / head
    ell(0, 0, C.pants, [0, 1.5, -1], [17, 11, 12.5]);
    seg(0, 1, 7.4, 0, C.pants); seg(0, 5, 7.4, 0, C.pants);
    ell(9, 9, C.jersey, [0, 12, -2.2], [15, 15, 11]);
    ell(10, 10, C.jersey, [0, 11, 1.5], [20.5, 16, 13.5]);
    ell(23, 13, C.jersey, [0, -2, -3], [9.5, 6, 11]); ell(24, 18, C.jersey, [0, -2, -3], [9.5, 6, 11]);
    seg(11, 12, 5.5, 11, C.skin);
    ell(12, 12, C.helmet, [0, 7.5, 1.5], [11.5, 12, 12.5]);
    ell(12, 12, C.mask, [0, 3.5, 11.5], [12, 7, 3], box);
    // arms
    seg(13, 14, 5.4, 13, C.jersey); seg(14, 15, 5.6, 14, C.left, 4.9); seg(15, 17, 4.6, 15, C.skin, 3.8);
    seg(18, 19, 5.4, 18, C.jersey); seg(19, 20, 5.6, 19, C.right, 4.9); seg(20, 22, 4.6, 20, C.skin, 3.8);
    const handAlong = (b) => {
      const d = new THREE.Vector3(...K.LOC[b]).normalize();
      return new THREE.Quaternion().setFromUnitVectors(new THREE.Vector3(0, 0, 1), d);
    };
    const hq = { 17: handAlong(17), 22: handAlong(22) };
    for (const b of [17, 22]) {
      add(box, mat('glove' + b, b === 17 ? C.left : C.right), b, (mesh, P) => {
        const q = Q3(P.W[b]).multiply(hq[b]);
        mesh.position.copy(V3(P.pos[b])).add(new THREE.Vector3(0, 0, 6.5).applyQuaternion(q));
        mesh.quaternion.copy(q); mesh.scale.set(8.5, 3.6, 11);
      });
    }
    // IK handles
    this.handles = {};
    for (const h in HANDLES) {
      const m = new THREE.Mesh(new THREE.SphereGeometry(4.2, 16, 12), new THREE.MeshBasicMaterial({ color: h.endsWith('foot') ? 0x36e0ff : 0xffe14d, depthTest: false, transparent: true, opacity: 0.9 }));
      m.renderOrder = 10; m.userData.handle = h; m.visible = false;
      this.scene.add(m); this.handles[h] = m;
    }
  }

  resize() {
    const w = this.el.clientWidth || 1, h = this.el.clientHeight || 1;
    this.renderer.setSize(w, h, false);
    this.renderer.domElement.style.width = w + 'px'; this.renderer.domElement.style.height = h + 'px';
    this.camera.aspect = w / h; this.camera.updateProjectionMatrix();
  }

  preset(name) {
    const t = this.orbit.target, d = 380;
    const pos = { front: [0, 0.15, 1], back: [0, 0.15, -1], side: [1, 0.12, 0], right: [-1, 0.12, 0], top: [0, 1, 0.02], orbit: [0.75, 0.35, 0.8] }[name] || [0, 0.15, 1];
    const v = new THREE.Vector3(...pos).normalize().multiplyScalar(d);
    if (this.followRoot) t.set(this.followRoot[0], 80, this.followRoot[2]);
    this.camera.position.copy(t).add(v);
    this.camera.lookAt(t);
  }

  setPath(roots) {
    const pts = roots.map(r => new THREE.Vector3(r[0], K.FLOOR + 0.3, r[2]));
    this.pathLine.geometry.dispose();
    this.pathLine.geometry = new THREE.BufferGeometry().setFromPoints(pts);
  }

  // P = fk result {W, pos}; lockW = [left, right] weights at this frame
  show(P, lockW) {
    this.P = P;
    for (const p of this.parts) p.update(p.mesh, P);
    for (const h in this.handles) this.handles[h].position.copy(V3(P.pos[HANDLES[h]]));
    [3, 7].forEach((e, side) => {
      const r = this.lockRings[side];
      r.visible = !!(lockW && lockW[side] > 0.5);
      r.position.set(P.pos[e][0], K.FLOOR + 0.4, P.pos[e][2] + 4);
    });
    if (this.drag == null) this.placeProxy();
  }

  paint() {
    for (const p of this.parts) {
      const sel = p.owner === this.selected, hov = p.owner === this.hover;
      p.mesh.material.emissive.setHex(sel ? 0x6b5200 : hov ? 0x2a2a2a : 0x000000);
      if (sel) p.mesh.material.color.setHex(0xffd34d); else p.mesh.material.color.setHex(p.mesh.userData.base);
    }
    for (const h in this.handles) {
      const m = this.handles[h];
      m.visible = this.mode === 'move';
      m.scale.setScalar(this.hover === 'h:' + h || this.handleSel === h ? 1.35 : 1);
    }
  }

  select(bone, handle = null) {
    this.selected = bone; this.handleSel = handle;
    this.paint();
    this.placeProxy();
  }

  setMode(mode) { this.mode = mode; this.paint(); this.placeProxy(); }

  placeProxy() {
    const P = this.P;
    if (!P) return;
    if (this.mode === 'move' && this.handleSel) {
      this.proxy.position.copy(V3(P.pos[HANDLES[this.handleSel]])); this.proxy.quaternion.identity();
      this.gizmo.setMode('translate'); this.gizmo.setSpace('world'); this.gizmo.attach(this.proxy); return;
    }
    if (this.mode === 'move' && this.selected === 0) {
      this.proxy.position.copy(V3(P.pos[0])); this.proxy.quaternion.identity();
      this.gizmo.setMode('translate'); this.gizmo.setSpace('world'); this.gizmo.attach(this.proxy); return;
    }
    if (this.mode === 'rotate' && this.selected != null) {
      this.proxy.position.copy(V3(P.pos[this.selected])); this.proxy.quaternion.copy(Q3(P.W[this.selected]));
      this.gizmo.setMode('rotate'); this.gizmo.setSpace('local'); this.gizmo.attach(this.proxy); return;
    }
    this.gizmo.detach();
  }

  beginDrag() {
    // what the next gizmo drag edits (set by placeProxy's attachment)
    if (this.mode === 'rotate' && this.selected != null) this.drag = { kind: 'rotate', bone: this.selected };
    else if (this.mode === 'move' && this.handleSel) this.drag = { kind: 'move', handle: this.handleSel };
    else if (this.mode === 'move' && this.selected === 0) this.drag = { kind: 'move', handle: 'root' };
    else this.drag = null;
  }

  pick(e) {
    const r = this.renderer.domElement.getBoundingClientRect();
    const m = new THREE.Vector2(((e.clientX - r.left) / r.width) * 2 - 1, -((e.clientY - r.top) / r.height) * 2 + 1);
    this.ray.setFromCamera(m, this.camera);
    if (this.mode === 'move') {
      const hh = this.ray.intersectObjects(Object.values(this.handles), false);
      if (hh.length) return { handle: hh[0].object.userData.handle };
    }
    const hits = this.ray.intersectObjects(this.parts.map(p => p.mesh), false);
    return hits.length ? { bone: hits[0].object.userData.bone } : null;
  }

  snapshot() { return this.renderer.domElement.toDataURL('image/png'); }
}
