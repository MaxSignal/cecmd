/* window.c -- the terminal window of cecmd.

   Shows the console screen buffer (console.c) with a fixed-pitch font and
   turns keys into console input records.  cmd itself runs in a second
   thread.  Dragging the stylus selects text and copies it to the
   clipboard; Ctrl+V pastes.

   Settings (optional), HKEY_CURRENT_USER\Software\cecmd:
     FontSize  DWORD  character height in pixels
     FontName  SZ     font face name
     Columns   DWORD  width of the screen buffer in characters

   Copyright (C) 2026 cecmd authors
   SPDX-License-Identifier: GPL-2.0-or-later */

#include <windows.h>
#include <string.h>
#include <stdlib.h>
#include "cecon.h"

#ifndef STACK_SIZE_PARAM_IS_A_RESERVATION
#define STACK_SIZE_PARAM_IS_A_RESERVATION 0x00010000
#endif

int cecmd_main(int argc, const WCHAR *argv[]);
extern volatile LONG cecon_break_count;

static const WCHAR class_name[] = L"cecmd";
static HWND hwnd;
static HFONT font;
static int cell_w = 8, cell_h = 16;
static HDC mem_dc;
static HBITMAP mem_bmp, old_bmp;
static int mem_w, mem_h;
static BOOL has_caret;
static int caret_h;
static int exit_code;

/* Selection, in buffer cells (linear index), while the stylus is down
   and until the next key. */
static BOOL selecting, has_selection;
static int sel_a, sel_b;

static const COLORREF palette[16] = {
    RGB(0, 0, 0), RGB(0, 0, 128), RGB(0, 128, 0), RGB(0, 128, 128),
    RGB(128, 0, 0), RGB(128, 0, 128), RGB(128, 128, 0), RGB(192, 192, 192),
    RGB(128, 128, 128), RGB(0, 0, 255), RGB(0, 255, 0), RGB(0, 255, 255),
    RGB(255, 0, 0), RGB(255, 0, 255), RGB(255, 255, 0), RGB(255, 255, 255)
};

/* ---- settings and font --------------------------------------------- */

static DWORD reg_dword(const WCHAR *name, DWORD def)
{
    HKEY k;
    DWORD v = def, size = sizeof v, type;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\cecmd", 0, 0, &k) == ERROR_SUCCESS) {
        if (RegQueryValueExW(k, name, NULL, &type, (BYTE *)&v, &size) != ERROR_SUCCESS
            || type != REG_DWORD)
            v = def;
        RegCloseKey(k);
    }
    return v;
}

static BOOL reg_string(const WCHAR *name, WCHAR *buf, DWORD n)
{
    HKEY k;
    DWORD size = n * sizeof(WCHAR), type;
    BOOL ok = FALSE;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\cecmd", 0, 0, &k) == ERROR_SUCCESS) {
        ok = RegQueryValueExW(k, name, NULL, &type, (BYTE *)buf, &size) == ERROR_SUCCESS
             && type == REG_SZ;
        RegCloseKey(k);
    }
    if (ok)
        buf[n - 1] = 0;
    return ok;
}

static HFONT try_font(const WCHAR *face, int height)
{
    LOGFONTW lf;
    HFONT f;
    HDC dc;
    WCHAR got[LF_FACESIZE];
    memset(&lf, 0, sizeof lf);
    lf.lfHeight = -height;
    lf.lfWeight = FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
    wcsncpy(lf.lfFaceName, face, LF_FACESIZE - 1);
    f = CreateFontIndirectW(&lf);
    if (!f)
        return NULL;
    dc = GetDC(NULL);
    SelectObject(dc, f);
    got[0] = 0;
    GetTextFaceW(dc, LF_FACESIZE, got);
    SelectObject(dc, GetStockObject(SYSTEM_FONT));
    ReleaseDC(NULL, dc);
    if (_wcsicmp(got, face) != 0) {
        DeleteObject(f);
        return NULL;
    }
    return f;
}

static void choose_font(int screen_h)
{
    static const WCHAR *const latin[] = {
        L"Courier New", L"Lucida Console", L"MS Gothic",
        L"\xFF2D\xFF33 \x30B4\x30B7\x30C3\x30AF", L"Tahoma", NULL
    };
    static const WCHAR *const japanese[] = {
        L"MS Gothic", L"\xFF2D\xFF33 \x30B4\x30B7\x30C3\x30AF",
        L"Courier New", L"Tahoma", NULL
    };
    const WCHAR *const *faces = GetACP() == 932 ? japanese : latin;
    WCHAR name[LF_FACESIZE];
    int height = (int)reg_dword(L"FontSize", 0);
    int i;
    HDC dc;
    TEXTMETRICW tm;

    if (height <= 0) {
        height = screen_h / 22;
        if (height < 10)
            height = 10;
        if (height > 16)
            height = 16;
    }
    font = NULL;
    if (reg_string(L"FontName", name, LF_FACESIZE))
        font = try_font(name, height);
    for (i = 0; !font && faces[i]; i++)
        font = try_font(faces[i], height);
    if (!font) {
        LOGFONTW lf;
        memset(&lf, 0, sizeof lf);
        lf.lfHeight = -height;
        lf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
        font = CreateFontIndirectW(&lf);
    }
    dc = GetDC(NULL);
    SelectObject(dc, font);
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, GetStockObject(SYSTEM_FONT));
    ReleaseDC(NULL, dc);
    cell_h = tm.tmHeight;
    cell_w = tm.tmAveCharWidth;
    if (cell_w < 1)
        cell_w = 1;
    if (cell_h < 1)
        cell_h = 1;
}

/* ---- drawing ------------------------------------------------------- */

static BOOL in_selection(int idx)
{
    int a = sel_a < sel_b ? sel_a : sel_b;
    int b = sel_a < sel_b ? sel_b : sel_a;
    return has_selection && idx >= a && idx <= b;
}

static void draw(HDC dc, int w, int h)
{
    int r, x, cols, top, vrows;
    WCHAR text[512];
    int dx[512];
    RECT rc;

    if (!mem_dc || mem_w < w || mem_h < h) {
        if (mem_dc) {
            SelectObject(mem_dc, old_bmp);
            DeleteObject(mem_bmp);
            DeleteDC(mem_dc);
        }
        mem_dc = CreateCompatibleDC(dc);
        mem_bmp = CreateCompatibleBitmap(dc, w, h);
        old_bmp = SelectObject(mem_dc, mem_bmp);
        mem_w = w;
        mem_h = h;
    }
    SelectObject(mem_dc, font);
    rc.left = 0;
    rc.top = 0;
    rc.right = w;
    rc.bottom = h;
    SetBkColor(mem_dc, palette[0]);
    ExtTextOutW(mem_dc, 0, 0, ETO_OPAQUE, &rc, NULL, 0, NULL);

    cecon_lock();
    cols = cecon_cols();
    top = cecon_view_top();
    vrows = cecon_view_rows();
    for (r = 0; r < vrows && r * cell_h < h; r++) {
        const CECON_CELL *row = cecon_row(top + r);
        int base = (top + r) * cols;
        x = 0;
        while (x < cols && x * cell_w < w) {
            WORD a = row[x].attr & 0xFF;
            BOOL sel = in_selection(base + x);
            int x0 = x, n = 0;
            while (x < cols && n < 511 && (row[x].attr & 0xFF) == a
                   && in_selection(base + x) == sel) {
                if (row[x].attr & CECON_TRAIL) {
                    if (n > 0)
                        dx[n - 1] += cell_w;
                } else {
                    text[n] = row[x].ch ? row[x].ch : L' ';
                    dx[n] = cell_w;
                    n++;
                }
                x++;
            }
            if (sel)
                a = (WORD)(((a & 0x0F) << 4) | ((a >> 4) & 0x0F));
            SetTextColor(mem_dc, palette[a & 15]);
            SetBkColor(mem_dc, palette[(a >> 4) & 15]);
            rc.left = x0 * cell_w;
            rc.right = x * cell_w;
            rc.top = r * cell_h;
            rc.bottom = rc.top + cell_h;
            ExtTextOutW(mem_dc, rc.left, rc.top, ETO_OPAQUE | ETO_CLIPPED, &rc,
                        text, n, dx);
        }
    }
    cecon_unlock();
    BitBlt(dc, 0, 0, w, h, mem_dc, 0, 0, SRCCOPY);
}

static void update_caret(void)
{
    int x, y, top, vrows;
    BOOL visible;
    if (!has_caret)
        return;
    cecon_lock();
    cecon_get_cursor(&x, &y, &visible);
    top = cecon_view_top();
    vrows = cecon_view_rows();
    cecon_unlock();
    if (visible && y >= top && y < top + vrows) {
        SetCaretPos(x * cell_w, (y - top) * cell_h + cell_h - caret_h);
        ShowCaret(hwnd);
    } else
        HideCaret(hwnd);
}

static void update_scrollbar(void)
{
    SCROLLINFO si;
    memset(&si, 0, sizeof si);
    si.cbSize = sizeof si;
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    cecon_lock();
    si.nMin = 0;
    si.nMax = cecon_rows() - 1;
    si.nPage = cecon_view_rows();
    si.nPos = cecon_view_top();
    cecon_unlock();
    SetScrollInfo(hwnd, SB_VERT, &si, TRUE);
}

static void refresh(void)
{
    update_scrollbar();
    InvalidateRect(hwnd, NULL, FALSE);
    update_caret();
}

/* ---- clipboard ----------------------------------------------------- */

static int cell_at(int px, int py)
{
    int x = px / cell_w, y = py / cell_h, idx, cols;
    cecon_lock();
    cols = cecon_cols();
    if (x < 0)
        x = 0;
    if (x >= cols)
        x = cols - 1;
    if (y < 0)
        y = 0;
    if (y >= cecon_view_rows())
        y = cecon_view_rows() - 1;
    idx = (cecon_view_top() + y) * cols + x;
    cecon_unlock();
    return idx;
}

static void copy_selection(void)
{
    int a = sel_a < sel_b ? sel_a : sel_b;
    int b = sel_a < sel_b ? sel_b : sel_a;
    int cols, i, n = 0, line_end;
    WCHAR *text;
    HLOCAL mem;

    cecon_lock();
    cols = cecon_cols();
    text = malloc((size_t)(b - a + 1 + 2 * ((b - a) / cols + 2)) * sizeof(WCHAR));
    if (!text) {
        cecon_unlock();
        return;
    }
    for (i = a; i <= b; i++) {
        const CECON_CELL *c = cecon_row(i / cols) + i % cols;
        if (!(c->attr & CECON_TRAIL))
            text[n++] = c->ch ? c->ch : L' ';
        if (i % cols == cols - 1 || i == b) {
            line_end = n;
            while (n > 0 && text[n - 1] == L' ')
                n--;
            if (i != b && line_end > 0) {
                text[n++] = L'\r';
                text[n++] = L'\n';
            }
        }
    }
    cecon_unlock();
    text[n] = 0;
    mem = LocalAlloc(LMEM_FIXED, (n + 1) * sizeof(WCHAR));
    if (mem) {
        memcpy(mem, text, (n + 1) * sizeof(WCHAR));
        if (OpenClipboard(hwnd)) {
            EmptyClipboard();
            if (!SetClipboardData(CF_UNICODETEXT, mem))
                LocalFree(mem);
            CloseClipboard();
        } else
            LocalFree(mem);
    }
    free(text);
}

static WORD vk_for_char(WCHAR c, WORD vk)
{
    switch (c) {
    case L'\r': return VK_RETURN;
    case L'\b': return VK_BACK;
    case L'\t': return VK_TAB;
    case 0x1b: return VK_ESCAPE;
    case L' ': return VK_SPACE;
    }
    if (c >= L'a' && c <= L'z')
        return (WORD)(c - L'a' + 'A');
    if ((c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9'))
        return (WORD)c;
    if (c < 0x20)
        return (WORD)(c + 'A' - 1);     /* Ctrl+letter */
    return vk;
}

static void paste(void)
{
    HANDLE h;
    const WCHAR *p;
    if (!OpenClipboard(hwnd))
        return;
    h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        for (p = (const WCHAR *)h; *p; p++) {
            WCHAR c = *p;
            if (c == L'\n') {
                if (p > (const WCHAR *)h && p[-1] == L'\r')
                    continue;
                c = L'\r';
            }
            cecon_key(vk_for_char(c, 0), c, TRUE, 0);
        }
    }
    CloseClipboard();
}

/* ---- window procedure ---------------------------------------------- */

static DWORD ctrl_state(void)
{
    DWORD s = 0;
    if (GetKeyState(VK_SHIFT) < 0)
        s |= SHIFT_PRESSED;
    if (GetKeyState(VK_CONTROL) < 0)
        s |= LEFT_CTRL_PRESSED;
    if (GetKeyState(VK_MENU) < 0)
        s |= LEFT_ALT_PRESSED;
    return s;
}

static void layout(int w, int h)
{
    int vrows = h / cell_h, top, x, y;
    BOOL visible;
    if (vrows < 1)
        vrows = 1;
    cecon_lock();
    cecon_get_cursor(&x, &y, &visible);
    top = cecon_view_top();
    if (y >= top + vrows)
        top = y - vrows + 1;
    cecon_set_view(top, vrows);
    cecon_unlock();
}

static void clear_selection(void)
{
    if (has_selection) {
        has_selection = FALSE;
        InvalidateRect(hwnd, NULL, FALSE);
    }
}

static LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    static WORD last_vk;

    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        RECT rc;
        HDC dc = BeginPaint(h, &ps);
        GetClientRect(h, &rc);
        draw(dc, rc.right, rc.bottom);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        if (font)
            layout(LOWORD(lp), HIWORD(lp));
        refresh();
        return 0;
    case WM_SETFOCUS:
        caret_h = cell_h / 6 > 2 ? cell_h / 6 : 2;
        CreateCaret(h, NULL, cell_w, caret_h);
        has_caret = TRUE;
        update_caret();
        return 0;
    case WM_KILLFOCUS:
        if (has_caret) {
            DestroyCaret();
            has_caret = FALSE;
        }
        return 0;
    case WM_CECON_UPDATE:
        cecon_lock();
        cecon_update_handled();
        cecon_unlock();
        refresh();
        return 0;
    case WM_CECON_TITLE: {
        WCHAR t[256];
        cecon_lock();
        wcsncpy(t, cecon_title(), 255);
        cecon_unlock();
        t[255] = 0;
        SetWindowTextW(h, t);
        return 0;
    }
    case WM_CECON_EXIT:
        exit_code = (int)wp;
        DestroyWindow(h);
        return 0;
    case WM_VSCROLL: {
        int top, vrows, rows;
        cecon_lock();
        top = cecon_view_top();
        vrows = cecon_view_rows();
        rows = cecon_rows();
        switch (LOWORD(wp)) {
        case SB_LINEUP: top--; break;
        case SB_LINEDOWN: top++; break;
        case SB_PAGEUP: top -= vrows; break;
        case SB_PAGEDOWN: top += vrows; break;
        case SB_TOP: top = 0; break;
        case SB_BOTTOM: top = rows; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: top = (short)HIWORD(wp); break;
        }
        cecon_set_view(top, vrows);
        cecon_unlock();
        refresh();
        return 0;
    }
    case WM_LBUTTONDOWN:
        SetFocus(h);
        SetCapture(h);
        selecting = TRUE;
        has_selection = FALSE;
        sel_a = sel_b = cell_at((short)LOWORD(lp), (short)HIWORD(lp));
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_MOUSEMOVE:
        if (selecting) {
            sel_b = cell_at((short)LOWORD(lp), (short)HIWORD(lp));
            has_selection = sel_b != sel_a;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (selecting) {
            selecting = FALSE;
            ReleaseCapture();
            if (has_selection)
                copy_selection();
        }
        return 0;
    case WM_KEYDOWN:
        clear_selection();
        last_vk = (WORD)wp;
        switch (wp) {
        case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
        case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
        case VK_INSERT: case VK_DELETE:
            cecon_key((WORD)wp, 0, TRUE, ctrl_state());
            return 0;
        case VK_CANCEL:
            cecon_ctrl_event(CTRL_BREAK_EVENT);
            return 0;
        }
        if (wp >= VK_F1 && wp <= VK_F24) {
            cecon_key((WORD)wp, 0, TRUE, ctrl_state());
            return 0;
        }
        break;
    case WM_CHAR: {
        WCHAR c = (WCHAR)wp;
        if (c == 0x16) {        /* Ctrl+V */
            paste();
            return 0;
        }
        if (c == 3 && cecon_processed_input()) {
            cecon_ctrl_event(CTRL_C_EVENT);
            return 0;
        }
        cecon_key(vk_for_char(c, last_vk), c, TRUE, ctrl_state());
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(exit_code);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* ---- startup ------------------------------------------------------- */

static DWORD WINAPI cmd_thread(LPVOID arg)
{
    static const WCHAR *argv[2] = { L"cmd.exe", NULL };
    int code;
    (void)arg;
    code = cecmd_main(1, argv);
    PostMessageW(hwnd, WM_CECON_EXIT, (WPARAM)code, 0);
    return 0;
}

/* Show the software keyboard on devices without a keyboard. */
static void show_sip(void)
{
    HMODULE core = GetModuleHandleW(L"coredll.dll");
    DWORD (WINAPI *kbd_status)(void);
    BOOL (WINAPI *sip_show)(DWORD);
    if (!core)
        return;
    kbd_status = (DWORD (WINAPI *)(void))GetProcAddressW(core, L"GetKeyboardStatus");
    sip_show = (BOOL (WINAPI *)(DWORD))GetProcAddressW(core, L"SipShowIM");
    if (kbd_status && sip_show && !(kbd_status() & 0x0001 /* KBDI_KEYBOARD_PRESENT */))
        sip_show(0x0001 /* SIPF_ON */);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmdline, int show)
{
    WNDCLASSW wc;
    MSG msg;
    RECT rc;
    HANDLE t;
    int cols;
    (void)prev;
    (void)cmdline;

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = NULL;
    wc.hbrBackground = NULL;
    wc.lpszClassName = class_name;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    RegisterClassW(&wc);

    choose_font(GetSystemMetrics(SM_CYSCREEN));
    hwnd = CreateWindowW(class_name, L"Command Prompt",
                         WS_VISIBLE | WS_CAPTION | WS_SYSMENU | WS_VSCROLL,
                         CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                         NULL, NULL, inst, NULL);
    if (!hwnd)
        return 1;
    GetClientRect(hwnd, &rc);
    cols = (int)reg_dword(L"Columns", 0);
    if (cols <= 0)
        cols = rc.right / cell_w;
    cecon_init(hwnd, cols, rc.bottom / cell_h);
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);
    show_sip();

    t = CreateThread(NULL, 1024 * 1024, cmd_thread, NULL,
                     STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t)
        return 1;
    CloseHandle(t);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}
