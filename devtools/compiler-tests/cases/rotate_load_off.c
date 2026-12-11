/* rotate_load with the widened rule off: the jump back to the test. */
typedef unsigned short u16;

u16 n, buf[64];

void fill(void)
{
    u16 i;
    for (i = 0; i < n; i++)
        buf[i] = i;
}
