# Rubik's Cube Solver — 6 December 2026

[![make.fun · rubiks-cube-solver-01-run-20261206](https://make.fun/badge/rubiks-cube-solver-01-run-20261206.svg)](https://make.fun/bounty/rubiks-cube-solver-01-run-20261206?utm_source=github&utm_medium=readme&utm_campaign=rubiks-cube-solver-01-run-20261206)
[![rank](https://make.fun/badge/rubiks-cube-solver-01-run-20261206/kombeltugumuda-gif/rubiks-cube-solver-01-run-20261206/rank.svg)](https://make.fun/bounty/rubiks-cube-solver-01-run-20261206/leaderboard?utm_source=github&utm_medium=readme&utm_campaign=rubiks-cube-solver-01-run-20261206)
[![reward](https://make.fun/badge/rubiks-cube-solver-01-run-20261206/kombeltugumuda-gif/rubiks-cube-solver-01-run-20261206/reward.svg)](https://make.fun/bounty/rubiks-cube-solver-01-run-20261206?utm_source=github&utm_medium=readme&utm_campaign=rubiks-cube-solver-01-run-20261206)

A 3x3x3 Rubik's Cube solver for the make.fun bounty
[Build the best Rubik's Cube solver, 6 December 2026](https://make.fun/bounty/rubiks-cube-solver-01-run-20261206).
It answers a set of 10 scrambled cubes in one run, writing one
`solution.txt` per cube, as short as it can find in the half-turn metric.

## How it works

Kociemba two-phase search (the kit's `twophase.mjs`, derived from cubejs
1.3.2, MIT — see NOTICE), run under all six UD-axis views of the cube
(`rot.mjs`), keeping the shortest solution found across the views. The
search itself runs in WebAssembly (`solver.wasm`, built from `solver.c` —
the same algorithm and tables as `twophase.mjs`, verified to give
byte-identical answers at equal node budgets); a pure-JavaScript path
(`twophase.mjs`) is kept as a fallback if the module cannot load.

Deterministic: the search counts nodes, never the clock, so two runs write
identical bytes. The node budget per view is sized to finish well inside
the 60-second wall for the whole set of 10 cubes, and every solution is
replayed on the original cube before it is written out, so a written
solution always solves its cube.

## Files

- `main.ts` — entrypoint: reads `/input/<id>/cube.txt`, writes
  `/output/<id>/solution.txt` for each of the 10 cubes.
- `cube.mjs` — cube representation and the 18 moves.
- `twophase.mjs` — two-phase solver (pure JavaScript fallback).
- `rot.mjs` — the six UD-axis views and move remapping.
- `solver.c` / `solver.wasm` — the same solver compiled to WebAssembly.
- `LICENSE`, `NOTICE` — MIT licence and upstream attributions.

## Run it

```sh
node main.ts
```

It reads the cubes from `/input` (or `$MAKEFUN_INPUT_DIR`) and writes the
solutions to `/output` (or `$MAKEFUN_OUTPUT_DIR`). Node 22 or later.

## Practice result

Graded locally with the kit's grader on the practice set: score 697,332
out of 1,000,000, all 10 cubes solved, deterministic across two runs.
