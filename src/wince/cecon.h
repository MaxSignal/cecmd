/* cecon.h -- the console of cecmd: a screen buffer and an input queue,
   shown and fed by the terminal window (window.c), used through the Win32
   console API (console.c).

   Copyright (C) 2026 cecmd authors
   SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CECMD_CECON_H
#define CECMD_CECON_H

#include <windows.h>

/* The console handles.  Real kernel handles on Windows CE never have these
   values. */
#define CECON_INPUT  ((HANDLE)(ULONG_PTR)0xC0C00001)
#define CECON_OUTPUT ((HANDLE)(ULONG_PTR)0xC0C00002)
#define CECON_NUL    ((HANDLE)(ULONG_PTR)0xC0C00003)   /* the NUL device */

/* Trailing (right) half of a full-width character. */
#define CECON_TRAIL 0x8000

typedef struct {
    WCHAR ch;
    WORD attr;      /* FOREGROUND_* | BACKGROUND_* | CECON_TRAIL */
} CECON_CELL;

/* Window messages posted to the terminal window. */
#define WM_CECON_UPDATE (WM_APP + 1)    /* screen changed */
#define WM_CECON_TITLE  (WM_APP + 2)    /* title changed */
#define WM_CECON_EXIT   (WM_APP + 3)    /* cmd ended, wParam = exit code */

void cecon_init(HWND hwnd, int cols, int view_rows);
BOOL cecon_is_console(HANDLE h);
BOOL cecon_is_pseudo(HANDLE h);     /* console or NUL */
LPCWSTR cecmd_resolve(LPCWSTR path, WCHAR *buf);   /* path.c */
LPCWSTR cecmd_handle_path(HANDLE h);
void cecmd_forget_handle(HANDLE h);

/* For window.c, under cecon_lock (). */
void cecon_lock(void);
void cecon_unlock(void);
int cecon_cols(void);
int cecon_rows(void);
int cecon_view_top(void);
int cecon_view_rows(void);
void cecon_set_view(int top, int rows);
void cecon_update_handled(void);
void cecon_get_cursor(int *x, int *y, BOOL *visible);
const CECON_CELL *cecon_row(int y);
const WCHAR *cecon_title(void);

/* Input from the window. */
void cecon_key(WORD vk, WCHAR ch, BOOL down, DWORD ctrl_state);
void cecon_ctrl_event(DWORD type);
BOOL cecon_processed_input(void);

/* Width of a character in cells (1 or 2). */
int cecon_char_width(WCHAR c);

/* Output to the console as text (used by exec.c). */
void cecon_write(const WCHAR *s, int n);

#endif
