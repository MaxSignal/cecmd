/* Windows CE port: no structured exception handling in GCC; the
   guarded blocks are run unguarded. */
#ifndef CECMD_PSEH2_H
#define CECMD_PSEH2_H
#define _SEH2_TRY {
#define _SEH2_EXCEPT(x) } if (0) {
#define _SEH2_FINALLY } {
#define _SEH2_END }
#define _SEH2_YIELD(x) x
#define _SEH2_LEAVE goto _seh2_leave_unsupported
#define _SEH2_GetExceptionCode() 0
#endif
