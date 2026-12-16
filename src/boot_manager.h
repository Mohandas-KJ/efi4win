#ifndef EFI4WIN_BOOT_MANAGER_H
#define EFI4WIN_BOOT_MANAGER_H

#include "efi_parser.h"
#include "firmware_win32.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum boot_status {
    BOOT_OK = 0,
    BOOT_ERR_INVALID_ARG,
    BOOT_ERR_NOT_UEFI,
    BOOT_ERR_PERMISSION,
    BOOT_ERR_NOT_FOUND,
    BOOT_ERR_FIRMWARE,
    BOOT_ERR_INVALID_DATA,
    BOOT_ERR_VERIFY_FAILED,
    BOOT_ERR_OUT_OF_MEMORY
} boot_status_t;

typedef enum boot_entry_status {
    BOOT_ENTRY_OK = 0,
    BOOT_ENTRY_NOT_FOUND,
    BOOT_ENTRY_PARSE_ERROR,
    BOOT_ENTRY_READ_ERROR
} boot_entry_status_t;

typedef struct boot_entry {
    uint16_t id;
    boot_entry_status_t status;
    fw_status_t fw_status;
    uint32_t win32_err;
    efi_parse_status_t parse_status;
    uint32_t var_attributes;
    efi_load_option_t load_option;
    bool in_boot_order;
    bool is_boot_current;
    bool is_boot_next;
} boot_entry_t;

typedef struct boot_state {
    fw_firmware_type_t firmware_type;
    bool has_boot_current;
    uint16_t boot_current;
    bool has_boot_next;
    uint16_t boot_next;
    uint16_t *boot_order;
    size_t boot_order_count;
    boot_entry_t *entries;
    size_t entry_count;
} boot_state_t;

typedef struct boot_error {
    boot_status_t status;
    fw_status_t fw_status;
    uint32_t win32_err;
    efi_parse_status_t parse_status;
    char message[256];
} boot_error_t;

/* Reads UEFI boot state (BootCurrent, BootNext, BootOrder, and referenced Boot#### entries). */
boot_status_t boot_manager_get_state(boot_state_t *out_state, boot_error_t *out_err);

/* Validates Boot####, sets BootNext without altering BootOrder, and reloads verified state. */
boot_status_t boot_manager_set_boot_next(
    uint16_t target_id,
    boot_state_t *out_state,
    boot_error_t *out_err
);

/* Releases all resources owned by a boot_state_t structure. */
void boot_manager_free_state(boot_state_t *state);

#endif /* EFI4WIN_BOOT_MANAGER_H */
