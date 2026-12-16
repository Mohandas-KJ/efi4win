#include "firmware_win32.h"

#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FW_INITIAL_BUFFER_SIZE 512u
#define FW_MAX_BUFFER_SIZE     (16u * 1024u * 1024u)

static void set_win32_err(uint32_t *out_win32_err, DWORD err)
{
    if (out_win32_err != NULL) {
        *out_win32_err = (uint32_t)err;
    }
}

static fw_status_t map_win32_error(DWORD err)
{
    switch (err) {
    case ERROR_SUCCESS:
        return FW_OK;
    case ERROR_ENVVAR_NOT_FOUND:
        return FW_ERR_NOT_FOUND;
    case ERROR_PRIVILEGE_NOT_HELD:
    case ERROR_NOT_ALL_ASSIGNED:
        return FW_ERR_PRIVILEGE_NOT_HELD;
    case ERROR_ACCESS_DENIED:
        return FW_ERR_ACCESS_DENIED;
    case ERROR_INVALID_FUNCTION:
    case ERROR_NOT_SUPPORTED:
        return FW_ERR_NOT_SUPPORTED;
    case ERROR_OUTOFMEMORY:
    case ERROR_NOT_ENOUGH_MEMORY:
        return FW_ERR_OUT_OF_MEMORY;
    default:
        return FW_ERR_WIN32;
    }
}

fw_status_t fw_detect_firmware_type(
    fw_firmware_type_t *out_type,
    uint32_t *out_win32_err
)
{
    if (out_type == NULL) {
        set_win32_err(out_win32_err, ERROR_INVALID_PARAMETER);
        return FW_ERR_INVALID_ARG;
    }

    *out_type = FW_FIRMWARE_UNKNOWN;
    set_win32_err(out_win32_err, ERROR_SUCCESS);

    FIRMWARE_TYPE ft = FirmwareTypeUnknown;
    SetLastError(ERROR_SUCCESS);
    if (!GetFirmwareType(&ft)) {
        DWORD err = GetLastError();
        set_win32_err(out_win32_err, err);
        return map_win32_error(err);
    }

    switch (ft) {
    case FirmwareTypeUefi:
        *out_type = FW_FIRMWARE_UEFI;
        break;
    case FirmwareTypeBios:
        *out_type = FW_FIRMWARE_BIOS;
        break;
    default:
        *out_type = FW_FIRMWARE_UNKNOWN;
        break;
    }

    return FW_OK;
}

fw_status_t fw_enable_system_env_privilege(uint32_t *out_win32_err)
{
    set_win32_err(out_win32_err, ERROR_SUCCESS);

    HANDLE token = NULL;
    SetLastError(ERROR_SUCCESS);
    if (!OpenProcessToken(
            GetCurrentProcess(),
            TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY,
            &token
        )) {
        DWORD err = GetLastError();
        set_win32_err(out_win32_err, err);
        return map_win32_error(err);
    }

    LUID luid = {0};
    SetLastError(ERROR_SUCCESS);
    if (!LookupPrivilegeValueW(NULL, SE_SYSTEM_ENVIRONMENT_NAME, &luid)) {
        DWORD err = GetLastError();
        CloseHandle(token);
        set_win32_err(out_win32_err, err);
        return map_win32_error(err);
    }

    TOKEN_PRIVILEGES tp = {0};
    tp.PrivilegeCount = 1u;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    SetLastError(ERROR_SUCCESS);
    BOOL ok = AdjustTokenPrivileges(token, FALSE, &tp, (DWORD)sizeof(tp), NULL, NULL);
    DWORD err = GetLastError();
    CloseHandle(token);

    if (!ok) {
        set_win32_err(out_win32_err, err);
        return map_win32_error(err);
    }

    if (err == ERROR_NOT_ALL_ASSIGNED) {
        set_win32_err(out_win32_err, err);
        return FW_ERR_PRIVILEGE_NOT_HELD;
    }

    if (err != ERROR_SUCCESS) {
        set_win32_err(out_win32_err, err);
        return map_win32_error(err);
    }

    return FW_OK;
}

fw_status_t fw_read_global_variable(
    const wchar_t *name,
    fw_variable_t *out_var,
    uint32_t *out_win32_err
)
{
    if (name == NULL || name[0] == L'\0' || out_var == NULL) {
        set_win32_err(out_win32_err, ERROR_INVALID_PARAMETER);
        return FW_ERR_INVALID_ARG;
    }

    memset(out_var, 0, sizeof(*out_var));
    set_win32_err(out_win32_err, ERROR_SUCCESS);

    DWORD cap = FW_INITIAL_BUFFER_SIZE;
    uint8_t *buf = malloc((size_t)cap);
    if (buf == NULL) {
        set_win32_err(out_win32_err, ERROR_OUTOFMEMORY);
        return FW_ERR_OUT_OF_MEMORY;
    }

    for (;;) {
        DWORD attrs = 0;
        SetLastError(ERROR_SUCCESS);
        DWORD bytes = GetFirmwareEnvironmentVariableExW(
            name,
            EFI_GLOBAL_VARIABLE_GUID_W,
            buf,
            cap,
            &attrs
        );
        DWORD err = GetLastError();

        if (bytes > 0u) {
            uint8_t *shrunk = realloc(buf, (size_t)bytes);
            if (shrunk != NULL) {
                buf = shrunk;
            }
            out_var->data = buf;
            out_var->size = (size_t)bytes;
            out_var->attributes = (uint32_t)attrs;
            set_win32_err(out_win32_err, ERROR_SUCCESS);
            return FW_OK;
        }

        if (err == ERROR_SUCCESS) {
            free(buf);
            out_var->data = NULL;
            out_var->size = 0u;
            out_var->attributes = (uint32_t)attrs;
            set_win32_err(out_win32_err, ERROR_SUCCESS);
            return FW_OK;
        }

        if (err == ERROR_INSUFFICIENT_BUFFER) {
            if (cap >= FW_MAX_BUFFER_SIZE) {
                free(buf);
                set_win32_err(out_win32_err, err);
                return FW_ERR_OUT_OF_MEMORY;
            }
            DWORD next_cap = (cap > FW_MAX_BUFFER_SIZE / 2u) ? FW_MAX_BUFFER_SIZE : (cap * 2u);
            uint8_t *grown = realloc(buf, (size_t)next_cap);
            if (grown == NULL) {
                free(buf);
                set_win32_err(out_win32_err, ERROR_OUTOFMEMORY);
                return FW_ERR_OUT_OF_MEMORY;
            }
            buf = grown;
            cap = next_cap;
            continue;
        }

        free(buf);
        set_win32_err(out_win32_err, err);
        return map_win32_error(err);
    }
}

fw_status_t fw_write_global_variable(
    const wchar_t *name,
    const uint8_t *data,
    size_t size,
    uint32_t attributes,
    uint32_t *out_win32_err
)
{
    if (name == NULL || name[0] == L'\0' || data == NULL ||
        size == 0u || size > FW_MAX_BUFFER_SIZE) {
        set_win32_err(out_win32_err, ERROR_INVALID_PARAMETER);
        return FW_ERR_INVALID_ARG;
    }

    set_win32_err(out_win32_err, ERROR_SUCCESS);

    uint8_t *payload = malloc(size);
    if (payload == NULL) {
        set_win32_err(out_win32_err, ERROR_OUTOFMEMORY);
        return FW_ERR_OUT_OF_MEMORY;
    }
    memcpy(payload, data, size);

    SetLastError(ERROR_SUCCESS);
    BOOL ok = SetFirmwareEnvironmentVariableExW(
        name,
        EFI_GLOBAL_VARIABLE_GUID_W,
        payload,
        (DWORD)size,
        (DWORD)attributes
    );
    DWORD err = GetLastError();
    free(payload);

    if (!ok) {
        set_win32_err(out_win32_err, err);
        return map_win32_error(err);
    }

    return FW_OK;
}

void fw_free_variable(fw_variable_t *var)
{
    if (var == NULL) {
        return;
    }
    free(var->data);
    memset(var, 0, sizeof(*var));
}

const char *fw_status_str(fw_status_t status)
{
    switch (status) {
    case FW_OK:
        return "OK";
    case FW_ERR_INVALID_ARG:
        return "Invalid argument";
    case FW_ERR_NOT_UEFI:
        return "System is not booted in UEFI mode";
    case FW_ERR_PRIVILEGE_NOT_HELD:
        return "Required SE_SYSTEM_ENVIRONMENT_NAME privilege is not held";
    case FW_ERR_ACCESS_DENIED:
        return "Access denied while accessing UEFI firmware";
    case FW_ERR_NOT_FOUND:
        return "UEFI variable not found";
    case FW_ERR_NOT_SUPPORTED:
        return "UEFI firmware variable access is not supported";
    case FW_ERR_OUT_OF_MEMORY:
        return "Out of memory";
    case FW_ERR_WIN32:
        return "Windows API error";
    default:
        return "Unknown firmware error";
    }
}

void fw_format_win32_error(uint32_t win32_err, char *buf, size_t buf_size)
{
    if (buf == NULL || buf_size == 0u) {
        return;
    }

    LPWSTR wide_msg = NULL;
    DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER |
                  FORMAT_MESSAGE_FROM_SYSTEM |
                  FORMAT_MESSAGE_IGNORE_INSERTS;

    DWORD wide_len = FormatMessageW(
        flags,
        NULL,
        (DWORD)win32_err,
        MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        (LPWSTR)&wide_msg,
        0u,
        NULL
    );

    if (wide_len == 0u || wide_msg == NULL) {
        snprintf(buf, buf_size, "Win32 error %lu", (unsigned long)win32_err);
        return;
    }

    while (wide_len > 0u &&
           (wide_msg[wide_len - 1u] == L'\r' ||
            wide_msg[wide_len - 1u] == L'\n' ||
            wide_msg[wide_len - 1u] == L' ')) {
        wide_msg[--wide_len] = L'\0';
    }

    int utf8_len = WideCharToMultiByte(
        CP_UTF8,
        0,
        wide_msg,
        -1,
        buf,
        (int)buf_size,
        NULL,
        NULL
    );
    LocalFree(wide_msg);

    if (utf8_len <= 0) {
        snprintf(buf, buf_size, "Win32 error %lu", (unsigned long)win32_err);
    }
}
