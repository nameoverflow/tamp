/* Cross-platform CLI argument reader for Carafe `owns_main = true` native apps.
 * Works identically on macOS (`_NSGetArgc`/`_NSGetArgv`), Linux (`/proc/self/cmdline`),
 * and Windows (`GetCommandLineW` + `CommandLineToArgvW` -> UTF-8).
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <crt_externs.h>

int32_t tamp_host_arg_count(void) {
    int *p = _NSGetArgc();
    return p ? (int32_t)(*p) : 0;
}

const char *tamp_host_arg_at(int32_t idx) {
    int *pc = _NSGetArgc();
    char ***pv = _NSGetArgv();
    if (!pc || !pv || !(*pv) || idx < 0 || idx >= *pc) return "";
    const char *s = (*pv)[idx];
    return s ? s : "";
}

#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

static int g_win_argc = -1;
static char **g_win_argv = NULL;

static void tamp_win_init_args(void) {
    if (g_win_argc >= 0) return;
    g_win_argc = 0;
    int wargc = 0;
    LPWSTR *wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    if (!wargv || wargc <= 0) return;
    g_win_argv = (char **)calloc((size_t)wargc, sizeof(char *));
    if (!g_win_argv) {
        LocalFree(wargv);
        return;
    }
    for (int i = 0; i < wargc; i++) {
        int n = WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, NULL, 0, NULL, NULL);
        if (n > 0) {
            char *u8 = (char *)malloc((size_t)n);
            if (u8) {
                WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, u8, n, NULL, NULL);
                g_win_argv[i] = u8;
            }
        }
        if (!g_win_argv[i]) g_win_argv[i] = _strdup("");
    }
    g_win_argc = wargc;
    LocalFree(wargv);
}

int32_t tamp_host_arg_count(void) {
    tamp_win_init_args();
    return (int32_t)g_win_argc;
}

const char *tamp_host_arg_at(int32_t idx) {
    tamp_win_init_args();
    if (!g_win_argv || idx < 0 || idx >= g_win_argc) return "";
    return g_win_argv[idx] ? g_win_argv[idx] : "";
}

#else
/* Linux / POSIX: read NUL-delimited `/proc/self/cmdline`. */
#include <stdio.h>

static int g_linux_argc = -1;
static char *g_linux_buf = NULL;
static char **g_linux_argv = NULL;

static void tamp_linux_init_args(void) {
    if (g_linux_argc >= 0) return;
    g_linux_argc = 0;
    FILE *f = fopen("/proc/self/cmdline", "rb");
    if (!f) return;
    size_t cap = 4096, len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) { fclose(f); return; }
    for (;;) {
        if (len + 1024 >= cap) {
            cap *= 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) { free(buf); fclose(f); return; }
            buf = nb;
        }
        size_t n = fread(buf + len, 1, 1024, f);
        len += n;
        if (n < 1024) break;
    }
    fclose(f);
    buf[len] = '\0';
    int count = 0;
    for (size_t i = 0; i < len; ) {
        count++;
        while (i < len && buf[i] != '\0') i++;
        i++;
    }
    if (count == 0) { free(buf); return; }
    g_linux_argv = (char **)calloc((size_t)count, sizeof(char *));
    if (!g_linux_argv) { free(buf); return; }
    int k = 0;
    for (size_t i = 0; i < len && k < count; ) {
        g_linux_argv[k++] = buf + i;
        while (i < len && buf[i] != '\0') i++;
        i++;
    }
    g_linux_buf = buf;
    g_linux_argc = count;
}

int32_t tamp_host_arg_count(void) {
    tamp_linux_init_args();
    return (int32_t)g_linux_argc;
}

const char *tamp_host_arg_at(int32_t idx) {
    tamp_linux_init_args();
    if (!g_linux_argv || idx < 0 || idx >= g_linux_argc) return "";
    return g_linux_argv[idx] ? g_linux_argv[idx] : "";
}
#endif
