/* Windows CE: no NT native API.  cmd.c only uses it to tell console
   programs from GUI programs, which the CE port does differently. */
#ifndef CECMD_NDK_RTLFUNCS_H
#define CECMD_NDK_RTLFUNCS_H
typedef LONG NTSTATUS;
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#endif
