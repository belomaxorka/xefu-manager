#ifndef XEFU_UPDATE_H
#define XEFU_UPDATE_H

#include <stddef.h>

/* Call from one worker at a time, with the application's directory as cwd.
 * The callback runs synchronously on that worker. 0 = success, -1 = error. */
int update_profiles(const char *compat,
                    void (*progress)(const char *text, int current, int total),
                    char *status, size_t cap);

#endif
