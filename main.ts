// Rubik's Cube solver for make.fun's rubiks-cube-solver-01-run-20261206 ($150).
//
// Kociemba two-phase (kit's twophase.mjs, cubejs 1.3.2, MIT, see NOTICE) run
// under all six UD-axis views of the cube (rot.mjs), keeping the shortest
// solution found. The search itself runs in WebAssembly (solver.wasm, built
// from solver.c, the same algorithm and tables as twophase.mjs, verified to
// give byte-identical answers at equal node budgets); a pure-JS path
// (twophase.mjs) is kept as a fallback if the module cannot load.
//
// Deterministic: the search counts nodes, never the clock, so two runs write
// identical bytes. Budget: NODES_PER_VIEW search nodes per view, six views
// per cube, ten cubes per set — sized to finish well inside the 60 s wall.
import { mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { Cube, moveName } from './cube.mjs';
import { initTables, solve } from './twophase.mjs';
import { view, unviewMoves, sixViews } from './rot.mjs';

const I = process.env.MAKEFUN_INPUT_DIR ?? '/input';
const O = process.env.MAKEFUN_OUTPUT_DIR ?? '/output';
const NODES_PER_VIEW = 10000000;


type WasmExports = {
  memory: WebAssembly.Memory;
  init_tables: () => void;
  solve_cube: (maxLen: number, nodes: number) => number;
  in_buf: () => number;
  out_buf: () => number;
};

async function loadWasm(): Promise<WasmExports | null> {
  try {
    const bytes = readFileSync(new URL('./solver.wasm', import.meta.url));
    const { instance } = await WebAssembly.instantiate(bytes, {});
    const e = instance.exports as unknown as WasmExports;
    if (typeof e.solve_cube !== 'function' || typeof e.in_buf !== 'function') return null;
    e.init_tables();
    return e;
  } catch {
    return null;
  }
}

function wasmSolve(e: WasmExports, facelets: string, maxLen: number, nodes: number): number[] | null {
  const mem = new Uint8Array(e.memory.buffer);
  const inp = e.in_buf();
  for (let i = 0; i < 54; i++) mem[inp + i] = facelets.charCodeAt(i);
  const n = e.solve_cube(maxLen, nodes);
  if (n < 0) return null;
  const out = e.out_buf();
  return Array.from(mem.slice(out, out + n));
}

const wasm = await loadWasm();
const views = sixViews();
if (wasm === null) initTables();

for (const id of readdirSync(I).sort()) {
  const facelets = readFileSync(join(I, id, 'cube.txt'), 'utf8').trim();
  let best: number[] | null = null;
  for (const p of views) {
    const vf = view(facelets, p);
    let moves: number[] | null;
    if (wasm !== null) {
      moves = wasmSolve(wasm, vf, 22, NODES_PER_VIEW);
    } else {
      const vc = Cube.fromFacelets(vf);
      if (vc === null) throw new Error(`${id}/cube.txt names no cube`);
      moves = solve(vc, { maxLength: 22, nodes: 2000000 }).moves;
    }
    if (moves && (best === null || moves.length < best.length)) {
      best = unviewMoves(moves, p);
    }
  }
  if (best === null) throw new Error(`${id}: no solution found`);
  // Final safety: the moves must solve the original cube.
  const check = Cube.fromFacelets(facelets);
  if (check === null) throw new Error(`${id}/cube.txt names no cube`);
  check.apply(best);
  if (!check.isSolved()) throw new Error(`${id}: solution does not solve the cube`);
  mkdirSync(join(O, id), { recursive: true });
  writeFileSync(join(O, id, 'solution.txt'), best.map(moveName).join(' ') + '\n');
}
