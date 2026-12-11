// QBE_SHORT_ONE_PASS=1: the old short-branch pass (one sweep, 124 bytes both
// ways). The three branches short_branch_fixpoint shortens stay long here:
// 127 bytes after a second sweep, 127 forward, 128 back.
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

void back128(unsigned int n) {
    unsigned int i;
    for (i = 0; i < n; i++) {
        g0 = 1; g1 = i; g2 = 3; g3 = i; g4 = 5; g5 = 6; g6 = 7; g7 = 8;
        g8 = 9; g9 = 10; g10 = 11; g11 = 12; g12 = 13; g13 = 14; g14 = 15; g15 = 16;
        g16 = 17; g17 = 18; g18 = 19; g19 = 20; g20 = 21;
    }
}
