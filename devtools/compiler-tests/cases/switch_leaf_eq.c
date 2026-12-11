// A switch leaf (a case with no child in cproc's compare tree) is tested
// for equality alone: both ways of its `<` test went to the default.
unsigned int g0;

void sw(unsigned int a) {
    switch (a) {
    case 1: g0 = 10; break;
    case 5: g0 = 50; break;
    case 9: g0 = 90; break;
    default: g0 = 0; break;
    }
}
