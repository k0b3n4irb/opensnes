// A local jump within reach is a `bra` (2 bytes instead of 3), with the exact
// bounds of the short branches. The else is emitted first, and its jump to
// the join skips the then-part: 127 bytes forward is a bra, 128 stays a jmp
// (the assembler would refuse the bra). A loop left by a break jumps back to
// its top: 128 bytes back (the bra's own two included) is a bra, 129 a jmp.
// short_branch_bra_off: QBE_NO_BRA=1 keeps every jmp.
unsigned int g0, g1, g2, g3, g4, g5, g6, g7, g8, g9, g10, g11, g12, g13, g14, g15;
unsigned int g16, g17, g18, g19, g20, g21, g31;

unsigned int near_else(unsigned int a, unsigned int b) {
    if (a < b)
        g0 = a;
    else
        g1 = b;
    return b;
}

void fwd127(unsigned int a, unsigned int b) {
    if (a < b) {
        g0 = b; g1 = b; g2 = a; g3 = 1; g4 = 2; g5 = 3; g6 = 4; g7 = 5; g8 = 6; g9 = 7;
        g10 = 8; g11 = 9; g12 = 10; g13 = 11; g14 = 12; g15 = 13; g16 = 14; g17 = 15;
        g18 = 16; g19 = 17; g20 = 18; g21 = 19;
    } else {
        g31 = a;
    }
}

void fwd128(unsigned int a, unsigned int b) {
    if (a < b) {
        g0 = b; g1 = b; g2 = 1; g3 = 2; g4 = 3; g5 = 4; g6 = 5; g7 = 6; g8 = 7; g9 = 8;
        g10 = 9; g11 = 10; g12 = 11; g13 = 12; g14 = 13; g15 = 14; g16 = 15; g17 = 16;
        g18 = 17; g19 = 18; g20 = 19; g21 = 20;
    } else {
        g31 = a;
    }
}

void back128(unsigned int a) {
    for (;;) {
        g0 = a; g1 = 1; g2 = 2; g3 = 3; g4 = 4; g5 = 5; g6 = 6; g7 = 7;
        g8 = 8; g9 = 9; g10 = 10; g11 = 11; g12 = 12; g13 = 13; g14 = 14; g15 = 15;
        g16 = 16; g17 = 17; g18 = 18;
        if (g31 == a)
            break;
        g19 = 19;
    }
}

void back129(unsigned int a) {
    for (;;) {
        g0 = a; g20 = a; g1 = 1; g2 = 2; g3 = 3; g4 = a; g5 = 5; g6 = a; g7 = 7;
        g8 = 8; g9 = 9; g10 = 10; g11 = 11; g12 = 12; g13 = 13; g14 = 14; g15 = 15;
        g16 = 16; g17 = 17; g18 = 18;
        if (g31 == a)
            break;
        g19 = 19;
    }
}
