// The address of such a name stored in an initialised object goes through
// the data path, not a function's: refused there too.
extern void _handler(void);
void (*const hook)(void) = _handler;
