/* A header-only library another build system installed into this prefix.
   GREETING_TEXT comes from the package's CPS description, not from here. */
#pragma once
#ifndef GREETING_TEXT
#error "GREETING_TEXT is stated by Greeting.cps; the build did not read it"
#endif
static inline const char* greeting(void) { return GREETING_TEXT; }
