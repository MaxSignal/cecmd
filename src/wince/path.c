/* path.c -- relative paths for the Win32 file functions on Windows CE.

   Windows CE has no current directory: the file functions take every
   path from the root.  The mingw32ce runtime emulates one (and its C
   library functions use it); these wrappers make the Win32 file functions
   cmd calls resolve relative paths against it too.  They also give the
   device names NUL and CON their DOS meaning.

   Copyright (C) 2026 cecmd authors
   SPDX-License-Identifier: GPL-2.0-or-later */

#include <windows.h>
#include <string.h>
#include <stdlib.h>
#include <wctype.h>
#include "cecon.h"

#define PATH_BUF (MAX_PATH * 2)

static BOOL is_name(LPCWSTR p, LPCWSTR name)
{
    size_t n = wcslen(name);
    return _wcsnicmp(p, name, n) == 0 && (p[n] == 0 || (p[n] == L':' && p[n + 1] == 0));
}

/* "COM1:", "DSK2:", ...: Windows CE device names. */
static BOOL is_device(LPCWSTR p)
{
    size_t n = wcslen(p);
    return n >= 4 && n <= 6 && p[n - 1] == L':' && iswdigit(p[n - 2]) && iswalpha(p[0]);
}

/* PATH made absolute against the emulated current directory. */
static LPCWSTR resolve(LPCWSTR path, WCHAR *buf)
{
    if (!path || !*path || path[0] == L'\\' || path[0] == L'/' || is_device(path))
        return path;
    if (GetFullPathNameW(path, PATH_BUF, buf, NULL) - 1 >= PATH_BUF - 1)
        return path;
    return buf;
}

/* The paths of the files opened here, so that a redirected standard
   input can be passed to programs (exec.c). */
#define MAX_OPEN 32
static struct { HANDLE h; WCHAR *path; } open_files[MAX_OPEN];

LPCWSTR cecmd_handle_path(HANDLE h)
{
    int i;
    for (i = 0; i < MAX_OPEN; i++)
        if (open_files[i].h == h)
            return open_files[i].path;
    return NULL;
}

void cecmd_forget_handle(HANDLE h)
{
    int i;
    for (i = 0; i < MAX_OPEN; i++)
        if (open_files[i].h == h) {
            free(open_files[i].path);
            open_files[i].h = NULL;
            open_files[i].path = NULL;
        }
}

HANDLE WINAPI cecmd_CreateFileW(LPCWSTR name, DWORD access, DWORD share,
                                LPSECURITY_ATTRIBUTES sa, DWORD disposition,
                                DWORD flags, HANDLE templ)
{
    WCHAR buf[PATH_BUF];
    LPCWSTR path;
    HANDLE h;
    int i;
    if (name && is_name(name, L"NUL"))
        return CECON_NUL;
    if (name && (is_name(name, L"CON") || is_name(name, L"CONOUT$")))
        return (access & GENERIC_WRITE) ? CECON_OUTPUT : CECON_INPUT;
    if (name && is_name(name, L"CONIN$"))
        return CECON_INPUT;
    path = resolve(name, buf);
    h = CreateFileW(path, access, share, sa, disposition, flags, templ);
    if (h != INVALID_HANDLE_VALUE && path && !is_device(path)) {
        cecmd_forget_handle(h);
        for (i = 0; i < MAX_OPEN; i++)
            if (open_files[i].h == NULL) {
                open_files[i].path = _wcsdup(path);
                if (open_files[i].path)
                    open_files[i].h = h;
                break;
            }
    }
    return h;
}

DWORD WINAPI cecmd_GetFileAttributesW(LPCWSTR name)
{
    WCHAR buf[PATH_BUF];
    return GetFileAttributesW(resolve(name, buf));
}

BOOL WINAPI cecmd_GetFileAttributesExW(LPCWSTR name, GET_FILEEX_INFO_LEVELS level,
                                       LPVOID info)
{
    WCHAR buf[PATH_BUF];
    return GetFileAttributesExW(resolve(name, buf), level, info);
}

BOOL WINAPI cecmd_SetFileAttributesW(LPCWSTR name, DWORD attr)
{
    WCHAR buf[PATH_BUF];
    return SetFileAttributesW(resolve(name, buf), attr);
}

HANDLE WINAPI cecmd_FindFirstFileW(LPCWSTR name, LPWIN32_FIND_DATAW data)
{
    WCHAR buf[PATH_BUF];
    return FindFirstFileW(resolve(name, buf), data);
}

BOOL WINAPI cecmd_DeleteFileW(LPCWSTR name)
{
    WCHAR buf[PATH_BUF];
    return DeleteFileW(resolve(name, buf));
}

BOOL WINAPI cecmd_MoveFileW(LPCWSTR from, LPCWSTR to)
{
    WCHAR b1[PATH_BUF], b2[PATH_BUF];
    return MoveFileW(resolve(from, b1), resolve(to, b2));
}

BOOL WINAPI cecmd_CopyFileW(LPCWSTR from, LPCWSTR to, BOOL fail)
{
    WCHAR b1[PATH_BUF], b2[PATH_BUF];
    return CopyFileW(resolve(from, b1), resolve(to, b2), fail);
}

BOOL WINAPI cecmd_CreateDirectoryW(LPCWSTR name, LPSECURITY_ATTRIBUTES sa)
{
    WCHAR buf[PATH_BUF];
    return CreateDirectoryW(resolve(name, buf), sa);
}

BOOL WINAPI cecmd_RemoveDirectoryW(LPCWSTR name)
{
    WCHAR buf[PATH_BUF];
    return RemoveDirectoryW(resolve(name, buf));
}

BOOL WINAPI cecmd_SetCurrentDirectoryW(LPCWSTR name)
{
    WCHAR buf[PATH_BUF];
    if (GetFullPathNameW(name, PATH_BUF, buf, NULL) - 1 >= PATH_BUF - 1)
        return FALSE;
    return SetCurrentDirectoryW(buf);
}

BOOL WINAPI cecmd_GetDiskFreeSpaceExW(LPCWSTR name, PULARGE_INTEGER avail,
                                      PULARGE_INTEGER total, PULARGE_INTEGER freeb)
{
    WCHAR buf[PATH_BUF];
    return GetDiskFreeSpaceExW(resolve(name, buf), avail, total, freeb);
}

DWORD WINAPI cecmd_SetFilePointer(HANDLE h, LONG dist, PLONG high, DWORD method)
{
    if (h == CECON_INPUT || h == CECON_OUTPUT || h == CECON_NUL) {
        if (high)
            *high = 0;
        return 0;
    }
    return SetFilePointer(h, dist, high, method);
}

DWORD WINAPI cecmd_GetFileSize(HANDLE h, LPDWORD high)
{
    if (h == CECON_INPUT || h == CECON_OUTPUT || h == CECON_NUL) {
        if (high)
            *high = 0;
        return 0;
    }
    return GetFileSize(h, high);
}

/* For missing.c. */
LPCWSTR cecmd_resolve(LPCWSTR path, WCHAR *buf)
{
    return resolve(path, buf);
}
