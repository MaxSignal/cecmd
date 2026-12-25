/* console.c -- the Win32 console API for cecmd on Windows CE.

   Windows CE has no console subsystem.  cecmd keeps a screen buffer and an
   input queue here, implements the console functions cmd and conutils use
   on them (under cecon_* names, see cecompat.h), and the terminal window
   (window.c) shows the buffer and feeds the queue.  The standard handles
   start out as the two console pseudo handles CECON_INPUT and CECON_OUTPUT;
   the file functions that may get one of those are wrapped too.

   Copyright (C) 2026 cecmd authors
   SPDX-License-Identifier: GPL-2.0-or-later */

#include <windows.h>
#include <string.h>
#include <stdlib.h>
#include "cecon.h"

#define BUFFER_ROWS 500
#define INPUT_QUEUE 512
#define LINE_MAX_CHARS 1024

static CRITICAL_SECTION cs;
static HWND hwnd_term;
static CECON_CELL *cells;
static int cols = 80, rows = BUFFER_ROWS;
static int cx, cy;
static WORD cur_attr = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
static BOOL cursor_visible = TRUE;
static DWORD cursor_size = 25;
static int view_top, view_rows = 25;
static DWORD in_mode = ENABLE_PROCESSED_INPUT | ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT;
static DWORD out_mode = ENABLE_PROCESSED_OUTPUT | ENABLE_WRAP_AT_EOL_OUTPUT;
static WCHAR title[256] = L"Command Prompt";
static UINT in_cp, out_cp;
static HANDLE std_handles[3] = { CECON_INPUT, CECON_OUTPUT, CECON_OUTPUT };
static BOOL update_posted;

static INPUT_RECORD inq[INPUT_QUEUE];
static int inq_head, inq_count;
static HANDLE in_event;         /* manual reset; set while inq_count > 0 */

/* Pending input of a cooked (line mode) read. */
static WCHAR line_buf[LINE_MAX_CHARS + 2];
static int line_len, line_pos;
static char line_bytes[(LINE_MAX_CHARS + 2) * 3];
static int bytes_len, bytes_pos;

#define MAX_HANDLERS 16
static PHANDLER_ROUTINE handlers[MAX_HANDLERS];
static int nhandlers;
static BOOL ignore_ctrl_c;
volatile LONG cecon_break_count;

/* ---- helpers ------------------------------------------------------- */

BOOL cecon_is_console(HANDLE h)
{
    return h == CECON_INPUT || h == CECON_OUTPUT;
}

BOOL cecon_is_pseudo(HANDLE h)
{
    return h == CECON_INPUT || h == CECON_OUTPUT || h == CECON_NUL;
}

void cecon_lock(void)
{
    EnterCriticalSection(&cs);
}

void cecon_unlock(void)
{
    LeaveCriticalSection(&cs);
}

static void notify(void)
{
    if (!update_posted && hwnd_term) {
        update_posted = TRUE;
        PostMessageW(hwnd_term, WM_CECON_UPDATE, 0, 0);
    }
}

int cecon_cols(void) { return cols; }
int cecon_rows(void) { return rows; }
int cecon_view_top(void) { return view_top; }
void cecon_update_handled(void) { update_posted = FALSE; }
int cecon_view_rows(void) { return view_rows; }
const CECON_CELL *cecon_row(int y) { return cells + y * cols; }
const WCHAR *cecon_title(void) { return title; }

void cecon_set_view(int top, int vrows)
{
    if (vrows < 1)
        vrows = 1;
    if (vrows > rows)
        vrows = rows;
    if (top > rows - vrows)
        top = rows - vrows;
    if (top < 0)
        top = 0;
    view_top = top;
    view_rows = vrows;
}

void cecon_get_cursor(int *x, int *y, BOOL *visible)
{
    *x = cx;
    *y = cy;
    *visible = cursor_visible;
}

/* East Asian wide characters take two cells. */
int cecon_char_width(WCHAR c)
{
    if (c < 0x1100)
        return 1;
    if ((c >= 0x1100 && c <= 0x115F) || c == 0x2329 || c == 0x232A
        || (c >= 0x2E80 && c <= 0x303E) || (c >= 0x3041 && c <= 0x33FF)
        || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0x4E00 && c <= 0x9FFF)
        || (c >= 0xA000 && c <= 0xA4CF) || (c >= 0xAC00 && c <= 0xD7A3)
        || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFE30 && c <= 0xFE4F)
        || (c >= 0xFF00 && c <= 0xFF60) || (c >= 0xFFE0 && c <= 0xFFE6))
        return 2;
    return 1;
}

static void clear_cells(CECON_CELL *c, int n, WORD attr)
{
    while (n-- > 0) {
        c->ch = L' ';
        c->attr = attr;
        c++;
    }
}

static void show_cursor_row(void)
{
    if (cy < view_top)
        view_top = cy;
    else if (cy >= view_top + view_rows)
        view_top = cy - view_rows + 1;
    cecon_set_view(view_top, view_rows);
}

static void scroll_up(void)
{
    memmove(cells, cells + cols, (size_t)(rows - 1) * cols * sizeof *cells);
    clear_cells(cells + (rows - 1) * cols, cols, cur_attr);
}

static void new_line(void)
{
    cx = 0;
    if (++cy >= rows) {
        scroll_up();
        cy = rows - 1;
    }
}

/* Put one printable character at the cursor. */
static void put_char(WCHAR c)
{
    int w = cecon_char_width(c);
    CECON_CELL *row;

    if (cx + w > cols) {
        if (out_mode & ENABLE_WRAP_AT_EOL_OUTPUT)
            new_line();
        else
            cx = cols - w;
    }
    row = cells + cy * cols;
    /* Do not leave halves of full-width characters behind. */
    if ((row[cx].attr & CECON_TRAIL) && cx > 0) {
        row[cx - 1].ch = L' ';
        row[cx - 1].attr &= ~CECON_TRAIL;
    }
    if (cx + w < cols && (row[cx + w].attr & CECON_TRAIL)) {
        row[cx + w].ch = L' ';
        row[cx + w].attr &= ~CECON_TRAIL;
    }
    row[cx].ch = c;
    row[cx].attr = cur_attr;
    if (w == 2) {
        row[cx + 1].ch = 0;
        row[cx + 1].attr = cur_attr | CECON_TRAIL;
    }
    cx += w;
    if (cx >= cols) {
        if (out_mode & ENABLE_WRAP_AT_EOL_OUTPUT)
            new_line();
        else
            cx = cols - 1;
    }
}

static void write_locked(const WCHAR *s, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        WCHAR c = s[i];
        if (out_mode & ENABLE_PROCESSED_OUTPUT) {
            switch (c) {
            case L'\r':
                cx = 0;
                continue;
            case L'\n':
                new_line();
                continue;
            case L'\b':
                if (cx > 0) {
                    cx--;
                    if (cx > 0 && (cells[cy * cols + cx].attr & CECON_TRAIL))
                        cx--;
                }
                continue;
            case L'\t':
                do
                    put_char(L' ');
                while (cx % 8 != 0 && cx != 0);
                continue;
            case L'\a':
                MessageBeep(MB_OK);
                continue;
            default:
                break;
            }
        }
        if (c == 0)
            c = L' ';
        put_char(c);
    }
    show_cursor_row();
    notify();
}

void cecon_write(const WCHAR *s, int n)
{
    EnterCriticalSection(&cs);
    write_locked(s, n);
    LeaveCriticalSection(&cs);
}

void cecon_init(HWND hwnd, int ncols, int vrows)
{
    InitializeCriticalSection(&cs);
    in_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    in_cp = out_cp = GetACP();
    if (ncols < 20)
        ncols = 20;
    cols = ncols;
    cells = malloc((size_t)rows * cols * sizeof *cells);
    if (!cells)
        ExitProcess(1);
    clear_cells(cells, rows * cols, cur_attr);
    hwnd_term = hwnd;
    cecon_set_view(0, vrows);
}

/* ---- input --------------------------------------------------------- */

BOOL cecon_processed_input(void)
{
    return (in_mode & ENABLE_PROCESSED_INPUT) != 0;
}

static void push_record(const INPUT_RECORD *r)
{
    EnterCriticalSection(&cs);
    if (inq_count < INPUT_QUEUE) {
        inq[(inq_head + inq_count) % INPUT_QUEUE] = *r;
        inq_count++;
        SetEvent(in_event);
    }
    LeaveCriticalSection(&cs);
}

void cecon_key(WORD vk, WCHAR ch, BOOL down, DWORD ctrl_state)
{
    INPUT_RECORD r;
    memset(&r, 0, sizeof r);
    r.EventType = KEY_EVENT;
    r.Event.KeyEvent.bKeyDown = down;
    r.Event.KeyEvent.wRepeatCount = 1;
    r.Event.KeyEvent.wVirtualKeyCode = vk;
    r.Event.KeyEvent.uChar.UnicodeChar = ch;
    r.Event.KeyEvent.dwControlKeyState = ctrl_state;
    push_record(&r);
}

/* Take up to N records; wait for one if WAIT. */
static DWORD take_records(INPUT_RECORD *out, DWORD n, BOOL wait, BOOL remove)
{
    DWORD i;
    for (;;) {
        EnterCriticalSection(&cs);
        if (inq_count > 0 || !wait)
            break;
        LeaveCriticalSection(&cs);
        WaitForSingleObject(in_event, INFINITE);
    }
    for (i = 0; i < n && i < (DWORD)inq_count; i++)
        out[i] = inq[(inq_head + i) % INPUT_QUEUE];
    if (remove) {
        inq_head = (inq_head + i) % INPUT_QUEUE;
        inq_count -= i;
        if (inq_count == 0)
            ResetEvent(in_event);
    }
    LeaveCriticalSection(&cs);
    return i;
}

/* Next character typed (key down events with a character).  The Ctrl+C
   key event cmd's break handler puts into the queue reads as 3. */
static WCHAR read_char(void)
{
    INPUT_RECORD r;
    for (;;) {
        take_records(&r, 1, TRUE, TRUE);
        if (r.EventType != KEY_EVENT || !r.Event.KeyEvent.bKeyDown)
            continue;
        if (r.Event.KeyEvent.wVirtualKeyCode == 'C'
            && (r.Event.KeyEvent.dwControlKeyState
                & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)))
            return 3;
        if (r.Event.KeyEvent.uChar.UnicodeChar)
            return r.Event.KeyEvent.uChar.UnicodeChar;
    }
}

static void echo(const WCHAR *s, int n)
{
    if (in_mode & ENABLE_ECHO_INPUT)
        cecon_write(s, n);
}

/* Read a line in cooked mode into line_buf ("...\r\n"). */
static void read_line(void)
{
    int n = 0;
    for (;;) {
        WCHAR c = read_char();
        if (c == L'\r' || c == L'\n') {
            echo(L"\r\n", 2);
            break;
        }
        if (c == 3 && (in_mode & ENABLE_PROCESSED_INPUT)) {
            /* Ctrl+C: the line is dropped. */
            n = 0;
            echo(L"^C\r\n", 4);
            break;
        }
        if (c == L'\b') {
            if (n > 0) {
                n--;
                if (cecon_char_width(line_buf[n]) == 2)
                    echo(L"\b\b  \b\b", 6);
                else
                    echo(L"\b \b", 3);
            }
            continue;
        }
        if (c == 0x1b) {
            while (n > 0) {
                n--;
                if (cecon_char_width(line_buf[n]) == 2)
                    echo(L"\b\b  \b\b", 6);
                else
                    echo(L"\b \b", 3);
            }
            continue;
        }
        if ((c < 0x20 && c != L'\t') || n >= LINE_MAX_CHARS)
            continue;
        line_buf[n++] = c;
        echo(&c, 1);
    }
    line_buf[n++] = L'\r';
    line_buf[n++] = L'\n';
    line_len = n;
    line_pos = 0;
}

static DWORD read_wide(WCHAR *buf, DWORD n)
{
    DWORD i = 0;
    if (n == 0)
        return 0;
    if (in_mode & ENABLE_LINE_INPUT) {
        if (line_pos >= line_len)
            read_line();
        while (i < n && line_pos < line_len)
            buf[i++] = line_buf[line_pos++];
        return i;
    }
    buf[i] = read_char();
    echo(&buf[i], 1);
    return 1;
}

static DWORD read_bytes(char *buf, DWORD n)
{
    DWORD i = 0;
    if (bytes_pos >= bytes_len) {
        WCHAR w[LINE_MAX_CHARS + 2];
        DWORD k = read_wide(w, LINE_MAX_CHARS + 2);
        bytes_len = WideCharToMultiByte(in_cp, 0, w, (int)k, line_bytes,
                                        sizeof line_bytes, NULL, NULL);
        bytes_pos = 0;
    }
    while (i < n && bytes_pos < bytes_len)
        buf[i++] = line_bytes[bytes_pos++];
    return i;
}

/* ---- Ctrl+C -------------------------------------------------------- */

static DWORD WINAPI ctrl_thread(LPVOID arg)
{
    DWORD type = (DWORD)(ULONG_PTR)arg;
    PHANDLER_ROUTINE list[MAX_HANDLERS];
    int i, n;

    EnterCriticalSection(&cs);
    n = nhandlers;
    memcpy(list, handlers, n * sizeof *list);
    LeaveCriticalSection(&cs);
    for (i = n - 1; i >= 0; i--)
        if (list[i](type))
            return 0;
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT)
        ExitProcess(STATUS_CONTROL_C_EXIT);
    return 0;
}

void cecon_ctrl_event(DWORD type)
{
    HANDLE t;
    if (type == CTRL_C_EVENT && ignore_ctrl_c)
        return;
    InterlockedIncrement((LONG *)&cecon_break_count);
    t = CreateThread(NULL, 0, ctrl_thread, (LPVOID)(ULONG_PTR)type, 0, NULL);
    if (t)
        CloseHandle(t);
}

/* ---- the console API ----------------------------------------------- */

HANDLE WINAPI cecon_GetStdHandle(DWORD n)
{
    switch (n) {
    case STD_INPUT_HANDLE: return std_handles[0];
    case STD_OUTPUT_HANDLE: return std_handles[1];
    case STD_ERROR_HANDLE: return std_handles[2];
    }
    SetLastError(ERROR_INVALID_PARAMETER);
    return INVALID_HANDLE_VALUE;
}

BOOL WINAPI cecon_SetStdHandle(DWORD n, HANDLE h)
{
    switch (n) {
    case STD_INPUT_HANDLE: std_handles[0] = h; return TRUE;
    case STD_OUTPUT_HANDLE: std_handles[1] = h; return TRUE;
    case STD_ERROR_HANDLE: std_handles[2] = h; return TRUE;
    }
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

/* Reference counts of the real handles cecon_DuplicateHandle returned
   again, so that each CloseHandle closes only one of them. */
#define MAX_DUPS 64
static struct { HANDLE h; int extra; } dups[MAX_DUPS];

BOOL WINAPI cecon_DuplicateHandle(HANDLE sp, HANDLE h, HANDLE tp, LPHANDLE out,
                                  DWORD access, BOOL inherit, DWORD options)
{
    int i, free_slot = -1;
    (void)sp; (void)tp; (void)access; (void)inherit;
    if (h == NULL || h == INVALID_HANDLE_VALUE) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    *out = h;
    if (cecon_is_pseudo(h) || (options & DUPLICATE_CLOSE_SOURCE))
        return TRUE;
    EnterCriticalSection(&cs);
    for (i = 0; i < MAX_DUPS; i++) {
        if (dups[i].h == h) {
            dups[i].extra++;
            LeaveCriticalSection(&cs);
            return TRUE;
        }
        if (dups[i].h == NULL && free_slot < 0)
            free_slot = i;
    }
    if (free_slot >= 0) {
        dups[free_slot].h = h;
        dups[free_slot].extra = 1;
    }
    LeaveCriticalSection(&cs);
    if (free_slot < 0) {
        SetLastError(ERROR_TOO_MANY_OPEN_FILES);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI cecon_CloseHandle(HANDLE h)
{
    int i;
    if (cecon_is_pseudo(h))
        return TRUE;
    EnterCriticalSection(&cs);
    for (i = 0; i < MAX_DUPS; i++)
        if (dups[i].h == h) {
            if (--dups[i].extra == 0)
                dups[i].h = NULL;
            LeaveCriticalSection(&cs);
            return TRUE;
        }
    LeaveCriticalSection(&cs);
    cecmd_forget_handle(h);
    return CloseHandle(h);
}

DWORD WINAPI cecon_GetFileType(HANDLE h)
{
    if (cecon_is_pseudo(h))
        return FILE_TYPE_CHAR;
    if (h == NULL || h == INVALID_HANDLE_VALUE)
        return FILE_TYPE_UNKNOWN;
    return FILE_TYPE_DISK;
}

DWORD WINAPI cecon_WaitForSingleObject(HANDLE h, DWORD ms)
{
    if (h == CECON_INPUT)
        return WaitForSingleObject(in_event, ms);
    if (h == CECON_OUTPUT || h == CECON_NUL)
        return WAIT_OBJECT_0;
    return WaitForSingleObject(h, ms);
}

BOOL WINAPI cecon_FlushFileBuffers(HANDLE h)
{
    if (cecon_is_pseudo(h))
        return TRUE;
    return FlushFileBuffers(h);
}

BOOL WINAPI cecon_WriteConsoleW(HANDLE h, const VOID *buf, DWORD n,
                                LPDWORD written, LPVOID reserved)
{
    (void)reserved;
    if (h != CECON_OUTPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    cecon_write(buf, (int)n);
    if (written)
        *written = n;
    return TRUE;
}

static BOOL write_mb(UINT cp, const char *buf, DWORD n)
{
    WCHAR stackbuf[512], *w = stackbuf;
    int k;
    if (n == 0)
        return TRUE;
    k = MultiByteToWideChar(cp, 0, buf, (int)n, NULL, 0);
    if (k <= 0)
        return FALSE;
    if (k > (int)(sizeof stackbuf / sizeof *stackbuf)) {
        w = malloc(k * sizeof *w);
        if (!w)
            return FALSE;
    }
    MultiByteToWideChar(cp, 0, buf, (int)n, w, k);
    cecon_write(w, k);
    if (w != stackbuf)
        free(w);
    return TRUE;
}

BOOL WINAPI cecon_WriteConsoleA(HANDLE h, const VOID *buf, DWORD n,
                                LPDWORD written, LPVOID reserved)
{
    (void)reserved;
    if (h != CECON_OUTPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    write_mb(out_cp, buf, n);
    if (written)
        *written = n;
    return TRUE;
}

BOOL WINAPI cecon_WriteFile(HANDLE h, LPCVOID buf, DWORD n, LPDWORD written,
                            LPOVERLAPPED ov)
{
    if (h == CECON_OUTPUT) {
        write_mb(out_cp, buf, n);
        if (written)
            *written = n;
        return TRUE;
    }
    if (h == CECON_NUL) {
        if (written)
            *written = n;
        return TRUE;
    }
    if (h == CECON_INPUT) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return WriteFile(h, buf, n, written, ov);
}

BOOL WINAPI cecon_ReadFile(HANDLE h, LPVOID buf, DWORD n, LPDWORD nread,
                           LPOVERLAPPED ov)
{
    if (h == CECON_INPUT) {
        DWORD k = read_bytes(buf, n);
        if (nread)
            *nread = k;
        return TRUE;
    }
    if (h == CECON_NUL) {
        if (nread)
            *nread = 0;
        return TRUE;
    }
    if (h == CECON_OUTPUT) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return ReadFile(h, buf, n, nread, ov);
}

BOOL WINAPI cecon_ReadConsoleW(HANDLE h, LPVOID buf, DWORD n, LPDWORD nread,
                               LPVOID control)
{
    DWORD k;
    (void)control;
    if (h != CECON_INPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    k = read_wide(buf, n);
    if (nread)
        *nread = k;
    return TRUE;
}

BOOL WINAPI cecon_ReadConsoleA(HANDLE h, LPVOID buf, DWORD n, LPDWORD nread,
                               LPVOID control)
{
    DWORD k;
    (void)control;
    if (h != CECON_INPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    k = read_bytes(buf, n);
    if (nread)
        *nread = k;
    return TRUE;
}

static void record_to_ansi(INPUT_RECORD *r)
{
    if (r->EventType == KEY_EVENT) {
        WCHAR w = r->Event.KeyEvent.uChar.UnicodeChar;
        char c = 0;
        WideCharToMultiByte(in_cp, 0, &w, 1, &c, 1, NULL, NULL);
        r->Event.KeyEvent.uChar.UnicodeChar = 0;
        r->Event.KeyEvent.uChar.AsciiChar = c;
    }
}

BOOL WINAPI cecon_ReadConsoleInputW(HANDLE h, PINPUT_RECORD buf, DWORD n,
                                    LPDWORD nread)
{
    DWORD k;
    if (h != CECON_INPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    k = take_records(buf, n, TRUE, TRUE);
    if (nread)
        *nread = k;
    return TRUE;
}

BOOL WINAPI cecon_ReadConsoleInputA(HANDLE h, PINPUT_RECORD buf, DWORD n,
                                    LPDWORD nread)
{
    DWORD i, k;
    if (!cecon_ReadConsoleInputW(h, buf, n, &k))
        return FALSE;
    for (i = 0; i < k; i++)
        record_to_ansi(&buf[i]);
    if (nread)
        *nread = k;
    return TRUE;
}

BOOL WINAPI cecon_PeekConsoleInputW(HANDLE h, PINPUT_RECORD buf, DWORD n,
                                    LPDWORD nread)
{
    DWORD k;
    if (h != CECON_INPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    k = take_records(buf, n, FALSE, FALSE);
    if (nread)
        *nread = k;
    return TRUE;
}

BOOL WINAPI cecon_PeekConsoleInputA(HANDLE h, PINPUT_RECORD buf, DWORD n,
                                    LPDWORD nread)
{
    DWORD i, k;
    if (!cecon_PeekConsoleInputW(h, buf, n, &k))
        return FALSE;
    for (i = 0; i < k; i++)
        record_to_ansi(&buf[i]);
    if (nread)
        *nread = k;
    return TRUE;
}

BOOL WINAPI cecon_WriteConsoleInputW(HANDLE h, const INPUT_RECORD *buf,
                                     DWORD n, LPDWORD written)
{
    DWORD i;
    if (h != CECON_INPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    for (i = 0; i < n; i++)
        push_record(&buf[i]);
    if (written)
        *written = n;
    return TRUE;
}

BOOL WINAPI cecon_WriteConsoleInputA(HANDLE h, const INPUT_RECORD *buf,
                                     DWORD n, LPDWORD written)
{
    DWORD i;
    if (h != CECON_INPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    for (i = 0; i < n; i++) {
        INPUT_RECORD r = buf[i];
        if (r.EventType == KEY_EVENT) {
            char c = r.Event.KeyEvent.uChar.AsciiChar;
            WCHAR w = 0;
            MultiByteToWideChar(in_cp, 0, &c, 1, &w, 1);
            r.Event.KeyEvent.uChar.UnicodeChar = w;
        }
        push_record(&r);
    }
    if (written)
        *written = n;
    return TRUE;
}

BOOL WINAPI cecon_GetNumberOfConsoleInputEvents(HANDLE h, LPDWORD n)
{
    if (h != CECON_INPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    EnterCriticalSection(&cs);
    *n = inq_count;
    LeaveCriticalSection(&cs);
    return TRUE;
}

BOOL WINAPI cecon_FlushConsoleInputBuffer(HANDLE h)
{
    if (h != CECON_INPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    EnterCriticalSection(&cs);
    inq_count = 0;
    ResetEvent(in_event);
    line_len = line_pos = 0;
    bytes_len = bytes_pos = 0;
    LeaveCriticalSection(&cs);
    return TRUE;
}

BOOL WINAPI cecon_GetConsoleMode(HANDLE h, LPDWORD mode)
{
    if (h == CECON_INPUT)
        *mode = in_mode;
    else if (h == CECON_OUTPUT)
        *mode = out_mode;
    else {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI cecon_SetConsoleMode(HANDLE h, DWORD mode)
{
    if (h == CECON_INPUT)
        in_mode = mode;
    else if (h == CECON_OUTPUT)
        out_mode = mode;
    else {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI cecon_GetConsoleScreenBufferInfo(HANDLE h,
                                             PCONSOLE_SCREEN_BUFFER_INFO info)
{
    if (h != CECON_OUTPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    EnterCriticalSection(&cs);
    info->dwSize.X = (SHORT)cols;
    info->dwSize.Y = (SHORT)rows;
    info->dwCursorPosition.X = (SHORT)cx;
    info->dwCursorPosition.Y = (SHORT)cy;
    info->wAttributes = cur_attr;
    info->srWindow.Left = 0;
    info->srWindow.Top = (SHORT)view_top;
    info->srWindow.Right = (SHORT)(cols - 1);
    info->srWindow.Bottom = (SHORT)(view_top + view_rows - 1);
    info->dwMaximumWindowSize.X = (SHORT)cols;
    info->dwMaximumWindowSize.Y = (SHORT)view_rows;
    LeaveCriticalSection(&cs);
    return TRUE;
}

BOOL WINAPI cecon_SetConsoleCursorPosition(HANDLE h, COORD pos)
{
    if (h != CECON_OUTPUT || pos.X < 0 || pos.Y < 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    EnterCriticalSection(&cs);
    cx = pos.X < cols ? pos.X : cols - 1;
    cy = pos.Y < rows ? pos.Y : rows - 1;
    show_cursor_row();
    notify();
    LeaveCriticalSection(&cs);
    return TRUE;
}

BOOL WINAPI cecon_GetConsoleCursorInfo(HANDLE h, PCONSOLE_CURSOR_INFO ci)
{
    if (h != CECON_OUTPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    ci->dwSize = cursor_size;
    ci->bVisible = cursor_visible;
    return TRUE;
}

BOOL WINAPI cecon_SetConsoleCursorInfo(HANDLE h, const CONSOLE_CURSOR_INFO *ci)
{
    if (h != CECON_OUTPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    EnterCriticalSection(&cs);
    cursor_size = ci->dwSize;
    cursor_visible = ci->bVisible;
    notify();
    LeaveCriticalSection(&cs);
    return TRUE;
}

static int cell_index(COORD pos)
{
    if (pos.X < 0 || pos.Y < 0 || pos.X >= cols || pos.Y >= rows)
        return -1;
    return pos.Y * cols + pos.X;
}

BOOL WINAPI cecon_FillConsoleOutputCharacterW(HANDLE h, WCHAR c, DWORD n,
                                              COORD pos, LPDWORD written)
{
    int i = cell_index(pos);
    DWORD k = 0;
    if (h != CECON_OUTPUT || i < 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    EnterCriticalSection(&cs);
    for (; k < n && i < rows * cols; k++, i++) {
        cells[i].ch = c;
        cells[i].attr &= ~CECON_TRAIL;
    }
    notify();
    LeaveCriticalSection(&cs);
    if (written)
        *written = k;
    return TRUE;
}

BOOL WINAPI cecon_FillConsoleOutputCharacterA(HANDLE h, CHAR c, DWORD n,
                                              COORD pos, LPDWORD written)
{
    WCHAR w = L' ';
    MultiByteToWideChar(out_cp, 0, &c, 1, &w, 1);
    return cecon_FillConsoleOutputCharacterW(h, w, n, pos, written);
}

BOOL WINAPI cecon_FillConsoleOutputAttribute(HANDLE h, WORD a, DWORD n,
                                             COORD pos, LPDWORD written)
{
    int i = cell_index(pos);
    DWORD k = 0;
    if (h != CECON_OUTPUT || i < 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    EnterCriticalSection(&cs);
    for (; k < n && i < rows * cols; k++, i++)
        cells[i].attr = (WORD)((a & 0xFF) | (cells[i].attr & CECON_TRAIL));
    notify();
    LeaveCriticalSection(&cs);
    if (written)
        *written = k;
    return TRUE;
}

BOOL WINAPI cecon_WriteConsoleOutputCharacterW(HANDLE h, LPCWSTR s, DWORD n,
                                               COORD pos, LPDWORD written)
{
    int i = cell_index(pos);
    DWORD k = 0;
    if (h != CECON_OUTPUT || i < 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    EnterCriticalSection(&cs);
    for (; k < n && i < rows * cols; k++) {
        int w = cecon_char_width(s[k]);
        if (w == 2 && (i + 1 >= rows * cols || (i + 1) % cols == 0))
            break;
        cells[i].ch = s[k];
        cells[i].attr &= ~CECON_TRAIL;
        if (w == 2) {
            cells[i + 1].ch = 0;
            cells[i + 1].attr = cells[i].attr | CECON_TRAIL;
        }
        i += w;
    }
    notify();
    LeaveCriticalSection(&cs);
    if (written)
        *written = k;
    return TRUE;
}

BOOL WINAPI cecon_WriteConsoleOutputCharacterA(HANDLE h, LPCSTR s, DWORD n,
                                               COORD pos, LPDWORD written)
{
    WCHAR *w;
    int k;
    BOOL ok;
    k = MultiByteToWideChar(out_cp, 0, s, (int)n, NULL, 0);
    w = malloc((k + 1) * sizeof *w);
    if (!w)
        return FALSE;
    MultiByteToWideChar(out_cp, 0, s, (int)n, w, k);
    ok = cecon_WriteConsoleOutputCharacterW(h, w, k, pos, written);
    free(w);
    return ok;
}

BOOL WINAPI cecon_SetConsoleTextAttribute(HANDLE h, WORD a)
{
    if (h != CECON_OUTPUT) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    cur_attr = (WORD)(a & 0xFF);
    return TRUE;
}

DWORD WINAPI cecon_GetConsoleTitleW(LPWSTR buf, DWORD n)
{
    DWORD len;
    if (n == 0)
        return 0;
    EnterCriticalSection(&cs);
    len = (DWORD)wcslen(title);
    if (len >= n)
        len = n - 1;
    memcpy(buf, title, len * sizeof(WCHAR));
    buf[len] = 0;
    LeaveCriticalSection(&cs);
    return len;
}

DWORD WINAPI cecon_GetConsoleTitleA(LPSTR buf, DWORD n)
{
    WCHAR w[256];
    cecon_GetConsoleTitleW(w, 256);
    if (n == 0)
        return 0;
    if (!WideCharToMultiByte(CP_ACP, 0, w, -1, buf, (int)n, NULL, NULL))
        buf[0] = 0;
    buf[n - 1] = 0;
    return (DWORD)strlen(buf);
}

BOOL WINAPI cecon_SetConsoleTitleW(LPCWSTR t)
{
    EnterCriticalSection(&cs);
    wcsncpy(title, t, 255);
    title[255] = 0;
    LeaveCriticalSection(&cs);
    if (hwnd_term)
        PostMessageW(hwnd_term, WM_CECON_TITLE, 0, 0);
    return TRUE;
}

BOOL WINAPI cecon_SetConsoleTitleA(LPCSTR t)
{
    WCHAR w[256];
    if (!MultiByteToWideChar(CP_ACP, 0, t, -1, w, 256))
        w[0] = 0;
    w[255] = 0;
    return cecon_SetConsoleTitleW(w);
}

UINT WINAPI cecon_GetConsoleCP(VOID) { return in_cp; }
UINT WINAPI cecon_GetConsoleOutputCP(VOID) { return out_cp; }

static BOOL valid_cp(UINT cp)
{
    return cp == CP_UTF8 || IsValidCodePage(cp);
}

BOOL WINAPI cecon_SetConsoleCP(UINT cp)
{
    if (!valid_cp(cp)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    in_cp = cp;
    return TRUE;
}

BOOL WINAPI cecon_SetConsoleOutputCP(UINT cp)
{
    if (!valid_cp(cp)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    out_cp = cp;
    return TRUE;
}

BOOL WINAPI cecon_SetConsoleCtrlHandler(PHANDLER_ROUTINE h, BOOL add)
{
    int i;
    BOOL ok = TRUE;
    if (h == NULL) {
        ignore_ctrl_c = add;
        return TRUE;
    }
    EnterCriticalSection(&cs);
    if (add) {
        if (nhandlers < MAX_HANDLERS)
            handlers[nhandlers++] = h;
        else
            ok = FALSE;
    } else {
        ok = FALSE;
        for (i = nhandlers - 1; i >= 0; i--)
            if (handlers[i] == h) {
                memmove(handlers + i, handlers + i + 1,
                        (nhandlers - i - 1) * sizeof *handlers);
                nhandlers--;
                ok = TRUE;
                break;
            }
    }
    LeaveCriticalSection(&cs);
    return ok;
}

BOOL WINAPI cecon_GenerateConsoleCtrlEvent(DWORD type, DWORD group)
{
    (void)group;
    cecon_ctrl_event(type);
    return TRUE;
}

HWND WINAPI cecon_GetConsoleWindow(VOID)
{
    return hwnd_term;
}

BOOL WINAPI cecon_AllocConsole(VOID) { return TRUE; }
BOOL WINAPI cecon_FreeConsole(VOID) { return TRUE; }

BOOL WINAPI cecon_Beep(DWORD freq, DWORD duration)
{
    (void)freq; (void)duration;
    MessageBeep(MB_OK);
    return TRUE;
}

/* ---- console aliases (DOSKEY macros), for cmd's ALIAS command ----- */

typedef struct alias {
    struct alias *next;
    WCHAR *source, *target;
} ALIAS;
static ALIAS *aliases;

BOOL WINAPI cecon_AddConsoleAliasW(LPWSTR source, LPWSTR target, LPWSTR exe)
{
    ALIAS **p, *a;
    (void)exe;
    EnterCriticalSection(&cs);
    for (p = &aliases; *p; p = &(*p)->next)
        if (_wcsicmp((*p)->source, source) == 0)
            break;
    if (*p) {
        a = *p;
        *p = a->next;
        free(a->source);
        free(a->target);
        free(a);
    }
    if (target && *target) {
        a = malloc(sizeof *a);
        if (a) {
            a->source = _wcsdup(source);
            a->target = _wcsdup(target);
            a->next = aliases;
            aliases = a;
        }
    }
    LeaveCriticalSection(&cs);
    return TRUE;
}

DWORD WINAPI cecon_GetConsoleAliasW(LPWSTR source, LPWSTR target, DWORD size,
                                    LPWSTR exe)
{
    ALIAS *a;
    DWORD len = 0;
    (void)exe;
    EnterCriticalSection(&cs);
    for (a = aliases; a; a = a->next)
        if (_wcsicmp(a->source, source) == 0) {
            len = (DWORD)(wcslen(a->target) + 1) * sizeof(WCHAR);
            if (len <= size)
                memcpy(target, a->target, len);
            else
                len = 0;
            break;
        }
    LeaveCriticalSection(&cs);
    if (len == 0)
        SetLastError(ERROR_NOT_FOUND);
    return len;
}

/* "source=target\0source=target\0", lengths in bytes. */
DWORD WINAPI cecon_GetConsoleAliasesLengthW(LPWSTR exe)
{
    ALIAS *a;
    DWORD len = 0;
    (void)exe;
    EnterCriticalSection(&cs);
    for (a = aliases; a; a = a->next)
        len += (DWORD)(wcslen(a->source) + wcslen(a->target) + 2) * sizeof(WCHAR);
    LeaveCriticalSection(&cs);
    return len;
}

DWORD WINAPI cecon_GetConsoleAliasesW(LPWSTR buf, DWORD size, LPWSTR exe)
{
    ALIAS *a;
    DWORD pos = 0;
    (void)exe;
    EnterCriticalSection(&cs);
    for (a = aliases; a; a = a->next) {
        DWORD ls = (DWORD)wcslen(a->source), lt = (DWORD)wcslen(a->target);
        if ((pos + ls + lt + 2) * sizeof(WCHAR) > size)
            break;
        memcpy(buf + pos, a->source, ls * sizeof(WCHAR));
        pos += ls;
        buf[pos++] = L'=';
        memcpy(buf + pos, a->target, lt * sizeof(WCHAR));
        pos += lt;
        buf[pos++] = 0;
    }
    LeaveCriticalSection(&cs);
    return pos * sizeof(WCHAR);
}
