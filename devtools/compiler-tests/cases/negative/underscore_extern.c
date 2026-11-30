// An `extern` whose name starts with `_`, meant for a table written in
// assembly: a label `_tbl:` there stays inside its section and the link
// fails ("unknown label"). Refused at the reference.
extern const unsigned char _tbl[];
unsigned char at(unsigned char i) { return _tbl[i]; }
