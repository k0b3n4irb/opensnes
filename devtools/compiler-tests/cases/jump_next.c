// A jump to the next instruction is dropped: the targets below are reached
// through labels alone (a switch whose default follows its last test).
unsigned int g0, g1;

void sw(unsigned int a) {
    switch (a) {
    case 0: g0 = 1; break;
    case 1: g0 = 2; break;
    case 2: g1 = 3; break;
    default: g0 = 4; break;
    }
}
