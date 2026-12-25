/* Windows CE port: CJK code page test (from ReactOS cjkcode.h). */
#ifndef CECMD_CJKCODE_H
#define CECMD_CJKCODE_H
#define CP_SHIFTJIS 932
#define CP_HANGUL 949
#define CP_JOHAB 1361
#define CP_GB2312 936
#define CP_BIG5 950
#define IsCJKCodePage(cp) ((cp) == CP_SHIFTJIS || (cp) == CP_HANGUL || \
    (cp) == CP_BIG5 || (cp) == CP_GB2312 || (cp) == CP_JOHAB)
#endif
