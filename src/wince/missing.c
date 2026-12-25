/* missing.c -- Win32 functions cmd uses that Windows CE lacks.

   The current directory and the environment are those emulated by the
   mingw32ce runtime (GetCurrentDirectoryW, GetEnvironmentVariableW, ...).

   Copyright (C) 2026 cecmd authors
   SPDX-License-Identifier: GPL-2.0-or-later */

#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include "cecon.h"

#define PATH_BUF (MAX_PATH * 2)

extern char **environ;

static BOOL is_sep(WCHAR c)
{
    return c == L'\\' || c == L'/';
}

/* Absolute, normalized path: '/' becomes '\', "." and ".." are resolved,
   relative paths are taken from the current directory.  "X:" drive
   prefixes (Windows CE has no drives) are dropped. */
DWORD WINAPI GetFullPathNameW(LPCWSTR path, DWORD size, LPWSTR buf, LPWSTR *file)
{
    WCHAR tmp[MAX_PATH * 2], out[MAX_PATH * 2];
    const WCHAR *s;
    WCHAR *d;
    size_t n = 0, len;

    if (!path || !*path) {
        SetLastError(ERROR_INVALID_NAME);
        return 0;
    }
    if (((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z'))
        && path[1] == L':')
        path += 2;
    if (!is_sep(path[0])) {
        n = GetCurrentDirectoryW(MAX_PATH, tmp);
        if (n == 0 || n >= MAX_PATH) {
            tmp[0] = L'\\';
            n = 1;
        }
        if (!is_sep(tmp[n - 1]))
            tmp[n++] = L'\\';
    }
    if (n + wcslen(path) + 1 > sizeof tmp / sizeof *tmp) {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return 0;
    }
    wcscpy(tmp + n, path);

    d = out;
    *d++ = L'\\';
    for (s = tmp; *s; ) {
        const WCHAR *e;
        while (is_sep(*s))
            s++;
        if (!*s)
            break;
        for (e = s; *e && !is_sep(*e); e++)
            ;
        len = e - s;
        if (len == 1 && s[0] == L'.') {
            /* nothing */
        } else if (len == 2 && s[0] == L'.' && s[1] == L'.') {
            if (d > out + 1) {
                d--;
                while (d > out + 1 && d[-1] != L'\\')
                    d--;
            }
        } else {
            if (d > out + 1 && d[-1] != L'\\')
                *d++ = L'\\';
            memcpy(d, s, len * sizeof(WCHAR));
            d += len;
            if (*e)
                *d++ = L'\\';
        }
        s = e;
    }
    /* Keep a trailing separator only if the input had one. */
    len = wcslen(path);
    if (d > out + 1 && d[-1] == L'\\' && !is_sep(path[len - 1]))
        d--;
    *d = 0;

    len = d - out;
    if (len + 1 > size)
        return (DWORD)(len + 1);
    memcpy(buf, out, (len + 1) * sizeof(WCHAR));
    if (file) {
        WCHAR *p = wcsrchr(buf, L'\\');
        *file = (p && p[1]) ? p + 1 : NULL;
    }
    return (DWORD)len;
}

LPWCH WINAPI GetEnvironmentStringsW(VOID)
{
    size_t total = 1;
    char **e;
    WCHAR *block, *p;
    for (e = environ; e && *e; e++)
        total += MultiByteToWideChar(CP_ACP, 0, *e, -1, NULL, 0);
    block = malloc(total * sizeof(WCHAR));
    if (!block)
        return NULL;
    p = block;
    for (e = environ; e && *e; e++)
        p += MultiByteToWideChar(CP_ACP, 0, *e, -1, p, (int)(block + total - p));
    *p = 0;
    return block;
}

BOOL WINAPI FreeEnvironmentStringsW(LPWCH block)
{
    free(block);
    return TRUE;
}

DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR src, LPWSTR dst, DWORD size)
{
    DWORD n = 0;
    WCHAR name[256], value[1024];
    while (*src) {
        const WCHAR *end;
        DWORD k = 0, i;
        if (*src == L'%' && (end = wcschr(src + 1, L'%')) != NULL
            && end > src + 1 && (size_t)(end - src - 1) < 256) {
            memcpy(name, src + 1, (end - src - 1) * sizeof(WCHAR));
            name[end - src - 1] = 0;
            k = GetEnvironmentVariableW(name, value, 1024);
            if (k > 0 && k < 1024) {
                for (i = 0; i < k; i++, n++)
                    if (n < size)
                        dst[n] = value[i];
                src = end + 1;
                continue;
            }
        }
        if (n < size)
            dst[n] = *src;
        n++;
        src++;
    }
    if (n < size)
        dst[n] = 0;
    else if (size)
        dst[size - 1] = 0;
    return n + 1;
}

static BOOL file_exists(LPCWSTR p)
{
    DWORD a = GetFileAttributesW(p);
    return a != 0xFFFFFFFF && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static DWORD try_dir(LPCWSTR dir, size_t dlen, LPCWSTR file, LPCWSTR ext,
                     DWORD size, LPWSTR buf, LPWSTR *part)
{
    WCHAR cand[MAX_PATH * 2];
    size_t n = 0;
    if (dlen) {
        if (dlen >= MAX_PATH)
            return 0;
        memcpy(cand, dir, dlen * sizeof(WCHAR));
        n = dlen;
        if (!is_sep(cand[n - 1]))
            cand[n++] = L'\\';
    }
    if (n + wcslen(file) + (ext ? wcslen(ext) : 0) + 1 > MAX_PATH * 2)
        return 0;
    wcscpy(cand + n, file);
    if (ext && !wcschr(file, L'.'))
        wcscat(cand, ext);
    if (!file_exists(cand))
        return 0;
    return GetFullPathNameW(cand, size, buf, part);
}

DWORD WINAPI SearchPathW(LPCWSTR path, LPCWSTR file, LPCWSTR ext, DWORD size,
                         LPWSTR buf, LPWSTR *part)
{
    WCHAR env[2048];
    const WCHAR *p;
    DWORD r;

    if (is_sep(file[0]) || (file[0] && file[1] == L':')) {
        r = try_dir(NULL, 0, file, ext, size, buf, part);
        if (!r)
            SetLastError(ERROR_FILE_NOT_FOUND);
        return r;
    }
    if (!path) {
        WCHAR cwd[MAX_PATH];
        DWORD n = GetCurrentDirectoryW(MAX_PATH, cwd);
        if (n && n < MAX_PATH && (r = try_dir(cwd, n, file, ext, size, buf, part)))
            return r;
        n = GetEnvironmentVariableW(L"PATH", env, 2048);
        if (n == 0 || n >= 2048)
            env[0] = 0;
        path = env;
    }
    for (p = path; *p; ) {
        const WCHAR *e = wcschr(p, L';');
        size_t l = e ? (size_t)(e - p) : wcslen(p);
        if (l && (r = try_dir(p, l, file, ext, size, buf, part)))
            return r;
        p += l;
        if (*p)
            p++;
    }
    SetLastError(ERROR_FILE_NOT_FOUND);
    return 0;
}

static DWORD copy_path(LPCWSTR src, LPWSTR dst, DWORD size)
{
    DWORD n = (DWORD)wcslen(src);
    if (n + 1 > size)
        return n + 1;
    if (dst != src)
        memmove(dst, src, (n + 1) * sizeof(WCHAR));
    return n;
}

DWORD WINAPI GetShortPathNameW(LPCWSTR src, LPWSTR dst, DWORD size)
{
    return copy_path(src, dst, size);
}

DWORD WINAPI GetLongPathNameW(LPCWSTR src, LPWSTR dst, DWORD size)
{
    return copy_path(src, dst, size);
}

UINT WINAPI GetSystemDirectoryW(LPWSTR buf, UINT size)
{
    return copy_path(L"\\Windows", buf, size);
}

UINT WINAPI GetWindowsDirectoryW(LPWSTR buf, UINT size)
{
    return copy_path(L"\\Windows", buf, size);
}

VOID WINAPI SetFileApisToOEM(VOID)
{
}

BOOL WINAPI MoveFileExW(LPCWSTR from, LPCWSTR to, DWORD flags)
{
    WCHAR b1[PATH_BUF], b2[PATH_BUF];
    from = cecmd_resolve(from, b1);
    if (to)
        to = cecmd_resolve(to, b2);
    if (to == NULL)
        return DeleteFileW(from);
    if ((flags & MOVEFILE_REPLACE_EXISTING) && file_exists(to)
        && _wcsicmp(from, to) != 0)
        DeleteFileW(to);
    if (MoveFileW(from, to))
        return TRUE;
    if ((flags & MOVEFILE_COPY_ALLOWED) && CopyFileW(from, to, FALSE))
        return DeleteFileW(from);
    return FALSE;
}

int cecmd_vswprintf(wchar_t *buf, const wchar_t *fmt, va_list ap)
{
    return _vsnwprintf(buf, 0x7FFFFFFF / sizeof(wchar_t), fmt, ap);
}

int _wchdir(const wchar_t *dir)
{
    WCHAR full[MAX_PATH];
    DWORD a;
    if (!GetFullPathNameW(dir, MAX_PATH, full, NULL))
        return -1;
    a = GetFileAttributesW(full);
    if (a == 0xFFFFFFFF || !(a & FILE_ATTRIBUTE_DIRECTORY) || !SetCurrentDirectoryW(full))
        return -1;
    return 0;
}

/* Windows CE has no drives: every drive has the current directory. */
wchar_t *_wgetdcwd(int drive, wchar_t *buf, int n)
{
    DWORD k;
    (void)drive;
    k = GetCurrentDirectoryW((DWORD)n, buf);
    return (k == 0 || k >= (DWORD)n) ? NULL : buf;
}

int _getdrive(void)
{
    return 0;
}

/* Mounted volumes (storage cards) are folders in the root marked with
   FILE_ATTRIBUTE_TEMPORARY. */
static size_t volume_prefix(LPCWSTR full)
{
    WCHAR dir[MAX_PATH];
    const WCHAR *e;
    DWORD a;
    size_t n;
    if (!is_sep(full[0]) || !full[1])
        return 1;
    e = full + 1;
    while (*e && !is_sep(*e))
        e++;
    n = e - full;
    if (n >= MAX_PATH)
        return 1;
    memcpy(dir, full, n * sizeof(WCHAR));
    dir[n] = 0;
    a = GetFileAttributesW(dir);
    if (a != 0xFFFFFFFF && (a & FILE_ATTRIBUTE_DIRECTORY) && (a & FILE_ATTRIBUTE_TEMPORARY))
        return n + 1;
    return 1;
}

BOOL WINAPI GetVolumePathNameW(LPCWSTR path, LPWSTR buf, DWORD size)
{
    WCHAR full[MAX_PATH];
    size_t n;
    if (!GetFullPathNameW(path, MAX_PATH, full, NULL))
        return FALSE;
    n = volume_prefix(full);
    if (n + 1 > size) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    memcpy(buf, full, (n - 1) * sizeof(WCHAR));
    buf[n - 1] = L'\\';
    buf[n] = 0;
    return TRUE;
}

BOOL WINAPI GetVolumeInformationW(LPCWSTR root, LPWSTR name, DWORD name_size,
                                  LPDWORD serial, LPDWORD max_len,
                                  LPDWORD flags, LPWSTR fs, DWORD fs_size)
{
    WCHAR full[MAX_PATH];
    size_t n;
    if (!GetFullPathNameW(root ? root : L"\\", MAX_PATH, full, NULL))
        return FALSE;
    n = volume_prefix(full);
    if (name && name_size) {
        size_t l = n > 1 ? n - 2 : 0;
        if (l >= name_size)
            l = name_size - 1;
        memcpy(name, full + 1, l * sizeof(WCHAR));
        name[l] = 0;
    }
    if (serial)
        *serial = 0;
    if (max_len)
        *max_len = MAX_PATH;
    if (flags)
        *flags = FS_CASE_IS_PRESERVED | FS_UNICODE_STORED_ON_DISK;
    if (fs && fs_size) {
        wcsncpy(fs, L"CEFS", fs_size - 1);
        fs[fs_size - 1] = 0;
    }
    return TRUE;
}

BOOL WINAPI GetDiskFreeSpaceW(LPCWSTR root, LPDWORD spc, LPDWORD bps,
                              LPDWORD free_clusters, LPDWORD total_clusters)
{
    ULARGE_INTEGER avail, total, freeb;
    const DWORD cluster = 4096;
    WCHAR buf[PATH_BUF];
    if (!GetDiskFreeSpaceExW(cecmd_resolve(root, buf), &avail, &total, &freeb))
        return FALSE;
    if (spc)
        *spc = 8;
    if (bps)
        *bps = 512;
    if (free_clusters)
        *free_clusters = (DWORD)(avail.QuadPart / cluster);
    if (total_clusters)
        *total_clusters = (DWORD)(total.QuadPart / cluster);
    return TRUE;
}

BOOL WINAPI CopyFileExW(LPCWSTR from, LPCWSTR to, LPPROGRESS_ROUTINE progress,
                        LPVOID data, LPBOOL cancel, DWORD flags)
{
    WCHAR b1[PATH_BUF], b2[PATH_BUF];
    (void)progress; (void)data; (void)cancel;
    return CopyFileW(cecmd_resolve(from, b1), cecmd_resolve(to, b2),
                     (flags & COPY_FILE_FAIL_IF_EXISTS) != 0);
}

BOOL WINAPI SetProcessAffinityMask(HANDLE p, DWORD_PTR mask)
{
    (void)p; (void)mask;
    return TRUE;
}

BOOL WINAPI GetNumaHighestNodeNumber(PULONG node)
{
    *node = 0;
    return TRUE;
}

HRSRC WINAPI FindResourceExW(HMODULE mod, LPCWSTR type, LPCWSTR name, WORD lang)
{
    (void)lang;
    return FindResourceW(mod, name, type);
}
