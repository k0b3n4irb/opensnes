// A global object whose name starts with `_`: its label stays inside its own
// RAM section, so every read from a function failed the link ("unknown
// label"). Refused at compile time with the name.
unsigned short _g;
unsigned short read_g(void) { return _g + 1; }
