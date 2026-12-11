// QBE_NO_CMP_REPEAT=1: the repeated compare of cmp_repeat stays (the same
// function).
unsigned int g0;

void sw(unsigned int a) {
    switch (a) {
    case 1: g0 = 10; break;
    case 5: g0 = 50; break;
    case 9: g0 = 90; break;
    default: g0 = 0; break;
    }
}
