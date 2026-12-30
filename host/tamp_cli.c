/* Cross-platform CLI argument & live keyboard modifier reader for Carafe `owns_main = true` apps.
 * Works identically on macOS (`_NSGetArgc`/`_NSGetArgv` + CoreGraphics modifier flags),
 * Linux (`/proc/self/cmdline` + X11 modifier hook), and Windows (`GetCommandLineW` + `GetKeyState`).
 *
 * Modifier bitmask returned by `tamp_host_modifiers()`:
 *   bit 0 (1): Alt / Option
 *   bit 1 (2): Control
 *   bit 2 (4): Command / Super
 *   bit 3 (8): Shift
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <crt_externs.h>
#include <CoreGraphics/CoreGraphics.h>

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

int32_t tamp_host_modifiers(void) {
    CGEventFlags f = CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState);
    int32_t m = 0;
    if (f & kCGEventFlagMaskAlternate) m |= 1;
    if (f & kCGEventFlagMaskControl)   m |= 2;
    if (f & kCGEventFlagMaskCommand)   m |= 4;
    if (f & kCGEventFlagMaskShift)     m |= 8;
    return m;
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

int32_t tamp_host_modifiers(void) {
    int32_t m = 0;
    if (GetKeyState(VK_MENU) < 0)    m |= 1;
    if (GetKeyState(VK_CONTROL) < 0) m |= 2;
    if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) m |= 4;
    if (GetKeyState(VK_SHIFT) < 0)   m |= 8;
    return m;
}

#else
/* Linux / POSIX: read NUL-delimited `/proc/self/cmdline` + X11 modifier state hook. */
#include <stdio.h>

static int g_linux_argc = -1;
static char *g_linux_buf = NULL;
static char **g_linux_argv = NULL;
static int32_t g_linux_mods = 0;

void tamp_linux_set_modifiers(int32_t mods) {
    g_linux_mods = mods;
}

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

int32_t tamp_host_modifiers(void) {
    return g_linux_mods;
}
#endif
