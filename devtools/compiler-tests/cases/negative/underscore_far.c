// The same for a `__far` object (bank $7E): its `.RAMSECTION ".far.N"` is a
// section like any other, and the label stays inside it.
static __far unsigned char _buf[64];
void fill(unsigned char v) { _buf[v & 63] = v; }
