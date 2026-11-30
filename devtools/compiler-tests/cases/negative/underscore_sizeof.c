// `_sizeof_<label>` is WLA-DX's size of a label: an `extern` of that name
// linked to the address 1 (the size of a one-byte `plain_x` in assembly) and
// the read took whatever bank $00 held there, without a word.
extern const unsigned char _sizeof_plain_x;
unsigned char size_read(void) { return _sizeof_plain_x; }
