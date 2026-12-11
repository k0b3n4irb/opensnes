// A compare repeated across one branch stays when a label between the two
// is named by a jump: the way in through `goto mid` brings flags of its own
// (QBE_NO_ROTATE=1 keeps the `bra @mid` the rotation would replace by a
// copy of the test). The loop counter lives in X: `cpx.w #3` twice.
unsigned int g0, g1;

void f(unsigned int n) {
    unsigned int i;
    for (i = 0; i < n; i++) {
        if (i == 3) continue;
    mid:
        if (i < 3) {
            g0 += 5;
            if (g1) { g1 = 0; g0 = i; goto mid; }
        } else
            g0 = 2;
    }
}
