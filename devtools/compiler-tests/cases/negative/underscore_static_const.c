// A file-scope static whose name starts with `_` is emitted `_t.<stem>`, and
// WLA-DX keeps a label that starts with `_` inside its own section: the read
// from main's section cannot reach it. wlalink then retries the reference
// without its first dotted part and, in main.c, found the function `main`:
// `lda.l _t.main+2,x` read main+2 and the table was left out of the ROM,
// without a word. The back end now refuses the name.
static const unsigned char _t[] = {0x11, 0x22, 0x33, 0x44};
volatile unsigned short r;
volatile unsigned char i;
void pick(void) { r = _t[i + 2]; }
