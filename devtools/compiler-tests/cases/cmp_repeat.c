// A compare repeated across one conditional branch, with nothing in
// between but a label nobody names, is dropped (the switch root).
unsigned int g0;

void sw(unsigned int a) {
    switch (a) {
    case 1: g0 = 10; break;
    case 5: g0 = 50; break;
    case 9: g0 = 90; break;
    default: g0 = 0; break;
    }
}
