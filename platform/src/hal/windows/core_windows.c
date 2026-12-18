// SPDX-License-Identifier: MIT
// HAL Core implementation for Windows

#include "eai/platform.h"
#include "eai/log.h"
#include <stdio.h>
#include <string.h>

#define LOG_MOD "hal-win-core"

#ifdef _WIN32

#include <windows.h>
#include <winternl.h>

typedef NTSTATUS (WINAPI *RtlGetVersionPtr)(PRTL_OSVERSIONINFOW);

/* ntdll.dll is mapped into every process and never unloaded, so the address
 * of RtlGetVersion is fixed for the process lifetime: look it up once.
 * Concurrent first calls race benignly (each stores the same value). */
static RtlGetVersionPtr win_rtl_get_version(void)
{
    static RtlGetVersionPtr cached;
    RtlGetVersionPtr fn = cached;
    if (!fn) {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (ntdll) {
            fn = (RtlGetVersionPtr)GetProcAddress(ntdll, "RtlGetVersion");
            cached = fn;
        }
    }
    return fn;
}

static eai_status_t win_hal_init(eai_platform_t *plat)
{
    EAI_LOG_INFO(LOG_MOD, "Windows HAL core initialized");
    return EAI_OK;
}

static void win_hal_shutdown(eai_platform_t *plat)
{
    EAI_LOG_INFO(LOG_MOD, "Windows HAL core shut down");
}

static eai_status_t win_hal_get_device_info(eai_platform_t *plat, char *buf, size_t buf_size)
{
    RTL_OSVERSIONINFOW vi;
    memset(&vi, 0, sizeof(vi));
    vi.dwOSVersionInfoSize = sizeof(vi);

    RtlGetVersionPtr fn = win_rtl_get_version();
    if (fn && fn(&vi) == 0) {
        snprintf(buf, buf_size, "Windows %lu.%lu (Build %lu)",
                 (unsigned long)vi.dwMajorVersion,
                 (unsigned long)vi.dwMinorVersion,
                 (unsigned long)vi.dwBuildNumber);
        return EAI_OK;
    }
    snprintf(buf, buf_size, "Windows (version unknown)");
    return EAI_OK;
}

static eai_status_t win_hal_get_os_name(eai_platform_t *plat, char *buf, size_t buf_size)
{
    snprintf(buf, buf_size, "Windows");
    return EAI_OK;
}

static eai_status_t win_hal_get_cpu_temp(eai_platform_t *plat, float *temp_c)
{
    (void)plat; (void)temp_c;
    return EAI_ERR_UNSUPPORTED;
}

static int win_hal_get_cpu_count(eai_platform_t *plat)
{
    /* The processor count is fixed for the process; query it once.
     * dwNumberOfProcessors is never 0, so 0 means "not queried yet". */
    static int cached;
    int n = cached;
    if (n == 0) {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        n = (int)si.dwNumberOfProcessors;
        cached = n;
    }
    return n;
}

const eai_hal_core_ops_t eai_hal_windows_core_ops = {
    .init            = win_hal_init,
    .shutdown        = win_hal_shutdown,
    .get_device_info = win_hal_get_device_info,
    .get_os_name     = win_hal_get_os_name,
    .get_cpu_temp    = win_hal_get_cpu_temp,
    .get_cpu_count   = win_hal_get_cpu_count,
};

#endif /* _WIN32 */
