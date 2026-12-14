# NOSE4Web

The NOSE4Web fixes (NHL94Genesis docs/NOSE4WEB.md: found by the NHL94 Match Viewer project, brought to NHL 94 ROMs by
NOSE4Web, Tickenest; written here from the descriptions, our own code), each in the folder named as the NHL 94 Genesis
ROM's `mods/nose4web/<name>/` mod (mods/README.md lists them). `values.c` holds the number rows' values (the ROM's
`values.js`). The fixes that are one-line changes inside a routine (a constant, a compare) stay there, marked by their
`FIX()` or `RULE()` (src/rules.h FIX_*, RULE_N4W_*).
