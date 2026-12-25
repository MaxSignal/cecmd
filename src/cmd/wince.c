/*
 *  WINCE.C - additions to cmd for Windows CE (cecmd).
 *
 *  Copyright (C) 2026 cecmd authors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "precomp.h"

#ifdef UNDER_CE

/*
 * popen() for FOR /F ('command'): Windows CE has no pipes, so the
 * command is run here, with its output going into a temporary file
 * that is then read.
 */
#define MAX_POPEN 8

static struct
{
    FILE *File;
    TCHAR Path[MAX_PATH];
} Popens[MAX_POPEN];

FILE *cecmd_popen(const wchar_t *command, const wchar_t *mode)
{
    TCHAR szDir[MAX_PATH], szPath[MAX_PATH];
    TCHAR szCommand[CMDLINE_LENGTH];
    HANDLE hFile, hOld;
    FILE *f;
    INT i;

    for (i = 0; i < MAX_POPEN && Popens[i].File; i++)
        ;
    if (i == MAX_POPEN || _tcslen(command) >= ARRAYSIZE(szCommand))
        return NULL;
    if (!GetTempPath(ARRAYSIZE(szDir), szDir))
        _tcscpy(szDir, _T("\\Temp\\"));
    CreateDirectory(szDir, NULL);
    if (!GetTempFileName(szDir, _T("cmd"), 0, szPath))
        return NULL;
    hFile = CreateFile(szPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
    {
        DeleteFile(szPath);
        return NULL;
    }

    _tcscpy(szCommand, command);
    hOld = GetHandle(1);
    SetHandle(1, hFile);
    ParseCommandLine(szCommand);
    SetHandle(1, hOld);
    CloseHandle(hFile);

    f = _tfopen(szPath, mode);
    if (!f)
    {
        DeleteFile(szPath);
        return NULL;
    }
    Popens[i].File = f;
    _tcscpy(Popens[i].Path, szPath);
    return f;
}

int cecmd_pclose(FILE *f)
{
    INT i;
    for (i = 0; i < MAX_POPEN; i++)
    {
        if (Popens[i].File == f)
        {
            fclose(f);
            DeleteFile(Popens[i].Path);
            Popens[i].File = NULL;
            return nErrorLevel;
        }
    }
    return -1;
}

#endif /* UNDER_CE */
