// QBE_NO_JUMP_NEXT=1: the jumps to the next instruction of jump_next stay
// (the same function).
unsigned int g0, g1;

void sw(unsigned int a) {
    switch (a) {
    case 0: g0 = 1; break;
    case 1: g0 = 2; break;
    case 2: g1 = 3; break;
    default: g0 = 4; break;
    }
}
