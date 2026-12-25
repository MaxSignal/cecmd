/* exec.c -- running external programs from cecmd on Windows CE.

   CreateProcess on Windows CE passes nothing but a command line: no
   current directory, no environment and no standard handles.  Programs
   built with the CeGCC host runtime (libcehost; they have a ".cehost"
   section) take them from leading options instead:

     --cehost-cwd=DIR --cehost-env=NAME=VALUE --cehost-stdout=FILE
     --cehost-stderr=FILE

   cecmd passes its current directory and environment that way.  The
   standard output and error of a program go into temporary files, through
   those options or, for other programs, through the stdio paths of
   Windows CE (SetStdioPathW, inherited by new processes); cecmd copies
   what appears there to cmd's standard output and error (the console, a
   redirection file or a pipe) while the program runs.  A standard input
   redirected from a file is passed as stdio path as well.

   Every Windows CE program is a GUI program for the loader.  cecmd waits
   for a program, as for a console program on desktop Windows, unless it
   imports window functions from coredll (CreateWindowEx, RegisterClass,
   dialogs) and is not run from a batch file.  Ctrl+C ends the program
   waited for.

   Copyright (C) 2026 cecmd authors
   SPDX-License-Identifier: GPL-2.0-or-later */

#include <windows.h>
#include <string.h>
#include <stdlib.h>
#include "cecon.h"

HANDLE WINAPI cecon_GetStdHandle(DWORD n);
BOOL WINAPI SetStdioPathW(DWORD id, LPCWSTR path);
BOOL WINAPI GetStdioPathW(DWORD id, PWSTR path, PDWORD len);
BOOL WINAPI cecon_WriteFile(HANDLE h, LPCVOID buf, DWORD n, LPDWORD written,
                            LPOVERLAPPED ov);
extern volatile LONG cecon_break_count;

#define CMDLINE_MAX 16000

/* Whether APP has the .cehost section of the CeGCC host runtime. */
static BOOL is_cehost_program(LPCWSTR app)
{
    unsigned char hdr[4096];
    DWORD got = 0, pe, sec, i, nsec;
    BOOL ret = FALSE;
    HANDLE h = CreateFileW(app, GENERIC_READ, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    if (ReadFile(h, hdr, sizeof hdr, &got, NULL) && got >= 0x40) {
        pe = hdr[0x3c] | hdr[0x3d] << 8 | hdr[0x3e] << 16 | (DWORD)hdr[0x3f] << 24;
        if (pe + 24 <= got && memcmp(hdr + pe, "PE\0\0", 4) == 0) {
            nsec = hdr[pe + 6] | hdr[pe + 7] << 8;
            sec = pe + 24 + (hdr[pe + 20] | hdr[pe + 21] << 8);
            for (i = 0; i < nsec && sec + 40 * (i + 1) <= got; i++)
                if (memcmp(hdr + sec + 40 * i, ".cehost", 8) == 0) {
                    ret = TRUE;
                    break;
                }
        }
    }
    CloseHandle(h);
    return ret;
}

/* Whether APP is a GUI program: 1 if it imports window functions by name,
   0 if it imports none, -1 if that cannot be told (imports by ordinal). */
static int is_gui_program(LPCWSTR app)
{
    static const char *const gui[] = {
        "CreateWindowExW", "RegisterClassW", "DialogBoxParamW",
        "CreateDialogParamW", "DialogBoxIndirectParamW",
        "CreateDialogIndirectParamW", NULL
    };
    HANDLE h;
    DWORD size, got, pe, opt, nsec, sec, imp, i, j;
    unsigned char *f = NULL;
    int ret = -1, named = 0;

#define U16(o) ((DWORD)f[o] | (DWORD)f[(o) + 1] << 8)
#define U32(o) (U16(o) | U16((o) + 2) << 16)
    h = CreateFileW(app, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    size = GetFileSize(h, NULL);
    if (size >= 0x40 && size <= 8 * 1024 * 1024 && (f = malloc(size)) != NULL
        && ReadFile(h, f, size, &got, NULL) && got == size) {
        pe = U32(0x3c);
        if (pe + 24 + 128 <= size && memcmp(f + pe, "PE\0\0", 4) == 0
            && U16(pe + 24) == 0x10b) {
            opt = pe + 24;
            nsec = U16(pe + 6);
            sec = opt + U16(pe + 20);
            imp = U32(opt + 104);       /* DataDirectory[1].VirtualAddress */

            /* RVA to file offset (0 if outside the file). */
#define OFF(rva, out) do { \
                DWORD k_; (out) = 0; \
                for (k_ = 0; k_ < nsec && sec + 40 * (k_ + 1) <= size; k_++) { \
                    DWORD va_ = U32(sec + 40 * k_ + 12), sz_ = U32(sec + 40 * k_ + 16); \
                    DWORD raw_ = U32(sec + 40 * k_ + 20); \
                    if ((rva) >= va_ && (rva) < va_ + sz_ && raw_ + ((rva) - va_) < size) { \
                        (out) = raw_ + ((rva) - va_); break; } } } while (0)
            OFF(imp, i);
            if (imp && i) {
                ret = 0;
                for (; i + 20 <= size && U32(i + 12) != 0 && ret == 0; i += 20) {
                    DWORD thunks = U32(i) ? U32(i) : U32(i + 16), t;
                    OFF(thunks, t);
                    for (; t && t + 4 <= size && U32(t) != 0; t += 4) {
                        DWORD name, n;
                        if (U32(t) & 0x80000000)
                            continue;
                        name = U32(t);
                        OFF(name, n);
                        if (!n)
                            continue;
                        named++;
                        for (j = 0; gui[j]; j++)
                            if (n + 2 + strlen(gui[j]) < size
                                && strcmp((char *)f + n + 2, gui[j]) == 0)
                                ret = 1;
                    }
                }
                if (ret == 0 && named == 0)
                    ret = -1;
            }
#undef OFF
        }
    }
#undef U16
#undef U32
    free(f);
    CloseHandle(h);
    return ret;
}

/* Set the stdio path ID of this process (inherited by new processes),
   saving the old one in SAVED. */
static void set_stdio(DWORD id, LPCWSTR path, WCHAR *saved)
{
    DWORD n = MAX_PATH;
    if (!GetStdioPathW(id, saved, &n))
        saved[0] = 0;
    SetStdioPathW(id, path);
}

/* Append ARG, quoted for the Microsoft command line rules. */
static BOOL append_arg(WCHAR *cmd, size_t *len, const WCHAR *arg)
{
    size_t n = *len;
    const WCHAR *p;
    int bs;
    if (n + wcslen(arg) * 2 + 4 >= CMDLINE_MAX)
        return FALSE;
    if (n)
        cmd[n++] = L' ';
    cmd[n++] = L'"';
    for (p = arg; ; p++) {
        bs = 0;
        while (*p == L'\\') {
            bs++;
            p++;
        }
        if (*p == 0) {
            while (bs--) {
                cmd[n++] = L'\\';
                cmd[n++] = L'\\';
            }
            break;
        }
        if (*p == L'"') {
            while (bs--) {
                cmd[n++] = L'\\';
                cmd[n++] = L'\\';
            }
            cmd[n++] = L'\\';
            cmd[n++] = L'"';
        } else {
            while (bs--)
                cmd[n++] = L'\\';
            cmd[n++] = *p;
        }
    }
    cmd[n++] = L'"';
    cmd[n] = 0;
    *len = n;
    return TRUE;
}

static BOOL append_opt(WCHAR *cmd, size_t *len, const WCHAR *name,
                       const WCHAR *value)
{
    WCHAR buf[CMDLINE_MAX];
    size_t ln = wcslen(name), lv = wcslen(value);
    if (ln + lv + 1 >= CMDLINE_MAX)
        return FALSE;
    memcpy(buf, name, ln * sizeof(WCHAR));
    memcpy(buf + ln, value, (lv + 1) * sizeof(WCHAR));
    return append_arg(cmd, len, buf);
}

/* ---- copying the output -------------------------------------------- */

typedef struct {
    WCHAR path[MAX_PATH];
    HANDLE dst;             /* cmd's standard handle */
    DWORD offset;           /* bytes copied so far */
    char carry[4];          /* incomplete character at the end */
    int ncarry;
} OUTPUT;

/* Number of bytes at the start of S that are complete UTF-8, or -1 if S
   is not UTF-8. */
static int utf8_prefix(const unsigned char *s, int n)
{
    int i = 0;
    while (i < n) {
        int k;
        unsigned char c = s[i];
        if (c < 0x80)
            k = 1;
        else if (c >= 0xC2 && c <= 0xDF)
            k = 2;
        else if (c >= 0xE0 && c <= 0xEF)
            k = 3;
        else if (c >= 0xF0 && c <= 0xF4)
            k = 4;
        else
            return -1;
        if (i + k > n) {
            int j;
            for (j = i + 1; j < n; j++)
                if ((s[j] & 0xC0) != 0x80)
                    return -1;
            return i;
        }
        for (k--; k > 0; k--)
            if ((s[i + k] & 0xC0) != 0x80)
                return -1;
        i += (c < 0x80) ? 1 : (c < 0xE0) ? 2 : (c < 0xF0) ? 3 : 4;
    }
    return i;
}

static void to_console(OUTPUT *o, char *buf, int n)
{
    int done, k;
    UINT cp;
    WCHAR *w;

    done = utf8_prefix((unsigned char *)buf, n);
    if (done >= 0)
        cp = CP_UTF8;
    else {
        cp = CP_ACP;
        done = n;
        if (n > 0 && IsDBCSLeadByte((BYTE)buf[n - 1])) {
            int i = 0;
            /* Is the last byte a lead byte, not a trail byte? */
            while (i < n - 1)
                i += IsDBCSLeadByte((BYTE)buf[i]) ? 2 : 1;
            if (i == n - 1)
                done = n - 1;
        }
    }
    if (done > 0) {
        k = MultiByteToWideChar(cp, 0, buf, done, NULL, 0);
        w = malloc((k + 1) * sizeof *w);
        if (w) {
            MultiByteToWideChar(cp, 0, buf, done, w, k);
            cecon_write(w, k);
            free(w);
        }
    }
    o->ncarry = n - done;
    if (o->ncarry > 3)
        o->ncarry = 0;
    memcpy(o->carry, buf + done, o->ncarry);
}

static void copy_output(OUTPUT *o)
{
    HANDLE h;
    char buf[4096 + 4];
    DWORD got;

    if (!o->path[0])
        return;
    h = CreateFileW(o->path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return;
    if (SetFilePointer(h, (LONG)o->offset, NULL, FILE_BEGIN) != 0xFFFFFFFF) {
        for (;;) {
            memcpy(buf, o->carry, o->ncarry);
            if (!ReadFile(h, buf + o->ncarry, 4096, &got, NULL) || got == 0)
                break;
            o->offset += got;
            if (o->dst == CECON_OUTPUT)
                to_console(o, buf, (int)(got + o->ncarry));
            else {
                DWORD w;
                cecon_WriteFile(o->dst, buf + o->ncarry, got, &w, NULL);
                o->ncarry = 0;
            }
        }
    }
    CloseHandle(h);
}

static BOOL make_temp(OUTPUT *o, HANDLE dst)
{
    WCHAR dir[MAX_PATH];
    o->dst = dst;
    o->offset = 0;
    o->ncarry = 0;
    if (!GetTempPathW(MAX_PATH, dir))
        wcscpy(dir, L"\\Temp\\");
    CreateDirectoryW(dir, NULL);
    if (!GetTempFileNameW(dir, L"cmd", 0, o->path)) {
        o->path[0] = 0;
        return FALSE;
    }
    return TRUE;
}

/* ---- running ------------------------------------------------------- */

static void wait_process(HANDLE proc, OUTPUT *out, OUTPUT *err)
{
    LONG breaks = cecon_break_count;
    for (;;) {
        DWORD r = WaitForSingleObject(proc, out ? 100 : 250);
        if (out)
            copy_output(out);
        if (err)
            copy_output(err);
        if (r != WAIT_TIMEOUT)
            break;
        if (cecon_break_count != breaks) {
            /* Ctrl+C: end the program, as a console program would. */
            TerminateProcess(proc, STATUS_CONTROL_C_EXIT);
            breaks = cecon_break_count;
        }
    }
}

/* Run APP with the arguments ARGS (as typed).  The program is waited for
   if WAIT is set or it is a CeGCC host runtime program.  Returns -1 if it
   could not be started (GetLastError), 1 if it was waited for, else 0. */
int cecmd_exec(LPCWSTR app, LPCWSTR args, BOOL wait, DWORD *exit_code)
{
    PROCESS_INFORMATION pi;
    WCHAR *cmd;
    size_t len = 0;
    BOOL ok, cehost = is_cehost_program(app);
    OUTPUT out, err;
    HANDLE hout = cecon_GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE herr = cecon_GetStdHandle(STD_ERROR_HANDLE);
    LPCWSTR in_path = cecmd_handle_path(cecon_GetStdHandle(STD_INPUT_HANDLE));
    WCHAR saved[3][MAX_PATH];
    BOOL stdio_set[3] = { FALSE, FALSE, FALSE };
    DWORD saved_error;
    int i;

    *exit_code = 0;
    cmd = malloc((CMDLINE_MAX + 1) * sizeof *cmd);
    if (!cmd) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return -1;
    }
    cmd[0] = 0;
    out.path[0] = err.path[0] = 0;
    if (cehost) {
        WCHAR cwd[MAX_PATH];
        LPWCH env = GetEnvironmentStringsW(), e;
        wait = TRUE;
        if (GetCurrentDirectoryW(MAX_PATH, cwd))
            append_opt(cmd, &len, L"--cehost-cwd=", cwd);
        for (e = env; e && *e; e += wcslen(e) + 1)
            if (*e != L'=')
                append_opt(cmd, &len, L"--cehost-env=", e);
        FreeEnvironmentStringsW(env);
        if (make_temp(&out, hout))
            append_opt(cmd, &len, L"--cehost-stdout=", out.path);
        if (herr != hout && make_temp(&err, herr))
            append_opt(cmd, &len, L"--cehost-stderr=", err.path);
        else if (out.path[0])
            append_opt(cmd, &len, L"--cehost-stderr=", out.path);
    } else if (wait || is_gui_program(app) == 0) {
        /* A console program: its output goes through the stdio paths. */
        wait = TRUE;
        if (make_temp(&out, hout)) {
            set_stdio(1, out.path, saved[1]);
            stdio_set[1] = TRUE;
            /* Its own file: the CE C library opens each stdio path
               separately, so two streams would overwrite each other. */
            if (make_temp(&err, herr)) {
                set_stdio(2, err.path, saved[2]);
                stdio_set[2] = TRUE;
            }
        }
    }
    if (in_path) {
        set_stdio(0, in_path, saved[0]);
        stdio_set[0] = TRUE;
    }
    if (args && *args) {
        size_t la = wcslen(args);
        if (len + la + 2 < CMDLINE_MAX) {
            if (len)
                cmd[len++] = L' ';
            memcpy(cmd + len, args, (la + 1) * sizeof(WCHAR));
            len += la;
        }
    }

    ok = CreateProcessW(app, cmd, NULL, NULL, FALSE, 0, NULL, NULL, NULL, &pi);
    saved_error = GetLastError();
    free(cmd);
    for (i = 0; i < 3; i++)
        if (stdio_set[i])
            SetStdioPathW(i, saved[i]);
    if (ok) {
        CloseHandle(pi.hThread);
        if (wait) {
            wait_process(pi.hProcess, out.path[0] ? &out : NULL,
                         err.path[0] ? &err : NULL);
            GetExitCodeProcess(pi.hProcess, exit_code);
        }
        CloseHandle(pi.hProcess);
    }
    if (out.path[0])
        DeleteFileW(out.path);
    if (err.path[0])
        DeleteFileW(err.path);
    SetLastError(ok ? 0 : saved_error);
    return !ok ? -1 : wait ? 1 : 0;
}
