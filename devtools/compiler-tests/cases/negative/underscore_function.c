// A static function whose name starts with `_` (`_f.<stem>`): its callers'
// sections cannot reach the label. Refused when the function is parsed, so
// the verdict does not depend on whether an inliner absorbs it.
static unsigned _f(unsigned x) { return x * 3 + 1; }
unsigned twice(unsigned x) { return _f(x) + _f(x + 1); }
