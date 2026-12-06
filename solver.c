// solver.c — Kociemba two-phase Rubik's Cube solver, ported from the kit's
// twophase.mjs / cube.mjs (cubejs 1.3.2, MIT; see NOTICE) for compilation to
// WebAssembly. Same tables, same search order, same node counting as the JS
// version, so a given node budget gives byte-identical results. No libc, no
// allocation: all tables are static arrays; the host (main.ts) passes a
// 54-letter facelet string in a static buffer and reads back move numbers.
//
// Build (wasm32, standalone):
//   clang --target=wasm32 -O3 -nostdlib -Wl,--no-entry \
//     -Wl,--export=init_tables -Wl,--export=solve_cube \
//     -Wl,--export=in_buf -Wl,--export=out_buf \
//     -o solver.wasm solver.c
// The .wasm is a build artifact of this file; both ship in the repository.

// Minimal libc bits the compiler emits (no libc linked).
void *memset(void *d, int v, unsigned long n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)v; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }
void *memmove(void *d, const void *s, unsigned long n) {
  unsigned char *p = d; const unsigned char *q = s;
  if (p < q) { while (n--) *p++ = *q++; } else { p += n; q += n; while (n--) *--p = *--q; }
  return d;
}

#define N_TWIST 2187
#define N_FLIP 2048
#define N_FRTOBR 11880
#define N_SLICE1 495
#define N_SLICE2 24
#define N_URFTODLF 20160
#define N_URTODF 20160
#define N_URTOUL 1320
#define N_UBTODF 1320

// ---------------------------------------------------------------- cube (cube.mjs)
// BASIC moves from cube.mjs: {cp, co, ep, eo} per face U R F D L B.
typedef struct { int cp[8]; int co[8]; int ep[12]; int eo[12]; } Move;
static const Move BASIC[6] = {
  {{3,0,1,2,4,5,6,7},{0,0,0,0,0,0,0,0},{3,0,1,2,4,5,6,7,8,9,10,11},{0,0,0,0,0,0,0,0,0,0,0,0}},
  {{4,1,2,0,7,5,6,3},{2,0,0,1,1,0,0,2},{8,1,2,3,11,5,6,7,4,9,10,0},{0,0,0,0,0,0,0,0,0,0,0,0}},
  {{1,5,2,3,0,4,6,7},{1,2,0,0,2,1,0,0},{0,9,2,3,4,8,6,7,1,5,10,11},{0,1,0,0,0,1,0,0,1,1,0,0}},
  {{0,1,2,3,5,6,7,4},{0,0,0,0,0,0,0,0},{0,1,2,3,5,6,7,4,8,9,10,11},{0,0,0,0,0,0,0,0,0,0,0,0}},
  {{0,2,6,3,4,1,5,7},{0,1,2,0,0,2,1,0},{0,1,10,3,4,5,9,7,8,2,6,11},{0,0,0,0,0,0,0,0,0,0,0,0}},
  {{0,1,3,7,4,5,2,6},{0,0,1,2,0,0,2,1},{0,1,2,11,4,5,6,10,8,9,3,7},{0,0,0,1,0,0,0,1,0,0,1,1}},
};

typedef struct { int cp[8]; int co[8]; int ep[12]; int eo[12]; } Cube;

static void cube_init(Cube *c) {
  for (int i = 0; i < 8; i++) { c->cp[i] = i; c->co[i] = 0; }
  for (int i = 0; i < 12; i++) { c->ep[i] = i; c->eo[i] = 0; }
}
static void corner_multiply(Cube *c, const Move *m) {
  int cp[8], co[8];
  for (int to = 0; to < 8; to++) { int from = m->cp[to]; cp[to] = c->cp[from]; co[to] = (c->co[from] + m->co[to]) % 3; }
  for (int i = 0; i < 8; i++) { c->cp[i] = cp[i]; c->co[i] = co[i]; }
}
static void edge_multiply(Cube *c, const Move *m) {
  int ep[12], eo[12];
  for (int to = 0; to < 12; to++) { int from = m->ep[to]; ep[to] = c->ep[from]; eo[to] = (c->eo[from] + m->eo[to]) % 2; }
  for (int i = 0; i < 12; i++) { c->ep[i] = ep[i]; c->eo[i] = eo[i]; }
}

// ---------------------------------------------------------------- coordinates
static int cnk(int n, int k) {
  if (n < k) return 0;
  if (k > n / 2) k = n - k;
  int s = 1;
  for (int i = n, j = 1; i != n - k; i--, j++) { s *= i; s /= j; }
  return s;
}
static int factorial(int n) { int r = 1; for (int i = 2; i <= n; i++) r *= i; return r; }
static void rotate_left(int *a, int l, int r) { int t = a[l]; for (int i = l; i < r; i++) a[i] = a[i+1]; a[r] = t; }
static void rotate_right(int *a, int l, int r) { int t = a[r]; for (int i = r; i > l; i--) a[i] = a[i-1]; a[l] = t; }

// permutationIndex get/set for a cubie range (port of twophase.mjs).
static void perm_set(Cube *c, int corners, int start, int end, int from_end, int index) {
  int max_our = end - start;
  int max_b = factorial(max_our + 1);
  int max_all = corners ? 7 : 11;
  int our[12];
  for (int i = 0; i <= max_our; i++) our[i] = i + start;
  int b = index % max_b;
  int a = index / max_b;
  int *perm = corners ? c->cp : c->ep;
  for (int i = 0; i <= max_all; i++) perm[i] = -1;
  for (int j = 1; j <= max_our; j++) {
    int k = b % (j + 1);
    b = b / (j + 1);
    while (k > 0) { rotate_right(our, 0, j); k--; }
  }
  int x = max_our;
  if (from_end) {
    for (int j = 0; j <= max_all; j++) {
      int cc = cnk(max_all - j, x + 1);
      if (a - cc >= 0) { perm[j] = our[max_our - x]; a -= cc; x--; }
    }
  } else {
    for (int j = max_all; j >= 0; j--) {
      int cc = cnk(j, x + 1);
      if (a - cc >= 0) { perm[j] = our[x]; a -= cc; x--; }
    }
  }
}
static int perm_get(Cube *c, int corners, int start, int end, int from_end) {
  int max_our = end - start;
  int max_b = factorial(max_our + 1);
  int max_all = corners ? 7 : 11;
  int *perm = corners ? c->cp : c->ep;
  int our[12];
  for (int i = 0; i <= max_our; i++) our[i] = -1;
  int a = 0, b = 0, x = 0;
  if (from_end) {
    for (int j = max_all; j >= 0; j--) {
      if (start <= perm[j] && perm[j] <= end) { a += cnk(max_all - j, x + 1); our[max_our - x] = perm[j]; x++; }
    }
  } else {
    for (int j = 0; j <= max_all; j++) {
      if (start <= perm[j] && perm[j] <= end) { a += cnk(j, x + 1); our[x] = perm[j]; x++; }
    }
  }
  for (int j = max_our; j >= 0; j--) {
    int k = 0;
    while (our[j] != start + j) { rotate_left(our, 0, j); k++; }
    b = (j + 1) * b + k;
  }
  return a * max_b + b;
}
static void twist_set(Cube *c, int v) {
  int parity = 0;
  for (int i = 6; i >= 0; i--) { int o = v % 3; v /= 3; c->co[i] = o; parity += o; }
  c->co[7] = (3 - (parity % 3)) % 3;
}
static int twist_get(Cube *c) { int v = 0; for (int i = 0; i <= 6; i++) v = 3 * v + c->co[i]; return v; }
static void flip_set(Cube *c, int v) {
  int parity = 0;
  for (int i = 10; i >= 0; i--) { int o = v % 2; v /= 2; c->eo[i] = o; parity += o; }
  c->eo[11] = (2 - (parity % 2)) % 2;
}
static int flip_get(Cube *c) { int v = 0; for (int i = 0; i <= 10; i++) v = 2 * v + c->eo[i]; return v; }
static int corner_parity(Cube *c) {
  int s = 0;
  for (int i = 7; i >= 1; i--) for (int j = i - 1; j >= 0; j--) if (c->cp[j] > c->cp[i]) s++;
  return s % 2;
}

// ---------------------------------------------------------------- tables
static unsigned short T_twist[N_TWIST * 18];
static unsigned short T_flip[N_FLIP * 18];
static unsigned short T_FRtoBR[N_FRTOBR * 18];
static unsigned short T_URFtoDLF[N_URFTODLF * 18];
static int T_URtoDF[N_URTODF * 18];
static unsigned short T_URtoUL[N_URTOUL * 18];
static unsigned short T_UBtoDF[N_UBTODF * 18];
static short T_merge[336 * 336];
static unsigned char T_sliceTwist[N_SLICE1 * N_TWIST];
static unsigned char T_sliceFlip[N_SLICE1 * N_FLIP];
static unsigned char T_sliceURFtoDLFParity[N_SLICE2 * N_URFTODLF * 2];
static unsigned char T_sliceURtoDFParity[N_SLICE2 * N_URTODF * 2];
static int tables_ready = 0;

static const int PARITY_MOVE[2][18] = {
  {1,0,1,1,0,1,1,0,1,1,0,1,1,0,1,1,0,1},
  {0,1,0,0,1,0,0,1,0,0,1,0,0,1,0,0,1,0},
};
static const int MOVES2[10] = {0,1,2,4,7,9,10,11,13,16};
// NEXT1[last]: moves after face `last` (6 = none). Faces: 0..5, last 6 = start.
static int NEXT1[7][18]; static int NEXT1_LEN[7];
static int NEXT2[7][10]; static int NEXT2_LEN[7];
static void build_next(void) {
  for (int last = 0; last < 7; last++) {
    int n1 = 0, n2 = 0;
    for (int face = 0; face < 6; face++) {
      if (last == 6 || (face != last && face != last - 3)) {
        for (int p = 0; p < 3; p++) NEXT1[last][n1++] = face * 3 + p;
      }
    }
    NEXT1_LEN[last] = n1;
    for (int k = 0; k < 10; k++) {
      int m = MOVES2[k];
      if (last == 6 || (((m / 3) != last) && ((m / 3) != last - 3))) NEXT2[last][n2++] = m;
    }
    NEXT2_LEN[last] = n2;
  }
}

// coord ids for moveTable
enum { C_TWIST, C_FLIP, C_FRTOBR, C_URFTODLF, C_URTODF, C_URTOUL, C_UBTODF };
static void coord_set(Cube *c, int coord, int v) {
  switch (coord) {
    case C_TWIST: twist_set(c, v); break;
    case C_FLIP: flip_set(c, v); break;
    case C_FRTOBR: perm_set(c, 0, 8, 11, 1, v); break;
    case C_URFTODLF: perm_set(c, 1, 0, 5, 0, v); break;
    case C_URTODF: perm_set(c, 0, 0, 5, 0, v); break;
    case C_URTOUL: perm_set(c, 0, 0, 2, 0, v); break;
    case C_UBTODF: perm_set(c, 0, 3, 5, 0, v); break;
  }
}
static int coord_get(Cube *c, int coord) {
  switch (coord) {
    case C_TWIST: return twist_get(c);
    case C_FLIP: return flip_get(c);
    case C_FRTOBR: return perm_get(c, 0, 8, 11, 1);
    case C_URFTODLF: return perm_get(c, 1, 0, 5, 0);
    case C_URTODF: return perm_get(c, 0, 0, 5, 0);
    case C_URTOUL: return perm_get(c, 0, 0, 2, 0);
    case C_UBTODF: return perm_get(c, 0, 3, 5, 0);
  }
  return 0;
}
static void move_table_i(int corners, int coord, int size, int *table) {
  Cube cube;
  for (int i = 0; i < size; i++) {
    cube_init(&cube);
    coord_set(&cube, coord, i);
    for (int j = 0; j < 6; j++) {
      for (int k = 0; k < 3; k++) {
        if (corners) corner_multiply(&cube, &BASIC[j]); else edge_multiply(&cube, &BASIC[j]);
        table[i * 18 + j * 3 + k] = coord_get(&cube, coord);
      }
      if (corners) corner_multiply(&cube, &BASIC[j]); else edge_multiply(&cube, &BASIC[j]);
    }
  }
}
static void move_table(int corners, int coord, int size, unsigned short *table) {
  Cube cube;
  for (int i = 0; i < size; i++) {
    cube_init(&cube);
    coord_set(&cube, coord, i);
    for (int j = 0; j < 6; j++) {
      for (int k = 0; k < 3; k++) {
        if (corners) corner_multiply(&cube, &BASIC[j]); else edge_multiply(&cube, &BASIC[j]);
        table[i * 18 + j * 3 + k] = coord_get(&cube, coord);
      }
      if (corners) corner_multiply(&cube, &BASIC[j]); else edge_multiply(&cube, &BASIC[j]);
    }
  }
}
// pruning table kinds
enum { P_SLICE_TWIST, P_SLICE_FLIP, P_SLICE_URFTODLF, P_SLICE_URTODF };
static int prune_next(int kind, int i, int m) {
  switch (kind) {
    case P_SLICE_TWIST: {
      int slice = i % N_SLICE1; int twist = i / N_SLICE1;
      return T_twist[twist * 18 + m] * N_SLICE1 + (T_FRtoBR[slice * 24 * 18 + m] / 24);
    }
    case P_SLICE_FLIP: {
      int slice = i % N_SLICE1; int flip = i / N_SLICE1;
      return T_flip[flip * 18 + m] * N_SLICE1 + (T_FRtoBR[slice * 24 * 18 + m] / 24);
    }
    case P_SLICE_URFTODLF: {
      int parity = i % 2; int slice = (i / 2) % N_SLICE2; int c = i / 2 / N_SLICE2;
      return (T_URFtoDLF[c * 18 + m] * N_SLICE2 + T_FRtoBR[slice * 18 + m]) * 2 + PARITY_MOVE[parity][m];
    }
    case P_SLICE_URTODF: {
      int parity = i % 2; int slice = (i / 2) % N_SLICE2; int c = i / 2 / N_SLICE2;
      return (T_URtoDF[c * 18 + m] * N_SLICE2 + T_FRtoBR[slice * 18 + m]) * 2 + PARITY_MOVE[parity][m];
    }
  }
  return 0;
}
static void pruning_table(int kind, int size, unsigned char *table, const int *moves, int nmoves) {
  for (int i = 0; i < size; i++) table[i] = 255;
  table[0] = 0;
  int done = 1;
  for (int depth = 0; done < size; depth++) {
    for (int i = 0; i < size; i++) {
      if (table[i] != depth) continue;
      for (int k = 0; k < nmoves; k++) {
        int j = prune_next(kind, i, moves[k]);
        if (table[j] == 255) { table[j] = (unsigned char)(depth + 1); done++; }
      }
    }
  }
}
static const int ALL18[18] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17};

__attribute__((export_name("init_tables"))) void init_tables(void) {
  if (tables_ready) return;
  build_next();
  move_table(1, C_TWIST, N_TWIST, T_twist);
  move_table(0, C_FLIP, N_FLIP, T_flip);
  move_table(0, C_FRTOBR, N_FRTOBR, T_FRtoBR);
  move_table(1, C_URFTODLF, N_URFTODLF, T_URFtoDLF);
  move_table_i(0, C_URTODF, N_URTODF, T_URtoDF);
  move_table(0, C_URTOUL, N_URTOUL, T_URtoUL);
  move_table(0, C_UBTODF, N_UBTODF, T_UBtoDF);
  // merge table
  Cube a, b;
  for (int x = 0; x < 336; x++) for (int y = 0; y < 336; y++) {
    cube_init(&a); coord_set(&a, C_URTOUL, x);
    cube_init(&b); coord_set(&b, C_UBTODF, y);
    int v = 0;
    for (int i = 0; i < 8; i++) {
      if (a.ep[i] != -1) {
        if (b.ep[i] != -1) { v = -1; break; }
        b.ep[i] = a.ep[i];
      }
    }
    T_merge[x * 336 + y] = v == -1 ? -1 : coord_get(&b, C_URTODF);
  }
  pruning_table(P_SLICE_TWIST, N_SLICE1 * N_TWIST, T_sliceTwist, ALL18, 18);
  pruning_table(P_SLICE_FLIP, N_SLICE1 * N_FLIP, T_sliceFlip, ALL18, 18);
  pruning_table(P_SLICE_URFTODLF, N_SLICE2 * N_URFTODLF * 2, T_sliceURFtoDLFParity, MOVES2, 10);
  pruning_table(P_SLICE_URTODF, N_SLICE2 * N_URTODF * 2, T_sliceURtoDFParity, MOVES2, 10);
  tables_ready = 1;
}

// ---------------------------------------------------------------- facelets -> cube
// Facelet tables from cube.mjs.
static const char FACES[6] = {'U','R','F','D','L','B'};
static int face_index(char ch) {
  for (int i = 0; i < 6; i++) if (FACES[i] == ch) return i;
  return -1;
}
static const int CORNER_FACELET[8][3] = {
  {8, 9, 20}, {6, 18, 38}, {0, 36, 47}, {2, 45, 11},
  {29, 26, 15}, {27, 44, 24}, {33, 53, 42}, {35, 17, 51},
};
static const int EDGE_FACELET[12][2] = {
  {5, 10}, {7, 19}, {3, 37}, {1, 46},
  {32, 16}, {28, 25}, {30, 43}, {34, 52},
  {23, 12}, {21, 41}, {50, 39}, {48, 14},
};
static const char CORNER_COLOR[8][4] = {"URF","UFL","ULB","UBR","DFR","DLF","DBL","DRB"};
static const char EDGE_COLOR[12][3] = {"UR","UF","UL","UB","DR","DF","DL","DB","FR","FL","BL","BR"};
static int facelets_to_cube(const char *s, Cube *c) {
  for (int i = 0; i < 54; i++) if (face_index(s[i]) < 0) return -1;
  for (int i = 0; i < 6; i++) if (s[9 * i + 4] != FACES[i]) return -2;
  cube_init(c);
  int seen_c[8] = {0}, seen_e[12] = {0};
  for (int i = 0; i < 8; i++) {
    int ori = 0;
    while (ori < 3 && s[CORNER_FACELET[i][ori]] != 'U' && s[CORNER_FACELET[i][ori]] != 'D') ori++;
    if (ori == 3) return -10 - i;
    char col1 = s[CORNER_FACELET[i][(ori + 1) % 3]];
    char col2 = s[CORNER_FACELET[i][(ori + 2) % 3]];
    int j = -1;
    for (int k = 0; k < 8; k++)
      if (CORNER_COLOR[k][0] == s[CORNER_FACELET[i][ori]] && CORNER_COLOR[k][1] == col1 && CORNER_COLOR[k][2] == col2) { j = k; break; }
    if (j < 0 || seen_c[j]) return -20 - i;
    seen_c[j] = 1;
    c->cp[i] = j; c->co[i] = ori;
  }
  for (int i = 0; i < 12; i++) {
    char a = s[EDGE_FACELET[i][0]], bch = s[EDGE_FACELET[i][1]];
    int j = -1, o = 0;
    for (int k = 0; k < 12; k++) if (EDGE_COLOR[k][0] == a && EDGE_COLOR[k][1] == bch) { j = k; break; }
    if (j < 0) {
      for (int k = 0; k < 12; k++) if (EDGE_COLOR[k][0] == bch && EDGE_COLOR[k][1] == a) { j = k; break; }
      o = 1;
    }
    if (j < 0 || seen_e[j]) return -30 - i;
    seen_e[j] = 1;
    c->ep[i] = j; c->eo[i] = o;
  }
  return 1;
}

// ---------------------------------------------------------------- search (port of solve())
static int S_flip0, S_twist0, S_slice0, S_parity0, S_urftodlf0, S_urtoul0, S_ubtodf0, S_frtobr0;
static int IN_MOVES2[18];
static int S_path[64];
static int S_best[32];
static int S_best_len;
static long S_spent;
static int S_nodes;
static int S_stop;

static int dist1(int flip, int twist, int slice) {
  int a = T_sliceFlip[N_SLICE1 * flip + slice];
  int b = T_sliceTwist[N_SLICE1 * twist + slice];
  return a > b ? a : b;
}
static int dist2(int urtodf, int urftodlf, int frtobr, int parity) {
  int a = T_sliceURtoDFParity[(N_SLICE2 * urtodf + frtobr) * 2 + parity];
  int b = T_sliceURFtoDLFParity[(N_SLICE2 * urftodlf + frtobr) * 2 + parity];
  return a > b ? a : b;
}
static int phase2(int depth, int togo, int urtodf, int urftodlf, int frtobr, int parity, int last) {
  if (++S_spent > S_nodes) { S_stop = 1; return 0; }
  if (togo == 0) return dist2(urtodf, urftodlf, frtobr, parity) == 0;
  if (dist2(urtodf, urftodlf, frtobr, parity) > togo) return 0;
  for (int k = 0; k < NEXT2_LEN[last]; k++) {
    int m = NEXT2[last][k];
    S_path[depth] = m;
    if (phase2(depth + 1, togo - 1, T_URtoDF[urtodf * 18 + m], T_URFtoDLF[urftodlf * 18 + m], T_FRtoBR[frtobr * 18 + m], PARITY_MOVE[parity][m], m / 3)) return 1;
    if (S_stop) return 0;
  }
  return 0;
}
static void start_phase2(int d1) {
  int urftodlf = S_urftodlf0, frtobr = S_frtobr0, parity = S_parity0, urtoul = S_urtoul0, ubtodf = S_ubtodf0;
  for (int i = 0; i < d1; i++) {
    int m = S_path[i];
    urftodlf = T_URFtoDLF[urftodlf * 18 + m];
    frtobr = T_FRtoBR[frtobr * 18 + m];
    parity = PARITY_MOVE[parity][m];
    urtoul = T_URtoUL[urtoul * 18 + m];
    ubtodf = T_UBtoDF[ubtodf * 18 + m];
  }
  int urtodf = T_merge[urtoul * 336 + ubtodf];
  int last = d1 == 0 ? 6 : S_path[d1 - 1] / 3;
  int d2min = dist2(urtodf, urftodlf, frtobr, parity);
  for (int d2 = d2min; d1 + d2 < S_best_len; d2++) {
    if (phase2(d1, d2, urtodf, urftodlf, frtobr, parity, last)) {
      for (int i = 0; i < d1 + d2; i++) S_best[i] = S_path[i];
      S_best_len = d1 + d2;
      return;
    }
    if (S_stop) return;
  }
}
static void phase1(int depth, int togo, int flip, int twist, int slice, int last) {
  if (++S_spent > S_nodes) { S_stop = 1; return; }
  if (togo == 0) {
    if (dist1(flip, twist, slice) == 0 && (depth == 0 || !IN_MOVES2[S_path[depth - 1]])) start_phase2(depth);
    return;
  }
  if (dist1(flip, twist, slice) > togo) return;
  for (int k = 0; k < NEXT1_LEN[last]; k++) {
    int m = NEXT1[last][k];
    S_path[depth] = m;
    phase1(depth + 1, togo - 1, T_flip[flip * 18 + m], T_twist[twist * 18 + m], T_FRtoBR[slice * 24 * 18 + m] / 24, m / 3);
    if (S_stop) return;
  }
}

// Host buffers: 64 bytes in, 32 bytes out (move numbers).
static char BUF_IN[64];
static unsigned char BUF_OUT[32];
// Debug: writes validity + the 7 coordinates of BUF_IN into BUF_OUT as bytes.
// Returns 1 when the facelet string names a cube, else 0.
// Debug: nodes spent by the last solve_cube call.
__attribute__((export_name("last_spent"))) long last_spent(void) { return S_spent; }

// Debug: one entry of a move table (kind as table_sum).
__attribute__((export_name("table_entry"))) int table_entry(int kind, int idx) {
  init_tables();
  switch (kind) {
    case 0: return T_twist[idx];
    case 1: return T_flip[idx];
    case 2: return T_FRtoBR[idx];
    case 3: return T_URFtoDLF[idx];
    case 4: return T_URtoDF[idx];
    case 5: return T_URtoUL[idx];
    case 6: return T_UBtoDF[idx];
    case 7: return T_merge[idx];
  }
  return -999;
}

__attribute__((export_name("table_sum"))) int table_sum(int kind) {
  init_tables();
  long s = 0;
  switch (kind) {
    case 0: for (int i = 0; i < N_TWIST*18; i++) s += T_twist[i]; break;
    case 1: for (int i = 0; i < N_FLIP*18; i++) s += T_flip[i]; break;
    case 2: for (int i = 0; i < N_FRTOBR*18; i++) s += T_FRtoBR[i]; break;
    case 3: for (int i = 0; i < N_URFTODLF*18; i++) s += T_URFtoDLF[i]; break;
    case 4: for (int i = 0; i < N_URTODF*18; i++) s += T_URtoDF[i]; break;
    case 5: for (int i = 0; i < N_URTOUL*18; i++) s += T_URtoUL[i]; break;
    case 6: for (int i = 0; i < N_UBTODF*18; i++) s += T_UBtoDF[i]; break;
    case 7: for (int i = 0; i < 336*336; i++) s += T_merge[i]; break;
    case 8: for (int i = 0; i < N_SLICE1*N_TWIST; i++) s += T_sliceTwist[i]; break;
    case 9: for (int i = 0; i < N_SLICE1*N_FLIP; i++) s += T_sliceFlip[i]; break;
    case 10: for (int i = 0; i < N_SLICE2*N_URFTODLF*2; i++) s += T_sliceURFtoDLFParity[i]; break;
    case 11: for (int i = 0; i < N_SLICE2*N_URTODF*2; i++) s += T_sliceURtoDFParity[i]; break;
  }
  return (int)(s & 0xffffffff);
}

__attribute__((export_name("debug_coords"))) int debug_coords(void) {
  Cube cube;
  int valid = facelets_to_cube(BUF_IN, &cube);
  if (valid != 1) return valid;
  BUF_OUT[0] = (unsigned char)flip_get(&cube);
  BUF_OUT[1] = (unsigned char)(flip_get(&cube) >> 8);
  BUF_OUT[2] = (unsigned char)twist_get(&cube);
  BUF_OUT[3] = (unsigned char)(twist_get(&cube) >> 8);
  int fr = perm_get(&cube, 0, 8, 11, 1);
  BUF_OUT[4] = (unsigned char)fr;
  BUF_OUT[5] = (unsigned char)(fr >> 8);
  int ur = perm_get(&cube, 1, 0, 5, 0);
  BUF_OUT[6] = (unsigned char)ur;
  BUF_OUT[7] = (unsigned char)(ur >> 8);
  int ue = perm_get(&cube, 0, 0, 5, 0);
  BUF_OUT[8] = (unsigned char)ue;
  BUF_OUT[9] = (unsigned char)(ue >> 8);
  BUF_OUT[10] = (unsigned char)corner_parity(&cube);
  return 1;
}

__attribute__((export_name("in_buf"))) char *in_buf(void) { return BUF_IN; }
__attribute__((export_name("out_buf"))) unsigned char *out_buf(void) { return BUF_OUT; }

// Solves the 54-letter facelet string in BUF_IN. Returns move count, or -1.
// max_len: longest solution accepted; nodes: search node budget.
__attribute__((export_name("solve_cube"))) int solve_cube(int max_len, int nodes) {
  init_tables();
  Cube cube;
  int valid = facelets_to_cube(BUF_IN, &cube);
  if (valid != 1) return valid;
  S_flip0 = flip_get(&cube);
  S_twist0 = twist_get(&cube);
  S_frtobr0 = perm_get(&cube, 0, 8, 11, 1);
  S_slice0 = S_frtobr0 / 24;
  S_parity0 = corner_parity(&cube);
  S_urftodlf0 = perm_get(&cube, 1, 0, 5, 0);
  S_urtoul0 = perm_get(&cube, 0, 0, 2, 0);
  S_ubtodf0 = perm_get(&cube, 0, 3, 5, 0);
  for (int i = 0; i < 18; i++) IN_MOVES2[i] = 0;
  for (int k = 0; k < 10; k++) IN_MOVES2[MOVES2[k]] = 1;
  S_best_len = max_len + 1;
  S_spent = 0;
  S_nodes = nodes;
  S_stop = 0;
  for (int d1 = 0; d1 < S_best_len && !S_stop; d1++) phase1(0, d1, S_flip0, S_twist0, S_slice0, 6);
  if (S_best_len > max_len) return -1;
  for (int i = 0; i < S_best_len; i++) BUF_OUT[i] = (unsigned char)S_best[i];
  return S_best_len;
}
