/* cecompat.h -- force-included in every source file of the Windows CE port
   of cmd (cecmd).

   Windows CE has no console.  The console API, the standard handles and the
   file functions that may get one of the console handles are implemented
   in src/wince/console.c under cecon_* names; the macros below make cmd and
   conutils call those.  They come before <windows.h>, so the w32api
   prototypes declare the cecon_* functions. */
#ifndef CECMD_CECOMPAT_H
#define CECMD_CECOMPAT_H

#ifndef CECON_NO_REMAP
#define GetStdHandle cecon_GetStdHandle
#define SetStdHandle cecon_SetStdHandle
#define GetFileType cecon_GetFileType
#define ReadFile cecon_ReadFile
#define WriteFile cecon_WriteFile
#define CloseHandle cecon_CloseHandle
#define DuplicateHandle cecon_DuplicateHandle
#define WaitForSingleObject cecon_WaitForSingleObject
#define FlushFileBuffers cecon_FlushFileBuffers
#define WriteConsoleA cecon_WriteConsoleA
#define WriteConsoleW cecon_WriteConsoleW
#define ReadConsoleA cecon_ReadConsoleA
#define ReadConsoleW cecon_ReadConsoleW
#define ReadConsoleInputA cecon_ReadConsoleInputA
#define ReadConsoleInputW cecon_ReadConsoleInputW
#define PeekConsoleInputA cecon_PeekConsoleInputA
#define PeekConsoleInputW cecon_PeekConsoleInputW
#define WriteConsoleInputA cecon_WriteConsoleInputA
#define WriteConsoleInputW cecon_WriteConsoleInputW
#define GetNumberOfConsoleInputEvents cecon_GetNumberOfConsoleInputEvents
#define FlushConsoleInputBuffer cecon_FlushConsoleInputBuffer
#define GetConsoleMode cecon_GetConsoleMode
#define SetConsoleMode cecon_SetConsoleMode
#define GetConsoleScreenBufferInfo cecon_GetConsoleScreenBufferInfo
#define SetConsoleCursorPosition cecon_SetConsoleCursorPosition
#define GetConsoleCursorInfo cecon_GetConsoleCursorInfo
#define SetConsoleCursorInfo cecon_SetConsoleCursorInfo
#define FillConsoleOutputCharacterA cecon_FillConsoleOutputCharacterA
#define FillConsoleOutputCharacterW cecon_FillConsoleOutputCharacterW
#define FillConsoleOutputAttribute cecon_FillConsoleOutputAttribute
#define WriteConsoleOutputCharacterA cecon_WriteConsoleOutputCharacterA
#define WriteConsoleOutputCharacterW cecon_WriteConsoleOutputCharacterW
#define SetConsoleTextAttribute cecon_SetConsoleTextAttribute
#define GetConsoleTitleA cecon_GetConsoleTitleA
#define GetConsoleTitleW cecon_GetConsoleTitleW
#define SetConsoleTitleA cecon_SetConsoleTitleA
#define SetConsoleTitleW cecon_SetConsoleTitleW
#define GetConsoleCP cecon_GetConsoleCP
#define GetConsoleOutputCP cecon_GetConsoleOutputCP
#define SetConsoleCP cecon_SetConsoleCP
#define SetConsoleOutputCP cecon_SetConsoleOutputCP
#define SetConsoleCtrlHandler cecon_SetConsoleCtrlHandler
#define GenerateConsoleCtrlEvent cecon_GenerateConsoleCtrlEvent
#define GetConsoleWindow cecon_GetConsoleWindow
#define AllocConsole cecon_AllocConsole
#define FreeConsole cecon_FreeConsole
#define AddConsoleAliasW cecon_AddConsoleAliasW
#define GetConsoleAliasW cecon_GetConsoleAliasW
#define GetConsoleAliasesLengthW cecon_GetConsoleAliasesLengthW
#define GetConsoleAliasesW cecon_GetConsoleAliasesW
#define Beep cecon_Beep
/* Relative paths and device names (src/wince/path.c). */
#define CreateFileW cecmd_CreateFileW
#define GetFileAttributesW cecmd_GetFileAttributesW
#define GetFileAttributesExW cecmd_GetFileAttributesExW
#define SetFileAttributesW cecmd_SetFileAttributesW
#define FindFirstFileW cecmd_FindFirstFileW
#define DeleteFileW cecmd_DeleteFileW
#define MoveFileW cecmd_MoveFileW
#define CopyFileW cecmd_CopyFileW
#define CreateDirectoryW cecmd_CreateDirectoryW
#define RemoveDirectoryW cecmd_RemoveDirectoryW
#define SetCurrentDirectoryW cecmd_SetCurrentDirectoryW
#define GetDiskFreeSpaceExW cecmd_GetDiskFreeSpaceExW
#define SetFilePointer cecmd_SetFilePointer
#define GetFileSize cecmd_GetFileSize
#endif /* CECON_NO_REMAP */

#include <stdarg.h>
#include <errno.h>
#include <limits.h>
#include <windows.h>
#include <wincon.h>

/* Types the CE w32api lacks. */
typedef const TCHAR *PCTCH, *LPCTCH;
typedef const TCHAR *PCTSTR;
typedef const WCHAR *PCWCH, *LPCWCH;
typedef const CHAR *PCCH, *LPCCH;

/* Console functions wincon.h does not declare. */
HWND WINAPI GetConsoleWindow(VOID);
BOOL WINAPI AddConsoleAliasW(LPWSTR, LPWSTR, LPWSTR);
DWORD WINAPI GetConsoleAliasW(LPWSTR, LPWSTR, DWORD, LPWSTR);
DWORD WINAPI GetConsoleAliasesLengthW(LPWSTR);
DWORD WINAPI GetConsoleAliasesW(LPWSTR, DWORD, LPWSTR);
BOOL WINAPI Beep(DWORD, DWORD);
#define AddConsoleAlias AddConsoleAliasW
#define GetConsoleAlias GetConsoleAliasW
#define GetConsoleAliasesLength GetConsoleAliasesLengthW
#define GetConsoleAliases GetConsoleAliasesW

/* Win32 functions Windows CE lacks (src/wince/missing.c). */
DWORD WINAPI GetFullPathNameW(LPCWSTR, DWORD, LPWSTR, LPWSTR *);
LPWCH WINAPI GetEnvironmentStringsW(VOID);
BOOL WINAPI FreeEnvironmentStringsW(LPWCH);
DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR, LPWSTR, DWORD);
DWORD WINAPI SearchPathW(LPCWSTR, LPCWSTR, LPCWSTR, DWORD, LPWSTR, LPWSTR *);
DWORD WINAPI GetShortPathNameW(LPCWSTR, LPWSTR, DWORD);
DWORD WINAPI GetLongPathNameW(LPCWSTR, LPWSTR, DWORD);
UINT WINAPI GetSystemDirectoryW(LPWSTR, UINT);
UINT WINAPI GetWindowsDirectoryW(LPWSTR, UINT);
VOID WINAPI SetFileApisToOEM(VOID);
BOOL WINAPI MoveFileExW(LPCWSTR, LPCWSTR, DWORD);
#define GetFullPathName GetFullPathNameW
#define GetEnvironmentStrings GetEnvironmentStringsW
#define FreeEnvironmentStrings FreeEnvironmentStringsW
#define ExpandEnvironmentStrings ExpandEnvironmentStringsW
#define SearchPath SearchPathW
#define GetShortPathName GetShortPathNameW
#define GetLongPathName GetLongPathNameW
#define GetSystemDirectory GetSystemDirectoryW
#define GetWindowsDirectory GetWindowsDirectoryW
#define MoveFileEx MoveFileExW

/* Process creation flags Windows CE ignores. */
#ifndef CREATE_UNICODE_ENVIRONMENT
#define CREATE_UNICODE_ENVIRONMENT 0
#endif
#ifndef CREATE_NEW_PROCESS_GROUP
#define CREATE_NEW_PROCESS_GROUP 0
#endif
#ifndef COPY_FILE_ALLOW_DECRYPTED_DESTINATION
#define COPY_FILE_ALLOW_DECRYPTED_DESTINATION 0
#endif

/* Not a Windows 8 API set. */
#define NTDDI_WIN8 0x06020000
#define NTDDI_VERSION 0x05010000

/* GetProcAddress takes a char * function name, as on desktop Windows. */
#undef GetProcAddress
#define GetProcAddress GetProcAddressA

/* No 8.3 names and no alternate data streams on Windows CE. */
#define cAlternateFileName cFileName
typedef enum _STREAM_INFO_LEVELS {
    FindStreamInfoStandard,
    FindStreamInfoMaxInfoLevel
} STREAM_INFO_LEVELS;
typedef struct _WIN32_FIND_STREAM_DATA {
    LARGE_INTEGER StreamSize;
    WCHAR cStreamName[MAX_PATH + 36];
} WIN32_FIND_STREAM_DATA, *PWIN32_FIND_STREAM_DATA;

/* GlobalMemoryStatusEx (libmingwex). */
typedef struct _MEMORYSTATUSEX {
    DWORD dwLength;
    DWORD dwMemoryLoad;
    DWORDLONG ullTotalPhys;
    DWORDLONG ullAvailPhys;
    DWORDLONG ullTotalPageFile;
    DWORDLONG ullAvailPageFile;
    DWORDLONG ullTotalVirtual;
    DWORDLONG ullAvailVirtual;
    DWORDLONG ullAvailExtendedVirtual;
} MEMORYSTATUSEX, *LPMEMORYSTATUSEX;
BOOL WINAPI GlobalMemoryStatusEx(LPMEMORYSTATUSEX);

/* cmd's main is called by the terminal window (src/wince/window.c); the
   CE tchar.h has no Unicode _tmain. */
#define _tmain cecmd_main

/* CRT functions and macros the CE runtime lacks. */
#ifndef ARRAYSIZE
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#endif
#ifndef _countof
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#endif
#define _tcsncicmp _wcsnicmp
#define __iscsym(c) (iswalnum(c) || (c) == L'_')
#define __iscsymf(c) (iswalpha(c) || (c) == L'_')
static inline int cecmd_wtoi(const wchar_t *s) { return (int)wcstol(s, NULL, 10); }
#define _wtoi cecmd_wtoi
static inline size_t cecmd_wcsnlen(const wchar_t *s, size_t n)
{
    size_t i = 0;
    while (i < n && s[i])
        i++;
    return i;
}
#define wcsnlen cecmd_wcsnlen
int cecmd_vswprintf(wchar_t *buf, const wchar_t *fmt, va_list ap);
#define _vswprintf cecmd_vswprintf
int _wchdir(const wchar_t *dir);
wchar_t *_wgetdcwd(int drive, wchar_t *buf, int n);
int _getdrive(void);
#include <stdio.h>
FILE *cecmd_popen(const wchar_t *command, const wchar_t *mode);
int cecmd_pclose(FILE *f);
#define _tpopen cecmd_popen
#define _pclose cecmd_pclose

/* More Win32 functions Windows CE lacks (src/wince/missing.c). */
BOOL WINAPI GetVolumePathNameW(LPCWSTR, LPWSTR, DWORD);
BOOL WINAPI GetVolumeInformationW(LPCWSTR, LPWSTR, DWORD, LPDWORD, LPDWORD,
                                  LPDWORD, LPWSTR, DWORD);
BOOL WINAPI GetDiskFreeSpaceW(LPCWSTR, LPDWORD, LPDWORD, LPDWORD, LPDWORD);
BOOL WINAPI SetProcessAffinityMask(HANDLE, DWORD_PTR);
BOOL WINAPI GetNumaHighestNodeNumber(PULONG);
HRSRC WINAPI FindResourceExW(HMODULE, LPCWSTR, LPCWSTR, WORD);
#define GetVolumePathName GetVolumePathNameW
#define GetVolumeInformation GetVolumeInformationW
#define GetDiskFreeSpace GetDiskFreeSpaceW
#define FindResourceEx FindResourceExW
#ifndef COPY_FILE_FAIL_IF_EXISTS
#define COPY_FILE_FAIL_IF_EXISTS 0x00000001
#endif

/* External programs (src/wince/exec.c). */
/* -1: not started (GetLastError), 0: started, 1: started and waited for. */
int cecmd_exec(LPCWSTR app, LPCWSTR args, BOOL wait, DWORD *exit_code);

#endif
