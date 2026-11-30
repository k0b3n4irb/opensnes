// A source whose name starts with `_`: the label of an unnamed object (here
// a block-scope static) is `<stem>_<name>.N`, so `_stem_tbl.N`, which the
// assembler keeps inside its section; the read failed the link. The name of
// the fixture is the test.
unsigned char pick(unsigned char i)
{
    static const unsigned char tbl[4] = {1, 2, 3, 4};
    return tbl[i & 3];
}
