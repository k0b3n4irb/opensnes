// QBE_NO_TAIL_RTL=1: the triple of tail_rtl_cond stays (the same
// functions). A conditional jump to a bare return, the triple
// `bxx + / jmp @L / +` the sweeps leave long, @L a bare `rtl`, becomes
// `bxx + / rtl / +` (the short branch still skips the middle).
#define R(n) (*(volatile unsigned char *)(0x2100 + (n)))
unsigned int g0, g1;

// The body is beyond a short branch's reach: the triple stays long, its
// middle becomes the `rtl`.
void longf(unsigned int a) {
    if (a >= g0)
        return;
    R(1) = a; R(2) = a; R(3) = a; R(4) = a; R(5) = a; R(6) = a; R(7) = a; R(8) = a;
    R(9) = a; R(10) = a; R(11) = a; R(12) = a; R(13) = a; R(14) = a; R(15) = a; R(16) = a;
    R(17) = a; R(18) = a; R(19) = a; R(20) = a; R(21) = a; R(22) = a; R(23) = a; R(24) = a;
    R(25) = a; R(26) = a; R(27) = a; R(28) = a; R(29) = a; R(30) = a; R(31) = a; R(32) = a;
    g1 = a;
}

// Within reach: the triple is shortened to one branch (2 bytes, better
// than `bxx + / rtl`, 3), never rewritten.
void shortf(unsigned int a) {
    if (a >= g0)
        return;
    R(1) = a;
    g1 = a;
}
