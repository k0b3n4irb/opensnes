/* A loop whose bound is a global tests at its bottom (rotatable, emitter):
 * the copy of the test re-reads the bound. A volatile bound keeps the
 * jump back to the test. */
typedef unsigned short u16;

u16 n, buf[64];
volatile u16 vn;

void fill(void)
{
    u16 i;
    for (i = 0; i < n; i++)
        buf[i] = i;
}

void fill_v(void)
{
    u16 i;
    for (i = 0; i < vn; i++)
        buf[i] = i;
}
