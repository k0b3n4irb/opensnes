// A global function whose name starts with `_`, called from its own unit:
// the call's section cannot reach the label. (Another unit calling it is
// refused there; a definition nothing names is left alone.)
unsigned _step(unsigned x) { return x + 7; }
unsigned walk(unsigned x) { return _step(_step(x)); }
