/* ssx3_host.c -- ssx3_host.h on Windows and on Linux. */
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE   /* dladdr */
#endif
#include "ssx3_host.h"

#include <stdlib.h>
#include <string.h>

int ssx3_exe_dir(char *out, size_t cap)
{
    char *slash;
    if (!ssx3_exe_path(out, cap) || !(slash = strrchr(out, SSX3_SEP[0])))
        return 0;
    *slash = 0;
    return 1;
}

#ifdef _WIN32

#include <windows.h>
#include <dbghelp.h>
#include <shlobj.h>

#define WPATH (MAX_PATH * 2)

static int to_wide(const char *s, wchar_t *w, int cap) { return MultiByteToWideChar(CP_UTF8, 0, s, -1, w, cap) > 0; }
static int to_utf8(const wchar_t *w, char *s, size_t cap)
{
    return WideCharToMultiByte(CP_UTF8, 0, w, -1, s, (int)cap, NULL, NULL) > 0;
}

int ssx3_exe_path(char *out, size_t cap)
{
    wchar_t w[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, w, MAX_PATH);
    return n && n < MAX_PATH && to_utf8(w, out, cap);
}

int ssx3_default_user_dir(char *out, size_t cap)
{
    wchar_t w[MAX_PATH];
    return SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PERSONAL, NULL, 0, w)) && wcscat_s(w, MAX_PATH, L"\\ssx3") == 0 &&
           to_utf8(w, out, cap);
}

FILE *ssx3_fopen(const char *path, const char *mode)
{
    wchar_t w[WPATH], m[8];
    FILE *f = NULL;
    if (!to_wide(path, w, WPATH) || !to_wide(mode, m, 8) || _wfopen_s(&f, w, m))
        return NULL;
    return f;
}

int ssx3_mkdir(const char *path)
{
    wchar_t w[WPATH];
    return to_wide(path, w, WPATH) && (CreateDirectoryW(w, NULL) || GetLastError() == ERROR_ALREADY_EXISTS);
}

int ssx3_exists(const char *path)
{
    wchar_t w[WPATH];
    return to_wide(path, w, WPATH) && GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES;
}

int ssx3_replace(const char *from, const char *to)
{
    wchar_t a[WPATH], b[WPATH];
    return to_wide(from, a, WPATH) && to_wide(to, b, WPATH) && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING);
}

int ssx3_remove(const char *path)
{
    wchar_t w[WPATH];
    return to_wide(path, w, WPATH) && DeleteFileW(w);
}

int ssx3_chdir(const char *path)
{
    wchar_t w[WPATH];
    return to_wide(path, w, WPATH) && SetCurrentDirectoryW(w);
}

void ssx3_setenv(const char *name, const char *value) { _putenv_s(name, value); }

uint32_t ssx3_ticks_ms(void) { return GetTickCount(); }

void ssx3_symbols_init(void)
{
    /* Up front rather than from inside a fault handler: at fault time the process is already in a
     * bad way, and SymInitialize allocates. Failure is not fatal -- no names then. */
    SymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME);
    SymInitialize(GetCurrentProcess(), NULL, TRUE);
}

int ssx3_symbol(uint64_t addr, char *name, size_t cap, uint64_t *start)
{
    /* SYMBOL_INFO is variable-length: the name is written past the struct. */
    char buf[sizeof(SYMBOL_INFO) + 256];
    SYMBOL_INFO *sym = (SYMBOL_INFO *)buf;
    DWORD64 disp = 0;
    memset(buf, 0, sizeof buf);
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 255;
    if (!SymFromAddr(GetCurrentProcess(), addr, &disp, sym))
        return 0;
    snprintf(name, cap, "%s", sym->Name);
    if (start)
        *start = sym->Address;
    return 1;
}

#else   /* Linux */

#include <dlfcn.h>
#include <errno.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int ssx3_exe_path(char *out, size_t cap)
{
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    if (n <= 0)
        return 0;
    out[n] = 0;
    return 1;
}

int ssx3_default_user_dir(char *out, size_t cap)
{
    const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    int n;
    if (x && *x == '/')
        n = snprintf(out, cap, "%s/ssx3", x);
    else if (h && *h)
        n = snprintf(out, cap, "%s/.local/share/ssx3", h);
    else
        return 0;
    return n > 0 && (size_t)n < cap;
}

FILE *ssx3_fopen(const char *path, const char *mode) { return fopen(path, mode); }

int ssx3_mkdir(const char *path)
{
    /* with its parents: ~/.local/share may not be there yet */
    char p[1024];
    size_t i, n = strlen(path);
    if (n >= sizeof p)
        return 0;
    memcpy(p, path, n + 1);
    for (i = 1; i < n; i++)
        if (p[i] == '/') {
            p[i] = 0;
            mkdir(p, 0755);
            p[i] = '/';
        }
    return mkdir(p, 0755) == 0 || errno == EEXIST;
}

int ssx3_exists(const char *path) { return access(path, F_OK) == 0; }
int ssx3_replace(const char *from, const char *to) { return rename(from, to) == 0; }
int ssx3_remove(const char *path) { return unlink(path) == 0; }
int ssx3_chdir(const char *path) { return chdir(path) == 0; }
void ssx3_setenv(const char *name, const char *value) { setenv(name, value, 1); }

uint32_t ssx3_ticks_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

void ssx3_symbols_init(void) {}

int ssx3_symbol(uint64_t addr, char *name, size_t cap, uint64_t *start)
{
    /* the executable's own functions are in its dynamic symbol table (linked with -rdynamic) */
    Dl_info di;
    if (!dladdr((void *)(uintptr_t)addr, &di) || !di.dli_sname)
        return 0;
    snprintf(name, cap, "%s", di.dli_sname);
    if (start)
        *start = (uint64_t)(uintptr_t)di.dli_saddr;
    return 1;
}

#endif
