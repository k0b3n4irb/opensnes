// Names starting with `_` that give the assembler no label of that shape
// keep compiling (the refusals are negative/underscore_* and negative/_stem):
// members, a typedef, an enum constant, a parameter, locals, block-scope
// statics (labelled `<stem>_<name>.N`), a goto label (a child label of the
// function, `@_out.N`), a string that holds an underscore, and an object
// named `__…` that nothing names (the library's `__opensnes_force_emit_*`
// anchors: nothing tries to reach the label, so it is harmless). The runtime
// helper the multiply calls (`__mul16`) is written by the back end, not
// named by the C.
struct s { unsigned char _pad; unsigned short _w; };
typedef unsigned short _u16;
enum { _E1 = 3 };
unsigned short pick(unsigned short _p, unsigned short _q)
{
    static const unsigned char _tbl[4] = {1, 2, 3, 4};
    static unsigned short _calls;
    struct s _v;
    _u16 _i = _p & 3;
    _calls++;
    _v._pad = _tbl[_i];
    _v._w = _calls * _q;
    if (_p > 9)
        goto _out;
    return _v._pad + _v._w + _E1;
_out:
    return 7;
}
const char *msg(void) { return "_hello"; }
const char *(*const __keep_msg)(void) = msg;
