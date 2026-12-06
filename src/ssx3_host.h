/* ssx3_host.h -- what the port asks of the system it runs on (Windows, Linux). Paths are UTF-8. */
#ifndef SSX3_HOST_H
#define SSX3_HOST_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef _WIN32
#define SSX3_SEP "\\"
#else
#define SSX3_SEP "/"
#endif

/* The game's own file (ssx3.exe, ssx3) and its folder, without a separator at the end. 0: not known. */
int ssx3_exe_path(char *out, size_t cap);
int ssx3_exe_dir(char *out, size_t cap);
/* Where saves go unless the install is portable: Documents\ssx3, ~/.local/share/ssx3. 0: not known. */
int ssx3_default_user_dir(char *out, size_t cap);

FILE *ssx3_fopen(const char *path, const char *mode);
int ssx3_mkdir(const char *path);                      /* 1: it is there (made now or before) */
int ssx3_exists(const char *path);
int ssx3_replace(const char *from, const char *to);    /* from takes to's place; 1: done */
int ssx3_remove(const char *path);                     /* 1: removed */
int ssx3_chdir(const char *path);
void ssx3_setenv(const char *name, const char *value); /* for getenv in this process */
uint32_t ssx3_ticks_ms(void);

/* The function a code address is in (the generated functions are symbols: sub_0001FA00): its name and
 * where it starts. 0: none. ssx3_symbols_init once, before a fault needs them. */
void ssx3_symbols_init(void);
int ssx3_symbol(uint64_t addr, char *name, size_t cap, uint64_t *start);

#ifdef __cplusplus
}
#endif

#endif
