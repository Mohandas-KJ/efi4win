#ifndef EFI4WIN_FIRMWARE_WIN32_H
#define EFI4WIN_FIRMWARE_WIN32_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#define EFI_GLOBAL_VARIABLE_GUID_W L"{8BE4DF61-93CA-11D2-AA0D-00E098032B8C}"

#define FW_ATTR_NON_VOLATILE       0x00000001u
#define FW_ATTR_BOOTSERVICE_ACCESS 0x00000002u
#define FW_ATTR_RUNTIME_ACCESS     0x00000004u
#define FW_ATTR_DEFAULT_BOOT_VAR \
    (FW_ATTR_NON_VOLATILE | FW_ATTR_BOOTSERVICE_ACCESS | FW_ATTR_RUNTIME_ACCESS)

typedef enum fw_firmware_type {
    FW_FIRMWARE_UNKNOWN = 0,
    FW_FIRMWARE_BIOS,
    FW_FIRMWARE_UEFI
} fw_firmware_type_t;

typedef enum fw_status {
    FW_OK = 0,
    FW_ERR_INVALID_ARG,
    FW_ERR_NOT_UEFI,
    FW_ERR_PRIVILEGE_NOT_HELD,
    FW_ERR_ACCESS_DENIED,
    FW_ERR_NOT_FOUND,
    FW_ERR_NOT_SUPPORTED,
    FW_ERR_OUT_OF_MEMORY,
    FW_ERR_WIN32
} fw_status_t;

typedef struct fw_variable {
    uint8_t *data;
    size_t size;
    uint32_t attributes;
} fw_variable_t;

/* Detects the active system firmware type using GetFirmwareType(). */
fw_status_t fw_detect_firmware_type(
    fw_firmware_type_t *out_type,
    uint32_t *out_win32_err
);

/* Attempts to enable SE_SYSTEM_ENVIRONMENT_NAME on the current process token. */
fw_status_t fw_enable_system_env_privilege(uint32_t *out_win32_err);

/* Reads a UEFI global variable into a dynamically allocated buffer. */
fw_status_t fw_read_global_variable(
    const wchar_t *name,
    fw_variable_t *out_var,
    uint32_t *out_win32_err
);

/* Writes a non-empty UEFI global variable using SetFirmwareEnvironmentVariableExW(). */
fw_status_t fw_write_global_variable(
    const wchar_t *name,
    const uint8_t *data,
    size_t size,
    uint32_t attributes,
    uint32_t *out_win32_err
);

/* Releases memory held by fw_variable_t. */
void fw_free_variable(fw_variable_t *var);

/* Returns a human-readable description for fw_status_t. */
const char *fw_status_str(fw_status_t status);

/* Formats a Win32 error code message into a UTF-8 buffer. */
void fw_format_win32_error(uint32_t win32_err, char *buf, size_t buf_size);

#endif /* EFI4WIN_FIRMWARE_WIN32_H */
