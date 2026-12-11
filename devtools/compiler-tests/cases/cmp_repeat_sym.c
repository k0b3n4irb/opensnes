// A compare whose operand is memory is not dropped: `g` is volatile, the
// C reads it twice, and an interrupt may change it between the reads.
volatile unsigned int g;
unsigned int r;

void f(unsigned int x) {
    if (x == g)
        r = 1;
    else if (x < g)
        r = 2;
}
