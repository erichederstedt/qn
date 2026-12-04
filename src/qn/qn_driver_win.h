/* Forced into qn_tcc only. Its pinned tcc_run_free passes run_size to
 * VirtualFree(MEM_RELEASE), which requires zero (otherwise ERROR_INVALID_PARAMETER
 * and the executable mapping leaks). Keep the vendor source untouched and
 * normalize the Win32 call for both success and partial-relocation cleanup. */
#ifndef QN_DRIVER_WIN_H
#define QN_DRIVER_WIN_H

#define WIN32_LEAN_AND_MEAN 1
#include <windows.h>

static inline BOOL WINAPI qn_tcc_virtual_free(LPVOID address, SIZE_T size, DWORD type)
{
    return VirtualFree(address, type == MEM_RELEASE ? 0 : size, type);
}

#define VirtualFree qn_tcc_virtual_free
#endif
