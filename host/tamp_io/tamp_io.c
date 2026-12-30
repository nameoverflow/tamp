/* `tamp` Thin Cross-Platform Large-File I/O & SIMD Kernel (`host/tamp_io.c`)
 *
 * Provides strictly the 4 OS/hardware primitives required for GB-scale editing:
 * 1. Read-only zero-copy file mapping (`mmap`/`munmap` on POSIX, `CreateFileMapping`/`MapViewOfFile` on Windows).
 * 2. SIMD newline + UTF-16 length scanner (ARM64 NEON `vceqq_u8`, x86_64 AVX2/SSE2, scalar fallback).
 * 3. Streaming zero-bloat atomic file save (64KB buffered temp file in target dir + `fsync` + atomic `rename`).
 * 4. Process resident memory / physical footprint probe for real benchmark verification.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>

#if defined(__aarch64__) || defined(_M_ARM64)
#include <arm_neon.h>
#define TAMP_SIMD_NEON 1
#elif defined(__AVX2__)
#include <immintrin.h>
#define TAMP_SIMD_AVX2 1
#elif defined(__SSE2__) || defined(_M_X64) || defined(_M_AMD64)
#include <emmintrin.h>
#define TAMP_SIMD_SSE2 1
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef PSAPI_VERSION
#define PSAPI_VERSION 2
#endif
#include <windows.h>
#include <psapi.h>

static void tamp_win_delete_utf8(const char *path) {
    if (!path || !path[0]) return;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
    if (wlen <= 0) return;
    wchar_t *wpath = (wchar_t *)malloc((size_t)wlen * sizeof(wchar_t));
    if (!wpath) return;
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, wlen);
    DeleteFileW(wpath);
    free(wpath);
}
#else
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach/mach.h>
#include <mach/task_info.h>
#endif
#endif

/* ============================================================================
 * 1. SIMD Newline + UTF-16 Unit Counter & Nth-Newline Finder
 *
 * UTF-8 to UTF-16 code-unit identity (exact for valid UTF-8):
 *   utf16_len = byte_len - count(0x80..0xBF) + count(0xF0..0xFF)
 *     - 1-byte (0x00..0x7F): 1 - 0 + 0 = 1
 *     - 2-byte (0xC0..0xDF + 1 cont): 2 - 1 + 0 = 1
 *     - 3-byte (0xE0..0xEF + 2 cont): 3 - 2 + 0 = 1
 *     - 4-byte (0xF0..0xF4 + 3 cont): 4 - 3 + 1 = 2 (surrogate pair)
 * ============================================================================ */

static void tamp_simd_scan_nl_u16_impl(
    const uint8_t *p,
    int64_t len,
    int64_t *out_nl,
    int64_t *out_u16
) {
    int64_t nl = 0;
    int64_t cont = 0;
    int64_t lead4 = 0;
    int64_t i = 0;

#if defined(TAMP_SIMD_NEON)
    const uint8x16_t v_nl    = vdupq_n_u8(0x0A);
    const uint8x16_t v_m60   = vdupq_n_u8(0xC0);
    const uint8x16_t v_80    = vdupq_n_u8(0x80);
    const uint8x16_t v_f0    = vdupq_n_u8(0xF0);

    while (i + 64 <= len) {
        /* Process in batches of up to 63 * 64 = 4032 bytes so 8-bit lane accumulators
         * never overflow (4 * 63 = 252 <= 255). */
        int64_t batch_end = i + 4032;
        if (batch_end > len) batch_end = len - ((len - i) & 63);

        uint8x16_t acc_nl    = vdupq_n_u8(0);
        uint8x16_t acc_cont  = vdupq_n_u8(0);
        uint8x16_t acc_lead4 = vdupq_n_u8(0);
        uint8x16_t hi_or     = vdupq_n_u8(0);

        /* Fast probe: accumulate newlines & OR of all bytes; only classify UTF-8 if non-ASCII seen */
        int64_t bstart = i;
        while (i < batch_end) {
            uint8x16_t d0 = vld1q_u8(p + i);
            uint8x16_t d1 = vld1q_u8(p + i + 16);
            uint8x16_t d2 = vld1q_u8(p + i + 32);
            uint8x16_t d3 = vld1q_u8(p + i + 48);

            acc_nl = vsubq_u8(acc_nl, vceqq_u8(d0, v_nl));
            acc_nl = vsubq_u8(acc_nl, vceqq_u8(d1, v_nl));
            acc_nl = vsubq_u8(acc_nl, vceqq_u8(d2, v_nl));
            acc_nl = vsubq_u8(acc_nl, vceqq_u8(d3, v_nl));

            hi_or = vorrq_u8(hi_or, vorrq_u8(vorrq_u8(d0, d1), vorrq_u8(d2, d3)));
            i += 64;
        }
        nl += (int64_t)vaddvq_u64(vpaddlq_u32(vpaddlq_u16(vpaddlq_u8(acc_nl))));

        /* Only pay UTF-8 continuation / 4-byte lead classification if any byte >= 0x80 */
        if (vmaxvq_u8(hi_or) >= 0x80) {
            for (int64_t j = bstart; j < batch_end; j += 64) {
                uint8x16_t d0 = vld1q_u8(p + j);
                uint8x16_t d1 = vld1q_u8(p + j + 16);
                uint8x16_t d2 = vld1q_u8(p + j + 32);
                uint8x16_t d3 = vld1q_u8(p + j + 48);

                acc_cont = vsubq_u8(acc_cont, vceqq_u8(vandq_u8(d0, v_m60), v_80));
                acc_cont = vsubq_u8(acc_cont, vceqq_u8(vandq_u8(d1, v_m60), v_80));
                acc_cont = vsubq_u8(acc_cont, vceqq_u8(vandq_u8(d2, v_m60), v_80));
                acc_cont = vsubq_u8(acc_cont, vceqq_u8(vandq_u8(d3, v_m60), v_80));

                acc_lead4 = vsubq_u8(acc_lead4, vceqq_u8(vandq_u8(d0, v_f0), v_f0));
                acc_lead4 = vsubq_u8(acc_lead4, vceqq_u8(vandq_u8(d1, v_f0), v_f0));
                acc_lead4 = vsubq_u8(acc_lead4, vceqq_u8(vandq_u8(d2, v_f0), v_f0));
                acc_lead4 = vsubq_u8(acc_lead4, vceqq_u8(vandq_u8(d3, v_f0), v_f0));
            }
            cont  += (int64_t)vaddvq_u64(vpaddlq_u32(vpaddlq_u16(vpaddlq_u8(acc_cont))));
            lead4 += (int64_t)vaddvq_u64(vpaddlq_u32(vpaddlq_u16(vpaddlq_u8(acc_lead4))));
        }
    }
#elif defined(TAMP_SIMD_AVX2)
    const __m256i v_nl  = _mm256_set1_epi8(0x0A);
    const __m256i v_m60 = _mm256_set1_epi8((char)0xC0);
    const __m256i v_80  = _mm256_set1_epi8((char)0x80);
    const __m256i v_f0  = _mm256_set1_epi8((char)0xF0);
    while (i + 32 <= len) {
        __m256i d = _mm256_loadu_si256((const __m256i *)(p + i));
        uint32_t m_nl = (uint32_t)_mm256_movemask_epi8(_mm256_cmpeq_epi8(d, v_nl));
        if (m_nl) nl += __builtin_popcount(m_nl);
        if (_mm256_movemask_epi8(d) != 0) {
            uint32_t m_c = (uint32_t)_mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_and_si256(d, v_m60), v_80));
            uint32_t m_4 = (uint32_t)_mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_and_si256(d, v_f0), v_f0));
            cont  += __builtin_popcount(m_c);
            lead4 += __builtin_popcount(m_4);
        }
        i += 32;
    }
#elif defined(TAMP_SIMD_SSE2)
    const __m128i v_nl  = _mm_set1_epi8(0x0A);
    const __m128i v_m60 = _mm_set1_epi8((char)0xC0);
    const __m128i v_80  = _mm_set1_epi8((char)0x80);
    const __m128i v_f0  = _mm_set1_epi8((char)0xF0);
    while (i + 16 <= len) {
        __m128i d = _mm_loadu_si128((const __m128i *)(p + i));
        uint32_t m_nl = (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(d, v_nl));
        while (m_nl) { nl++; m_nl &= m_nl - 1; }
        if (_mm_movemask_epi8(d) != 0) {
            uint32_t m_c = (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_and_si128(d, v_m60), v_80));
            uint32_t m_4 = (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_and_si128(d, v_f0), v_f0));
            while (m_c) { cont++; m_c &= m_c - 1; }
            while (m_4) { lead4++; m_4 &= m_4 - 1; }
        }
        i += 16;
    }
#endif

    /* Scalar tail */
    for (; i < len; i++) {
        uint8_t b = p[i];
        if (b == 0x0A) nl++;
        if ((b & 0xC0) == 0x80) cont++;
        else if ((b & 0xF0) == 0xF0) lead4++;
    }

    int64_t u16 = len - cont + lead4;
    if (u16 < 0) u16 = 0;
    *out_nl  = nl;
    *out_u16 = u16;
}

/* SIMD search for the `nth` (0-based) '\n' byte in `p[0..len)`. Returns offset or -1. */
static int64_t tamp_simd_find_nth_nl_impl(const uint8_t *p, int64_t len, int64_t nth) {
    if (nth < 0 || len <= 0) return -1;
    int64_t seen = 0;
    int64_t i = 0;

#if defined(TAMP_SIMD_NEON)
    const uint8x16_t v_nl = vdupq_n_u8(0x0A);
    while (i + 64 <= len) {
        uint8x16_t m0 = vceqq_u8(vld1q_u8(p + i), v_nl);
        uint8x16_t m1 = vceqq_u8(vld1q_u8(p + i + 16), v_nl);
        uint8x16_t m2 = vceqq_u8(vld1q_u8(p + i + 32), v_nl);
        uint8x16_t m3 = vceqq_u8(vld1q_u8(p + i + 48), v_nl);
        uint8x16_t sum = vsubq_u8(vdupq_n_u8(0), m0);
        sum = vsubq_u8(sum, m1);
        sum = vsubq_u8(sum, m2);
        sum = vsubq_u8(sum, m3);
        int64_t cnt = (int64_t)vaddvq_u8(sum);
        if (seen + cnt > nth) {
            for (int64_t k = 0; k < 64; k++) {
                if (p[i + k] == 0x0A) {
                    if (seen == nth) return i + k;
                    seen++;
                }
            }
        }
        seen += cnt;
        i += 64;
    }
#elif defined(TAMP_SIMD_AVX2)
    const __m256i v_nl = _mm256_set1_epi8(0x0A);
    while (i + 32 <= len) {
        uint32_t mask = (uint32_t)_mm256_movemask_epi8(
            _mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *)(p + i)), v_nl)
        );
        int64_t cnt = (int64_t)__builtin_popcount(mask);
        if (seen + cnt > nth) {
            while (mask) {
                int tz = __builtin_ctz(mask);
                if (seen == nth) return i + tz;
                seen++;
                mask &= mask - 1;
            }
        }
        seen += cnt;
        i += 32;
    }
#elif defined(TAMP_SIMD_SSE2)
    const __m128i v_nl = _mm_set1_epi8(0x0A);
    while (i + 16 <= len) {
        uint32_t mask = (uint32_t)_mm_movemask_epi8(
            _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i *)(p + i)), v_nl)
        );
        if (mask) {
            for (int k = 0; k < 16; k++) {
                if ((mask >> k) & 1u) {
                    if (seen == nth) return i + k;
                    seen++;
                }
            }
        }
        i += 16;
    }
#endif

    for (; i < len; i++) {
        if (p[i] == 0x0A) {
            if (seen == nth) return i;
            seen++;
        }
    }
    return -1;
}

/* Convert a target UTF-16 offset inside `p[0..len)` to a UTF-8 byte boundary offset. */
static int64_t tamp_utf16_to_byte_impl(const uint8_t *p, int64_t len, int64_t target_u16) {
    if (target_u16 <= 0 || len <= 0) return 0;
    int64_t i = 0;
    int64_t u16 = 0;
    while (i < len && u16 < target_u16) {
        uint8_t b = p[i];
        if (b < 0x80) {
            i += 1;
            u16 += 1;
        } else if (b < 0xC0) {
            i += 1;
        } else if (b < 0xE0) {
            i += (i + 2 <= len) ? 2 : (len - i);
            u16 += 1;
        } else if (b < 0xF0) {
            i += (i + 3 <= len) ? 3 : (len - i);
            u16 += 1;
        } else {
            i += (i + 4 <= len) ? 4 : (len - i);
            u16 += 2;
        }
    }
    return i;
}

/* ============================================================================
 * 2. Cross-Platform Read-Only `mmap` Backing Store
 * ============================================================================ */

typedef struct TampMmap {
    const uint8_t *data;
    int64_t len;
#if defined(_WIN32)
    HANDLE hFile;
    HANDLE hMap;
    struct TampMmap *next;
#endif
} TampMmap;

#if defined(_WIN32)
typedef struct TampWinDeferredDel {
    wchar_t *path;
    struct TampWinDeferredDel *next;
} TampWinDeferredDel;

static SRWLOCK g_win_mmap_lock = SRWLOCK_INIT;
static TampMmap *g_win_mmaps = NULL;
static TampWinDeferredDel *g_win_deferred_dels = NULL;
static int g_win_atexit_registered = 0;

static void tamp_win_sweep_deferred_locked(void) {
    TampWinDeferredDel **pp = &g_win_deferred_dels;
    while (*pp) {
        TampWinDeferredDel *node = *pp;
        if (DeleteFileW(node->path) || GetLastError() == ERROR_FILE_NOT_FOUND) {
            *pp = node->next;
            free(node->path);
            free(node);
        } else {
            pp = &node->next;
        }
    }
}

static void tamp_win_atexit_cleanup(void) {
    AcquireSRWLockExclusive(&g_win_mmap_lock);
    TampMmap *m = g_win_mmaps;
    while (m) {
        if (m->data) { UnmapViewOfFile(m->data); m->data = NULL; }
        if (m->hMap) { CloseHandle(m->hMap); m->hMap = NULL; }
        if (m->hFile && m->hFile != INVALID_HANDLE_VALUE) {
            CloseHandle(m->hFile);
            m->hFile = INVALID_HANDLE_VALUE;
        }
        m = m->next;
    }
    tamp_win_sweep_deferred_locked();
    ReleaseSRWLockExclusive(&g_win_mmap_lock);
}
#endif

void *tamp_mmap_open(const char *path, int64_t *out_len, int32_t *out_err) {
    if (out_len) *out_len = 0;
    if (out_err) *out_err = 0;
    if (!path) {
        if (out_err) *out_err = EINVAL;
        return NULL;
    }

    TampMmap *m = (TampMmap *)calloc(1, sizeof(TampMmap));
    if (!m) {
        if (out_err) *out_err = ENOMEM;
        return NULL;
    }

#if defined(_WIN32)
    int wlen = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
    if (wlen <= 0) {
        free(m);
        if (out_err) *out_err = EINVAL;
        return NULL;
    }
    wchar_t *wpath = (wchar_t *)malloc((size_t)wlen * sizeof(wchar_t));
    if (!wpath) {
        free(m);
        if (out_err) *out_err = ENOMEM;
        return NULL;
    }
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, wlen);
    HANDLE hf = CreateFileW(
        wpath,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    free(wpath);
    if (hf == INVALID_HANDLE_VALUE) {
        free(m);
        if (out_err) *out_err = (int32_t)GetLastError();
        return NULL;
    }
    LARGE_INTEGER fsz;
    if (!GetFileSizeEx(hf, &fsz)) {
        CloseHandle(hf);
        free(m);
        if (out_err) *out_err = (int32_t)GetLastError();
        return NULL;
    }
    m->len = (int64_t)fsz.QuadPart;
    if (m->len == 0) {
        CloseHandle(hf);
        m->hFile = INVALID_HANDLE_VALUE;
        m->hMap = NULL;
        m->data = NULL;
        if (out_len) *out_len = 0;
        return (void *)m;
    }
    HANDLE hmap = CreateFileMappingW(hf, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!hmap) {
        CloseHandle(hf);
        free(m);
        if (out_err) *out_err = (int32_t)GetLastError();
        return NULL;
    }
    const void *view = MapViewOfFile(hmap, FILE_MAP_READ, 0, 0, 0);
    if (!view) {
        CloseHandle(hmap);
        CloseHandle(hf);
        free(m);
        if (out_err) *out_err = (int32_t)GetLastError();
        return NULL;
    }
    CloseHandle(hf);
    m->hFile = INVALID_HANDLE_VALUE;
    m->hMap = hmap;
    m->data = (const uint8_t *)view;
    AcquireSRWLockExclusive(&g_win_mmap_lock);
    if (!g_win_atexit_registered) {
        g_win_atexit_registered = 1;
        atexit(tamp_win_atexit_cleanup);
    }
    m->next = g_win_mmaps;
    g_win_mmaps = m;
    ReleaseSRWLockExclusive(&g_win_mmap_lock);
    if (out_len) *out_len = m->len;
    return (void *)m;
#else
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        int e = errno;
        free(m);
        if (out_err) *out_err = e;
        return NULL;
    }
    struct stat st;
    if (fstat(fd, &st) != 0) {
        int e = errno;
        close(fd);
        free(m);
        if (out_err) *out_err = e;
        return NULL;
    }
    if (!S_ISREG(st.st_mode)) {
        close(fd);
        free(m);
        if (out_err) *out_err = EISDIR;
        return NULL;
    }
    m->len = (int64_t)st.st_size;
    if (m->len == 0) {
        close(fd);
        m->data = NULL;
        if (out_len) *out_len = 0;
        return (void *)m;
    }
    void *addr = mmap(NULL, (size_t)m->len, PROT_READ, MAP_PRIVATE, fd, 0);
    int map_err = errno;
    close(fd);
    if (addr == MAP_FAILED) {
        free(m);
        if (out_err) *out_err = map_err;
        return NULL;
    }
    m->data = (const uint8_t *)addr;
    if (out_len) *out_len = m->len;
    return (void *)m;
#endif
}

void tamp_mmap_free(void *raw) {
    if (!raw) return;
    TampMmap *m = (TampMmap *)raw;
#if defined(_WIN32)
    AcquireSRWLockExclusive(&g_win_mmap_lock);
    TampMmap **pp = &g_win_mmaps;
    while (*pp) {
        if (*pp == m) {
            *pp = m->next;
            break;
        }
        pp = &((*pp)->next);
    }
    if (m->data) { UnmapViewOfFile(m->data); m->data = NULL; }
    if (m->hMap) { CloseHandle(m->hMap); m->hMap = NULL; }
    if (m->hFile && m->hFile != INVALID_HANDLE_VALUE) { CloseHandle(m->hFile); m->hFile = INVALID_HANDLE_VALUE; }
    tamp_win_sweep_deferred_locked();
    ReleaseSRWLockExclusive(&g_win_mmap_lock);
#else
    if (m->data && m->len > 0) {
        munmap((void *)m->data, (size_t)m->len);
        m->data = NULL;
    }
#endif
    m->len = 0;
    free(m);
}

int64_t tamp_mmap_len(void *raw) {
    if (!raw) return 0;
    return ((TampMmap *)raw)->len;
}

int32_t tamp_mmap_byte_at(void *raw, int64_t off) {
    if (!raw) return 0;
    TampMmap *m = (TampMmap *)raw;
    if (!m->data || off < 0 || off >= m->len) return 0;
    return (int32_t)m->data[off];
}

int64_t tamp_mmap_copy_out(void *raw, int64_t off, int64_t count, uint8_t *dst) {
    if (!raw || !dst || count <= 0) return 0;
    TampMmap *m = (TampMmap *)raw;
    if (!m->data || off < 0 || off >= m->len) return 0;
    int64_t avail = m->len - off;
    int64_t n = (count < avail) ? count : avail;
    if (n > 0) memcpy(dst, m->data + off, (size_t)n);
    return n;
}

/* Bulk SIMD scan all `chunk_size` chunks of `mmap` in ONE C call!
 * Writes little-endian int64 `nl` into `out_nl_bytes` and `u16` into `out_u16_bytes`.
 * Returns number of chunks scanned.
 */
int64_t tamp_mmap_scan_chunks(
    void *raw,
    int64_t chunk_size,
    uint8_t *out_nl_bytes,
    uint8_t *out_u16_bytes,
    int64_t max_chunks
) {
    if (!raw || chunk_size <= 0 || max_chunks <= 0 || !out_nl_bytes || !out_u16_bytes) return 0;
    TampMmap *m = (TampMmap *)raw;
    if (!m->data || m->len <= 0) return 0;

#if !defined(_WIN32) && defined(MADV_SEQUENTIAL)
    madvise((void *)m->data, (size_t)m->len, MADV_SEQUENTIAL);
#endif

    int64_t *nl_arr  = (int64_t *)out_nl_bytes;
    int64_t *u16_arr = (int64_t *)out_u16_bytes;
    int64_t ci = 0;
    int64_t off = 0;
    while (off < m->len && ci < max_chunks) {
        int64_t clen = m->len - off;
        if (clen > chunk_size) clen = chunk_size;
        int64_t nl = 0, u16 = 0;
        tamp_simd_scan_nl_u16_impl(m->data + off, clen, &nl, &u16);
        nl_arr[ci]  = nl;
        u16_arr[ci] = u16;
        off += clen;
        ci++;
    }

#if !defined(_WIN32) && defined(MADV_NORMAL)
    madvise((void *)m->data, (size_t)m->len, MADV_NORMAL);
#endif
    return ci;
}

int64_t tamp_mmap_count_nl_u16(void *raw, int64_t off, int64_t count, int64_t *out_u16) {
    if (out_u16) *out_u16 = 0;
    if (!raw || count <= 0) return 0;
    TampMmap *m = (TampMmap *)raw;
    if (!m->data || off < 0 || off >= m->len) return 0;
    int64_t avail = m->len - off;
    int64_t n = (count < avail) ? count : avail;
    int64_t nl = 0, u16 = 0;
    tamp_simd_scan_nl_u16_impl(m->data + off, n, &nl, &u16);
    if (out_u16) *out_u16 = u16;
    return nl;
}

int64_t tamp_mmap_find_nth_nl(void *raw, int64_t off, int64_t count, int64_t nth) {
    if (!raw || count <= 0 || nth < 0) return -1;
    TampMmap *m = (TampMmap *)raw;
    if (!m->data || off < 0 || off >= m->len) return -1;
    int64_t avail = m->len - off;
    int64_t n = (count < avail) ? count : avail;
    return tamp_simd_find_nth_nl_impl(m->data + off, n, nth);
}

int64_t tamp_mmap_utf16_to_byte(void *raw, int64_t off, int64_t count, int64_t target_u16) {
    if (!raw || count <= 0 || target_u16 <= 0) return 0;
    TampMmap *m = (TampMmap *)raw;
    if (!m->data || off < 0 || off >= m->len) return 0;
    int64_t avail = m->len - off;
    int64_t n = (count < avail) ? count : avail;
    return tamp_utf16_to_byte_impl(m->data + off, n, target_u16);
}

/* SIMD scan helpers for Sidra `Bytes` / `String` raw pointers */
int64_t tamp_ptr_count_nl_u16(const uint8_t *p, int64_t off, int64_t count, int64_t *out_u16) {
    if (out_u16) *out_u16 = 0;
    if (!p || off < 0 || count <= 0) return 0;
    int64_t nl = 0, u16 = 0;
    tamp_simd_scan_nl_u16_impl(p + off, count, &nl, &u16);
    if (out_u16) *out_u16 = u16;
    return nl;
}

int64_t tamp_ptr_find_nth_nl(const uint8_t *p, int64_t off, int64_t count, int64_t nth) {
    if (!p || off < 0 || count <= 0 || nth < 0) return -1;
    return tamp_simd_find_nth_nl_impl(p + off, count, nth);
}

int64_t tamp_ptr_utf16_to_byte(const uint8_t *p, int64_t off, int64_t count, int64_t target_u16) {
    if (!p || off < 0 || count <= 0 || target_u16 <= 0) return 0;
    return tamp_utf16_to_byte_impl(p + off, count, target_u16);
}

int64_t tamp_str_count_nl_u16(const char *s, int64_t off, int64_t count, int64_t *out_u16) {
    return tamp_ptr_count_nl_u16((const uint8_t *)s, off, count, out_u16);
}

int64_t tamp_str_find_nth_nl(const char *s, int64_t off, int64_t count, int64_t nth) {
    return tamp_ptr_find_nth_nl((const uint8_t *)s, off, count, nth);
}

int64_t tamp_str_utf16_to_byte(const char *s, int64_t off, int64_t count, int64_t target_u16) {
    return tamp_ptr_utf16_to_byte((const uint8_t *)s, off, count, target_u16);
}

/* ============================================================================
 * 3. Streaming Zero-Bloat Atomic Save (64KB buffered -> fsync -> atomic rename)
 * ============================================================================ */

#define TAMP_SAVE_BUF_SIZE 65536

typedef struct TampSaveWriter {
    char *target_path;
    char *tmp_path;
    uint8_t buf[TAMP_SAVE_BUF_SIZE];
    size_t buf_used;
    int32_t last_err;
#if defined(_WIN32)
    HANDLE hFile;
#else
    int fd;
#endif
} TampSaveWriter;

static uint64_t g_tamp_tmp_seq = 1;

static int32_t tamp_write_all_raw(TampSaveWriter *w, const uint8_t *data, size_t len) {
    size_t off = 0;
    while (off < len) {
#if defined(_WIN32)
        DWORD chunk = (len - off > (size_t)0x40000000) ? (DWORD)0x40000000 : (DWORD)(len - off);
        DWORD written = 0;
        if (!WriteFile(w->hFile, data + off, chunk, &written, NULL)) {
            w->last_err = (int32_t)GetLastError();
            return -1;
        }
        off += (size_t)written;
#else
        ssize_t n = write(w->fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            w->last_err = errno;
            return -1;
        }
        off += (size_t)n;
#endif
    }
    return 0;
}

static int32_t tamp_save_flush(TampSaveWriter *w) {
    if (w->buf_used == 0) return 0;
    int32_t rc = tamp_write_all_raw(w, w->buf, w->buf_used);
    w->buf_used = 0;
    return rc;
}

static int32_t tamp_save_write_bytes_impl(TampSaveWriter *w, const uint8_t *src, int64_t len) {
    if (!w || len <= 0) return 0;
    if (!src) return -1;
    size_t rem = (size_t)len;
    const uint8_t *cur = src;

    /* If incoming chunk is >= 64KB, flush buffered bytes and write directly in 64KB slices
     * so we never copy huge chunks through the staging buffer. */
    if (rem >= TAMP_SAVE_BUF_SIZE) {
        if (tamp_save_flush(w) != 0) return -1;
        while (rem >= TAMP_SAVE_BUF_SIZE) {
            if (tamp_write_all_raw(w, cur, TAMP_SAVE_BUF_SIZE) != 0) return -1;
            cur += TAMP_SAVE_BUF_SIZE;
            rem -= TAMP_SAVE_BUF_SIZE;
        }
    }

    while (rem > 0) {
        size_t space = TAMP_SAVE_BUF_SIZE - w->buf_used;
        size_t take = (rem < space) ? rem : space;
        memcpy(w->buf + w->buf_used, cur, take);
        w->buf_used += take;
        cur += take;
        rem -= take;
        if (w->buf_used == TAMP_SAVE_BUF_SIZE) {
            if (tamp_save_flush(w) != 0) return -1;
        }
    }
    return 0;
}

void *tamp_save_open(const char *path, int32_t *out_err) {
    if (out_err) *out_err = 0;
    if (!path || !path[0]) {
        if (out_err) *out_err = EINVAL;
        return NULL;
    }

    TampSaveWriter *w = (TampSaveWriter *)calloc(1, sizeof(TampSaveWriter));
    if (!w) {
        if (out_err) *out_err = ENOMEM;
        return NULL;
    }
    size_t plen = strlen(path);
    w->target_path = (char *)malloc(plen + 1);
    if (!w->target_path) {
        free(w);
        if (out_err) *out_err = ENOMEM;
        return NULL;
    }
    memcpy(w->target_path, path, plen + 1);

    /* Construct same-directory temp filename: "<dir>/.tamp.tmp.<pid>.<seq>" */
    const char *last_slash = strrchr(path, '/');
#if defined(_WIN32)
    const char *last_bs = strrchr(path, '\\');
    if (last_bs && (!last_slash || last_bs > last_slash)) last_slash = last_bs;
#endif
    size_t dir_len = last_slash ? (size_t)(last_slash - path + 1) : 0;
    w->tmp_path = (char *)malloc(dir_len + 64);
    if (!w->tmp_path) {
        free(w->target_path);
        free(w);
        if (out_err) *out_err = ENOMEM;
        return NULL;
    }
    if (dir_len > 0) memcpy(w->tmp_path, path, dir_len);

#if defined(_WIN32)
    DWORD pid = GetCurrentProcessId();
    uint64_t seq = g_tamp_tmp_seq++;
    snprintf(w->tmp_path + dir_len, 64, ".tamp.tmp.%lu.%llu",
             (unsigned long)pid, (unsigned long long)seq);
    int wlen = MultiByteToWideChar(CP_UTF8, 0, w->tmp_path, -1, NULL, 0);
    wchar_t *wtmp = (wchar_t *)malloc((size_t)wlen * sizeof(wchar_t));
    if (!wtmp) {
        free(w->tmp_path); free(w->target_path); free(w);
        if (out_err) *out_err = ENOMEM;
        return NULL;
    }
    MultiByteToWideChar(CP_UTF8, 0, w->tmp_path, -1, wtmp, wlen);
    w->hFile = CreateFileW(wtmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wtmp);
    if (w->hFile == INVALID_HANDLE_VALUE) {
        int32_t e = (int32_t)GetLastError();
        free(w->tmp_path); free(w->target_path); free(w);
        if (out_err) *out_err = e;
        return NULL;
    }
    return (void *)w;
#else
    mode_t mode = 0644;
    struct stat st;
    if (stat(path, &st) == 0) {
        mode = st.st_mode & 0777;
    }
    pid_t pid = getpid();
    int fd = -1;
    for (int attempt = 0; attempt < 32; attempt++) {
        uint64_t seq = g_tamp_tmp_seq++;
        snprintf(w->tmp_path + dir_len, 64, ".tamp.tmp.%ld.%llu",
                 (long)pid, (unsigned long long)seq);
        fd = open(w->tmp_path, O_WRONLY | O_CREAT | O_EXCL, mode);
        if (fd >= 0) break;
        if (errno != EEXIST) break;
    }
    if (fd < 0) {
        int e = errno;
        free(w->tmp_path);
        free(w->target_path);
        free(w);
        if (out_err) *out_err = e;
        return NULL;
    }
    w->fd = fd;
    return (void *)w;
#endif
}

int32_t tamp_save_write_mmap(void *writer, void *mmap_raw, int64_t off, int64_t count) {
    if (!writer || count <= 0) return 0;
    if (!mmap_raw) return -1;
    TampMmap *m = (TampMmap *)mmap_raw;
    if (!m->data || off < 0 || off + count > m->len) return -1;
    return tamp_save_write_bytes_impl((TampSaveWriter *)writer, m->data + off, count);
}

int32_t tamp_save_write_ptr(void *writer, const uint8_t *ptr, int64_t off, int64_t count) {
    if (!writer || count <= 0) return 0;
    if (!ptr || off < 0) return -1;
    return tamp_save_write_bytes_impl((TampSaveWriter *)writer, ptr + off, count);
}

int32_t tamp_save_write_str(void *writer, const char *s, int64_t off, int64_t count) {
    return tamp_save_write_ptr(writer, (const uint8_t *)s, off, count);
}

int32_t tamp_save_commit(void *writer) {
    if (!writer) return -1;
    TampSaveWriter *w = (TampSaveWriter *)writer;
    int32_t rc = tamp_save_flush(w);

#if defined(_WIN32)
    if (rc == 0) {
        if (!FlushFileBuffers(w->hFile)) {
            w->last_err = (int32_t)GetLastError();
            rc = -1;
        }
    }
    CloseHandle(w->hFile);
    w->hFile = INVALID_HANDLE_VALUE;
    if (rc == 0) {
        int wlen1 = MultiByteToWideChar(CP_UTF8, 0, w->tmp_path, -1, NULL, 0);
        int wlen2 = MultiByteToWideChar(CP_UTF8, 0, w->target_path, -1, NULL, 0);
        wchar_t *w1 = (wchar_t *)malloc((size_t)wlen1 * sizeof(wchar_t));
        wchar_t *w2 = (wchar_t *)malloc((size_t)wlen2 * sizeof(wchar_t));
        if (w1 && w2) {
            MultiByteToWideChar(CP_UTF8, 0, w->tmp_path, -1, w1, wlen1);
            MultiByteToWideChar(CP_UTF8, 0, w->target_path, -1, w2, wlen2);
            if (!MoveFileExW(w1, w2, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                DWORD err1 = GetLastError();
                int recovered = 0;
                /* On Windows, MoveFileExW(REPLACE_EXISTING) returns ERROR_ACCESS_DENIED (5)
                 * or ERROR_SHARING_VIOLATION (32) when the target file has an active memory-mapped
                 * view in our process. NTFS permits renaming a mapped file opened with
                 * FILE_SHARE_DELETE, so rename the old target aside, move the new file into
                 * place, and defer deletion of the renamed backing file until unmap / exit. */
                if (err1 == ERROR_ACCESS_DENIED || err1 == ERROR_SHARING_VIOLATION) {
                    const char *ls = strrchr(w->target_path, '/');
                    const char *lbs = strrchr(w->target_path, '\\');
                    if (lbs && (!ls || lbs > ls)) ls = lbs;
                    size_t dlen = ls ? (size_t)(ls - w->target_path + 1) : 0;
                    char *old_u8 = (char *)malloc(dlen + 64);
                    if (old_u8) {
                        if (dlen > 0) memcpy(old_u8, w->target_path, dlen);
                        snprintf(old_u8 + dlen, 64, ".tamp.old.%lu.%llu",
                                 (unsigned long)GetCurrentProcessId(),
                                 (unsigned long long)(g_tamp_tmp_seq++));
                        int wold_len = MultiByteToWideChar(CP_UTF8, 0, old_u8, -1, NULL, 0);
                        wchar_t *w_old = (wold_len > 0) ? (wchar_t *)malloc((size_t)wold_len * sizeof(wchar_t)) : NULL;
                        if (w_old) {
                            MultiByteToWideChar(CP_UTF8, 0, old_u8, -1, w_old, wold_len);
                            if (MoveFileExW(w2, w_old, 0)) {
                                if (MoveFileExW(w1, w2, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                                    recovered = 1;
                                    if (!DeleteFileW(w_old)) {
                                        SetFileAttributesW(w_old, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY);
                                        TampWinDeferredDel *dn = (TampWinDeferredDel *)malloc(sizeof(TampWinDeferredDel));
                                        if (dn) {
                                            dn->path = w_old;
                                            w_old = NULL;
                                            AcquireSRWLockExclusive(&g_win_mmap_lock);
                                            dn->next = g_win_deferred_dels;
                                            g_win_deferred_dels = dn;
                                            ReleaseSRWLockExclusive(&g_win_mmap_lock);
                                        }
                                    }
                                } else {
                                    err1 = GetLastError();
                                    MoveFileExW(w_old, w2, 0);
                                }
                            }
                            free(w_old);
                        }
                        free(old_u8);
                    }
                }
                if (!recovered) {
                    w->last_err = (int32_t)err1;
                    rc = -1;
                    DeleteFileW(w1);
                }
            }
        } else {
            rc = -1;
        }
        free(w1);
        free(w2);
    } else {
        tamp_win_delete_utf8(w->tmp_path);
    }
#else
    if (rc == 0) {
        if (fsync(w->fd) != 0) {
            w->last_err = errno;
            rc = -1;
        }
    }
    if (close(w->fd) != 0 && rc == 0) {
        w->last_err = errno;
        rc = -1;
    }
    w->fd = -1;
    if (rc == 0) {
        if (rename(w->tmp_path, w->target_path) != 0) {
            w->last_err = errno;
            rc = -1;
            unlink(w->tmp_path);
        }
    } else {
        unlink(w->tmp_path);
    }
#endif
    int32_t err = (rc == 0) ? 0 : (w->last_err ? w->last_err : -1);
    free(w->tmp_path);
    free(w->target_path);
    free(w);
    return err;
}

void tamp_save_abort(void *writer) {
    if (!writer) return;
    TampSaveWriter *w = (TampSaveWriter *)writer;
#if defined(_WIN32)
    if (w->hFile && w->hFile != INVALID_HANDLE_VALUE) {
        CloseHandle(w->hFile);
        w->hFile = INVALID_HANDLE_VALUE;
    }
    if (w->tmp_path) tamp_win_delete_utf8(w->tmp_path);
#else
    if (w->fd >= 0) {
        close(w->fd);
        w->fd = -1;
    }
    if (w->tmp_path) unlink(w->tmp_path);
#endif
    free(w->tmp_path);
    free(w->target_path);
    free(w);
}

/* ============================================================================
 * 4. Process Memory Footprint Probe (for Benchmark Peak-RAM Verification)
 * ============================================================================ */

int64_t tamp_rss_bytes(void) {
#if defined(__APPLE__)
    task_vm_info_data_t vm_info;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&vm_info, &count) == KERN_SUCCESS) {
        return (int64_t)vm_info.phys_footprint;
    }
    mach_task_basic_info_data_t basic;
    mach_msg_type_number_t bcount = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&basic, &bcount) == KERN_SUCCESS) {
        return (int64_t)basic.resident_size;
    }
    return 0;
#elif defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc;
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return (int64_t)pmc.WorkingSetSize;
    }
    return 0;
#else
    FILE *f = fopen("/proc/self/statm", "r");
    if (!f) return 0;
    long size_pages = 0, rss_pages = 0;
    int ok = fscanf(f, "%ld %ld", &size_pages, &rss_pages);
    fclose(f);
    if (ok == 2) {
        long ps = sysconf(_SC_PAGESIZE);
        return (int64_t)rss_pages * (int64_t)(ps > 0 ? ps : 4096);
    }
    return 0;
#endif
}
