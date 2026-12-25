/* strsafe.h subset for the Windows CE port of cmd (the w32api one is
   incomplete).  Truncating functions return STRSAFE_E_INSUFFICIENT_BUFFER. */
#ifndef CECMD_STRSAFE_H
#define CECMD_STRSAFE_H
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#ifndef S_OK
#define S_OK ((HRESULT)0)
#endif
#define STRSAFE_E_INSUFFICIENT_BUFFER ((HRESULT)0x8007007AL)
#define STRSAFE_E_INVALID_PARAMETER ((HRESULT)0x80070057L)
#define STRSAFE_IGNORE_NULLS 0x00000100
#define STRSAFE_FILL_BEHIND_NULL 0x00000200
#define STRSAFE_FILL_ON_FAILURE 0x00000400
#define STRSAFE_NULL_ON_FAILURE 0x00000800
#define STRSAFE_NO_TRUNCATION 0x00001000
typedef char *STRSAFE_LPSTR;
typedef const char *STRSAFE_LPCSTR;
typedef wchar_t *STRSAFE_LPWSTR;
typedef const wchar_t *STRSAFE_LPCWSTR;

static inline HRESULT StringCchCopyW(LPWSTR d, size_t n, LPCWSTR s)
{
    size_t i;
    if (n == 0) return STRSAFE_E_INVALID_PARAMETER;
    for (i = 0; i + 1 < n && s[i]; i++) d[i] = s[i];
    d[i] = 0;
    return s[i] ? STRSAFE_E_INSUFFICIENT_BUFFER : S_OK;
}
static inline HRESULT StringCchCopyA(LPSTR d, size_t n, LPCSTR s)
{
    size_t i;
    if (n == 0) return STRSAFE_E_INVALID_PARAMETER;
    for (i = 0; i + 1 < n && s[i]; i++) d[i] = s[i];
    d[i] = 0;
    return s[i] ? STRSAFE_E_INSUFFICIENT_BUFFER : S_OK;
}
static inline HRESULT StringCchCopyNW(LPWSTR d, size_t n, LPCWSTR s, size_t m)
{
    size_t i;
    if (n == 0) return STRSAFE_E_INVALID_PARAMETER;
    for (i = 0; i + 1 < n && i < m && s[i]; i++) d[i] = s[i];
    d[i] = 0;
    return (i < m && s[i]) ? STRSAFE_E_INSUFFICIENT_BUFFER : S_OK;
}
static inline HRESULT StringCchCatW(LPWSTR d, size_t n, LPCWSTR s)
{
    size_t l = 0;
    while (l < n && d[l])
        l++;
    if (l >= n) return STRSAFE_E_INVALID_PARAMETER;
    return StringCchCopyW(d + l, n - l, s);
}
static inline HRESULT StringCchCatA(LPSTR d, size_t n, LPCSTR s)
{
    size_t l = 0;
    while (l < n && d[l])
        l++;
    if (l >= n) return STRSAFE_E_INVALID_PARAMETER;
    return StringCchCopyA(d + l, n - l, s);
}
static inline HRESULT StringCchLengthW(LPCWSTR s, size_t max, size_t *len)
{
    size_t l = 0;
    while (l < max && s[l])
        l++;
    if (len) *len = l;
    return l < max ? S_OK : STRSAFE_E_INVALID_PARAMETER;
}
static inline HRESULT StringCchVPrintfExW(LPWSTR d, size_t n, LPWSTR *end,
                                          size_t *rem, DWORD flags,
                                          LPCWSTR fmt, va_list ap)
{
    int r;
    (void)flags;
    if (n == 0) return STRSAFE_E_INVALID_PARAMETER;
    r = _vsnwprintf(d, n, fmt, ap);
    if (r < 0 || (size_t)r >= n) {
        d[n - 1] = 0;
        if (end) *end = d + n - 1;
        if (rem) *rem = 1;
        return STRSAFE_E_INSUFFICIENT_BUFFER;
    }
    if (end) *end = d + r;
    if (rem) *rem = n - r;
    return S_OK;
}
static inline HRESULT StringCchVPrintfW(LPWSTR d, size_t n, LPCWSTR fmt, va_list ap)
{
    return StringCchVPrintfExW(d, n, NULL, NULL, 0, fmt, ap);
}
static inline HRESULT StringCchVPrintfA(LPSTR d, size_t n, LPCSTR fmt, va_list ap)
{
    int r;
    if (n == 0) return STRSAFE_E_INVALID_PARAMETER;
    r = _vsnprintf(d, n, fmt, ap);
    if (r < 0 || (size_t)r >= n) {
        d[n - 1] = 0;
        return STRSAFE_E_INSUFFICIENT_BUFFER;
    }
    return S_OK;
}
static inline HRESULT StringCchPrintfW(LPWSTR d, size_t n, LPCWSTR fmt, ...)
{
    HRESULT h;
    va_list ap;
    va_start(ap, fmt);
    h = StringCchVPrintfW(d, n, fmt, ap);
    va_end(ap);
    return h;
}
static inline HRESULT StringCchPrintfA(LPSTR d, size_t n, LPCSTR fmt, ...)
{
    HRESULT h;
    va_list ap;
    va_start(ap, fmt);
    h = StringCchVPrintfA(d, n, fmt, ap);
    va_end(ap);
    return h;
}
static inline HRESULT StringCchPrintfExW(LPWSTR d, size_t n, LPWSTR *end,
                                         size_t *rem, DWORD flags, LPCWSTR fmt, ...)
{
    HRESULT h;
    va_list ap;
    va_start(ap, fmt);
    h = StringCchVPrintfExW(d, n, end, rem, flags, fmt, ap);
    va_end(ap);
    return h;
}
#define StringCbCopyW(d, cb, s) StringCchCopyW(d, (cb) / sizeof(WCHAR), s)
#define StringCbCatW(d, cb, s) StringCchCatW(d, (cb) / sizeof(WCHAR), s)
#define StringCbPrintfW(d, cb, ...) StringCchPrintfW(d, (cb) / sizeof(WCHAR), __VA_ARGS__)

#ifdef UNICODE
#define StringCchCopy StringCchCopyW
#define StringCchCopyN StringCchCopyNW
#define StringCchCat StringCchCatW
#define StringCchLength StringCchLengthW
#define StringCchPrintf StringCchPrintfW
#define StringCchPrintfEx StringCchPrintfExW
#define StringCchVPrintf StringCchVPrintfW
#define StringCchVPrintfEx StringCchVPrintfExW
#define StringCbCopy StringCbCopyW
#define StringCbCat StringCbCatW
#define StringCbPrintf StringCbPrintfW
#endif
#endif
