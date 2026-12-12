// A jump to a bare return is the return: a `bra` / `jmp` to a block that
// is `rtl` alone, or `txa` / `tya` then `rtl`, becomes a copy of it.
#define REG_A (*(volatile unsigned char *)0x2107)
#define REG_B (*(volatile unsigned char *)0x2108)
#define REG_C (*(volatile unsigned char *)0x2109)
#define REG_D (*(volatile unsigned char *)0x210A)
unsigned int g0, g1;
const unsigned char tab[64] = {1, 2, 3};

// A switch whose cases each break to the join, which is `rtl` alone.
void sw(unsigned char bg, unsigned char v) {
    switch (bg) {
    case 0: REG_A = v; break;
    case 1: REG_B = v; break;
    case 2: REG_C = v; break;
    case 3: REG_D = v; break;
    }
}

// The result lives in X: the join is `txa / rtl`.
unsigned int pick(unsigned int a) {
    unsigned int r;
    if (a < 64) r = tab[a];
    else if (a < 128) r = tab[127 - a];
    else r = -tab[a - 128];
    return r;
}

// A conditional way to a bare return: the triple `bcc + / jmp @L / +` (the
// body is beyond a short branch's reach) becomes `bcc + / rtl / +`.
#define R(n) (*(volatile unsigned char *)(0x2100 + (n)))
void longf(unsigned int a) {
    if (a >= g0)
        return;
    R(1) = a; R(2) = a; R(3) = a; R(4) = a; R(5) = a; R(6) = a; R(7) = a; R(8) = a;
    R(9) = a; R(10) = a; R(11) = a; R(12) = a; R(13) = a; R(14) = a; R(15) = a; R(16) = a;
    R(17) = a; R(18) = a; R(19) = a; R(20) = a; R(21) = a; R(22) = a; R(23) = a; R(24) = a;
    R(25) = a; R(26) = a; R(27) = a; R(28) = a; R(29) = a; R(30) = a; R(31) = a; R(32) = a;
    g1 = a;
}
