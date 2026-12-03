#ifndef ORBIT_EXTRACT_H
#define ORBIT_EXTRACT_H
#include <stdbool.h>
#include <stddef.h>
/* Rename a regular file without ever replacing an existing name. */
/* Remove one of Orbit's own staging folders; never follows links. */
/* A single name exFAT can store that is not one of Orbit's own (".orbit-"). */
bool extract_name_ok(const char *name);
#endif
