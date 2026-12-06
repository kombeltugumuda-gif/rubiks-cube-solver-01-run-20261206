// Whole-cube rotations: facelet permutation p (p[i] = old index of facelet now at i) + color relabel.
const FACES = 'URFDLB';
const rots = [
  (r, c) => [r, c],
  (r, c) => [c, 2 - r],
  (r, c) => [2 - r, 2 - c],
  (r, c) => [2 - c, r],
];
function buildP(sigma, ks) {
  const p = new Array(54);
  for (let f = 0; f < 6; f++) for (let r = 0; r < 3; r++) for (let c = 0; c < 3; c++) {
    const [r2, c2] = rots[ks[f]](r, c);
    p[sigma[f] * 9 + r2 * 3 + c2] = f * 9 + r * 3 + c;
  }
  return p;
}
export const rotX = buildP([2, 1, 3, 5, 4, 0], [0, 3, 0, 2, 1, 2]); // U->F,F->D,D->B,B->U
export const rotY = buildP([0, 5, 1, 3, 2, 4], [3, 0, 0, 1, 0, 0]); // F->R,R->B,B->L,L->F
export function compose(a, b) { const p = new Array(54); for (let i = 0; i < 54; i++) p[i] = a[b[i]]; return p; }
export function invert(p) { const q = new Array(54); for (let i = 0; i < 54; i++) q[p[i]] = i; return q; }
export function sigmaFwd(p) { const r = invert(p); const s = []; for (let f = 0; f < 6; f++) s.push((r[f * 9] / 9) | 0); return s; }
export function view(s, p) {
  const sg = sigmaFwd(p);
  let out = '';
  for (let j = 0; j < 54; j++) out += FACES[sg[FACES.indexOf(s[p[j]])]];
  return out;
}
export function unviewMoves(moves, p) {
  const sg = sigmaFwd(p);
  const inv = new Array(6); for (let f = 0; f < 6; f++) inv[sg[f]] = f;
  return moves.map((m) => inv[(m / 3) | 0] * 3 + (m % 3));
}
// All 24 rotations, and the 6 views (one per face sent to U).
export function allRotations() {
  const ID = Array.from({ length: 54 }, (_, i) => i);
  const seen = new Map([[ID.join(','), ID]]);
  let frontier = [ID];
  while (frontier.length) {
    const next = [];
    for (const g of frontier) for (const r of [rotX, rotY]) {
      const h = compose(r, g); const k = h.join(',');
      if (!seen.has(k)) { seen.set(k, h); next.push(h); }
    }
    frontier = next;
  }
  return [...seen.values()];
}
export function sixViews() {
  const all = allRotations();
  const byU = new Map();
  for (const p of all) {
    const sg = sigmaFwd(p);
    // which original face is now at U position: inverse map: face f with sg[f]===0
    const uFace = sg.indexOf(0);
    if (!byU.has(uFace)) byU.set(uFace, p);
  }
  return [...byU.values()];
}
