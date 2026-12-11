// The short-branch pass decides on an upper bound of the bytes in between
// (line_bytes) and its limits are exact: 127 bytes forward from the end of
// the 2-byte branch, 128 back (since 2026-12-11; 124 both ways before). It
// sweeps the function until nothing more shortens, then prints.
//
// Every line of these bodies has an exact bound (lda.w #k / sta.w g: 6 bytes,
// lda 4,s / sta.w g: 5, txa / sta.w g: 4), so the bound is the real
// distance. To re-derive after a codegen change: compile, count the bytes
// between the branch and its label, and swap a `g = k` (6) for a `g = b` (5)
// until the counts below hold again.
//
// fixpoint: the outer branch skips 127 bytes once the inner `if` is a
//           2-byte branch; on the first sweep that `if` was still five bytes
//           (130). Only the second sweep shortens it.
// fwd127:   127 bytes forward, shortened.
// fwd128:   128 bytes forward, kept long (QBE_SHORT_FAULT=1 shortens it and
//           the link refuses: "Too large distance (128 bytes ...)").
// back128:  the loop's bottom branch goes back 128 bytes, shortened; its top
//           test skips 128 bytes forward and stays long.
unsigned int g0, g1, g2, g3, g4, g5, g6, g7, g8, g9, g10, g11, g12, g13, g14, g15;
unsigned int g16, g17, g18, g19, g20, g21, g22, g23;

void fixpoint(unsigned int a, unsigned int b) {
    if (a < b) {
        g0 = 1; g1 = b; g2 = 3; g3 = b; g4 = 5; g5 = b; g6 = 7; g7 = 8;
        g8 = 9; g9 = 10;
        if (a == b + 3)
            g10 = 11;
        g11 = 12; g12 = 13; g13 = 14; g14 = 15; g15 = 16;
        g16 = 17; g17 = 18; g18 = 19; g19 = 20;
    }
}

void fwd127(unsigned int a, unsigned int b) {
    if (a < b) {
        g0 = 1; g1 = b; g2 = 3; g3 = b; g4 = 5; g5 = b; g6 = 7; g7 = b;
        g8 = 9; g9 = b; g10 = 11; g11 = 12; g12 = 13; g13 = 14; g14 = 15; g15 = 16;
        g16 = 17; g17 = 18; g18 = 19; g19 = 20; g20 = 21; g21 = 22;
    }
}

void fwd128(unsigned int a, unsigned int b) {
    if (a < b) {
        g0 = 1; g1 = b; g2 = 3; g3 = b; g4 = 5; g5 = b; g6 = 7; g7 = b;
        g8 = 9; g9 = 10; g10 = 11; g11 = 12; g12 = 13; g13 = 14; g14 = 15; g15 = 16;
        g16 = 17; g17 = 18; g18 = 19; g19 = 20; g20 = 21; g21 = 22;
    }
}

void back128(unsigned int n) {
    unsigned int i;
    for (i = 0; i < n; i++) {
        g0 = 1; g1 = i; g2 = 3; g3 = i; g4 = 5; g5 = 6; g6 = 7; g7 = 8;
        g8 = 9; g9 = 10; g10 = 11; g11 = 12; g12 = 13; g13 = 14; g14 = 15; g15 = 16;
        g16 = 17; g17 = 18; g18 = 19; g19 = 20; g20 = 21;
    }
}
