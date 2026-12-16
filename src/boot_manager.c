#include "boot_manager.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static void set_boot_error(
    boot_error_t *err,
    boot_status_t status,
    fw_status_t fw_status,
    uint32_t win32_err,
    efi_parse_status_t parse_status,
    const char *msg
)
{
    if (err == NULL) {
        return;
    }
    memset(err, 0, sizeof(*err));
    err->status = status;
    err->fw_status = fw_status;
    err->win32_err = win32_err;
    err->parse_status = parse_status;
    if (msg != NULL) {
        snprintf(err->message, sizeof(err->message), "%s", msg);
    }
}

static void set_fw_error(
    boot_error_t *err,
    boot_status_t status,
    fw_status_t fw_status,
    uint32_t win32_err,
    const char *context
)
{
    char win32_msg[160];
    fw_format_win32_error(win32_err, win32_msg, sizeof(win32_msg));

    char full_msg[256];
    if (win32_err != 0u) {
        snprintf(
            full_msg,
            sizeof(full_msg),
            "%s: %s (Win32 error %lu: %s)",
            context,
            fw_status_str(fw_status),
            (unsigned long)win32_err,
            win32_msg
        );
    } else {
        snprintf(full_msg, sizeof(full_msg), "%s: %s", context, fw_status_str(fw_status));
    }

    set_boot_error(err, status, fw_status, win32_err, EFI_PARSE_OK, full_msg);
}

static boot_status_t map_fw_to_boot_status(fw_status_t fw_status)
{
    switch (fw_status) {
    case FW_ERR_PRIVILEGE_NOT_HELD:
    case FW_ERR_ACCESS_DENIED:
        return BOOT_ERR_PERMISSION;
    case FW_ERR_NOT_UEFI:
        return BOOT_ERR_NOT_UEFI;
    case FW_ERR_OUT_OF_MEMORY:
        return BOOT_ERR_OUT_OF_MEMORY;
    default:
        return BOOT_ERR_FIRMWARE;
    }
}

static bool id_in_list(const uint16_t *ids, size_t count, uint16_t target)
{
    for (size_t i = 0u; i < count; ++i) {
        if (ids[i] == target) {
            return true;
        }
    }
    return false;
}

static boot_status_t read_u16_variable(
    const wchar_t *var_name,
    const char *display_name,
    bool *out_present,
    uint16_t *out_value,
    boot_error_t *out_err
)
{
    *out_present = false;
    *out_value = 0u;

    fw_variable_t var = {0};
    uint32_t win32_err = 0u;
    fw_status_t fws = fw_read_global_variable(var_name, &var, &win32_err);

    if (fws == FW_ERR_NOT_FOUND) {
        return BOOT_OK;
    }
    if (fws != FW_OK) {
        char ctx[64];
        snprintf(ctx, sizeof(ctx), "Failed to read %s", display_name);
        set_fw_error(out_err, map_fw_to_boot_status(fws), fws, win32_err, ctx);
        return map_fw_to_boot_status(fws);
    }

    uint16_t value = 0u;
    bool ok = efi_read_u16_le(var.data, var.size, &value);
    size_t actual_size = var.size;
    fw_free_variable(&var);

    if (!ok) {
        char msg[128];
        snprintf(
            msg,
            sizeof(msg),
            "%s has invalid length (%zu bytes; expected 2)",
            display_name,
            actual_size
        );
        set_boot_error(
            out_err,
            BOOT_ERR_INVALID_DATA,
            FW_OK,
            0u,
            EFI_PARSE_ERR_INVALID_LENGTH,
            msg
        );
        return BOOT_ERR_INVALID_DATA;
    }

    *out_present = true;
    *out_value = value;
    return BOOT_OK;
}

static boot_status_t populate_entry(boot_entry_t *entry, boot_error_t *out_err)
{
    wchar_t var_name[16];
    swprintf(
        var_name,
        sizeof(var_name) / sizeof(var_name[0]),
        L"Boot%04X",
        (unsigned)entry->id
    );

    fw_variable_t var = {0};
    uint32_t win32_err = 0u;
    fw_status_t fws = fw_read_global_variable(var_name, &var, &win32_err);

    if (fws == FW_ERR_PRIVILEGE_NOT_HELD || fws == FW_ERR_ACCESS_DENIED) {
        char ctx[64];
        snprintf(ctx, sizeof(ctx), "Failed to read Boot%04X", (unsigned)entry->id);
        set_fw_error(out_err, BOOT_ERR_PERMISSION, fws, win32_err, ctx);
        return BOOT_ERR_PERMISSION;
    }

    if (fws == FW_ERR_OUT_OF_MEMORY) {
        set_boot_error(
            out_err,
            BOOT_ERR_OUT_OF_MEMORY,
            fws,
            win32_err,
            EFI_PARSE_OK,
            "Out of memory reading boot entry"
        );
        return BOOT_ERR_OUT_OF_MEMORY;
    }

    if (fws == FW_ERR_NOT_FOUND) {
        entry->status = BOOT_ENTRY_NOT_FOUND;
        entry->fw_status = fws;
        entry->win32_err = win32_err;
        return BOOT_OK;
    }

    if (fws != FW_OK) {
        entry->status = BOOT_ENTRY_READ_ERROR;
        entry->fw_status = fws;
        entry->win32_err = win32_err;
        return BOOT_OK;
    }

    entry->var_attributes = var.attributes;
    efi_parse_status_t ps = efi_parse_load_option(var.data, var.size, &entry->load_option);
    fw_free_variable(&var);

    if (ps == EFI_PARSE_ERR_OUT_OF_MEMORY) {
        set_boot_error(
            out_err,
            BOOT_ERR_OUT_OF_MEMORY,
            FW_OK,
            0u,
            ps,
            "Out of memory parsing boot entry"
        );
        return BOOT_ERR_OUT_OF_MEMORY;
    }

    if (ps != EFI_PARSE_OK) {
        entry->status = BOOT_ENTRY_PARSE_ERROR;
        entry->parse_status = ps;
        return BOOT_OK;
    }

    entry->status = BOOT_ENTRY_OK;
    return BOOT_OK;
}

static boot_status_t ensure_uefi_and_privilege(
    fw_firmware_type_t *out_fw_type,
    boot_error_t *out_err
)
{
    fw_firmware_type_t fw_type = FW_FIRMWARE_UNKNOWN;
    uint32_t win32_err = 0u;
    fw_status_t fws = fw_detect_firmware_type(&fw_type, &win32_err);
    if (fws != FW_OK) {
        set_fw_error(
            out_err,
            map_fw_to_boot_status(fws),
            fws,
            win32_err,
            "Failed to detect system firmware type"
        );
        return map_fw_to_boot_status(fws);
    }

    if (out_fw_type != NULL) {
        *out_fw_type = fw_type;
    }

    if (fw_type != FW_FIRMWARE_UEFI) {
        const char *kind = (fw_type == FW_FIRMWARE_BIOS) ? "Legacy BIOS" : "Unknown";
        char msg[128];
        snprintf(msg, sizeof(msg), "System firmware is %s; UEFI firmware is required", kind);
        set_boot_error(out_err, BOOT_ERR_NOT_UEFI, FW_ERR_NOT_UEFI, 0u, EFI_PARSE_OK, msg);
        return BOOT_ERR_NOT_UEFI;
    }

    fws = fw_enable_system_env_privilege(&win32_err);
    if (fws != FW_OK) {
        set_fw_error(
            out_err,
            map_fw_to_boot_status(fws),
            fws,
            win32_err,
            "Failed to enable SE_SYSTEM_ENVIRONMENT_NAME privilege"
        );
        return map_fw_to_boot_status(fws);
    }

    return BOOT_OK;
}

boot_status_t boot_manager_get_state(boot_state_t *out_state, boot_error_t *out_err)
{
    if (out_state == NULL) {
        set_boot_error(
            out_err,
            BOOT_ERR_INVALID_ARG,
            FW_ERR_INVALID_ARG,
            0u,
            EFI_PARSE_OK,
            "Invalid output pointer"
        );
        return BOOT_ERR_INVALID_ARG;
    }

    memset(out_state, 0, sizeof(*out_state));
    if (out_err != NULL) {
        memset(out_err, 0, sizeof(*out_err));
    }

    boot_status_t bs = ensure_uefi_and_privilege(&out_state->firmware_type, out_err);
    if (bs != BOOT_OK) {
        return bs;
    }

    uint32_t win32_err = 0u;
    fw_status_t fws = FW_OK;

    bs = read_u16_variable(
        L"BootCurrent",
        "BootCurrent",
        &out_state->has_boot_current,
        &out_state->boot_current,
        out_err
    );
    if (bs != BOOT_OK) {
        boot_manager_free_state(out_state);
        return bs;
    }

    bs = read_u16_variable(
        L"BootNext",
        "BootNext",
        &out_state->has_boot_next,
        &out_state->boot_next,
        out_err
    );
    if (bs != BOOT_OK) {
        boot_manager_free_state(out_state);
        return bs;
    }

    fw_variable_t order_var = {0};
    fws = fw_read_global_variable(L"BootOrder", &order_var, &win32_err);
    if (fws != FW_OK && fws != FW_ERR_NOT_FOUND) {
        set_fw_error(
            out_err,
            map_fw_to_boot_status(fws),
            fws,
            win32_err,
            "Failed to read BootOrder"
        );
        boot_manager_free_state(out_state);
        return map_fw_to_boot_status(fws);
    }

    if (fws == FW_OK) {
        efi_parse_status_t ps = efi_parse_boot_order(
            order_var.data,
            order_var.size,
            &out_state->boot_order,
            &out_state->boot_order_count
        );
        fw_free_variable(&order_var);

        if (ps == EFI_PARSE_ERR_OUT_OF_MEMORY) {
            set_boot_error(
                out_err,
                BOOT_ERR_OUT_OF_MEMORY,
                FW_OK,
                0u,
                ps,
                "Out of memory parsing BootOrder"
            );
            boot_manager_free_state(out_state);
            return BOOT_ERR_OUT_OF_MEMORY;
        }
        if (ps != EFI_PARSE_OK) {
            set_boot_error(
                out_err,
                BOOT_ERR_INVALID_DATA,
                FW_OK,
                0u,
                ps,
                efi_parse_status_str(ps)
            );
            boot_manager_free_state(out_state);
            return BOOT_ERR_INVALID_DATA;
        }
    }

    bool add_current = out_state->has_boot_current &&
                       !id_in_list(
                           out_state->boot_order,
                           out_state->boot_order_count,
                           out_state->boot_current
                       );
    bool add_next = out_state->has_boot_next &&
                    !id_in_list(
                        out_state->boot_order,
                        out_state->boot_order_count,
                        out_state->boot_next
                    ) &&
                    (!add_current || out_state->boot_next != out_state->boot_current);

    size_t total_entries = out_state->boot_order_count +
                           (add_current ? 1u : 0u) +
                           (add_next ? 1u : 0u);

    if (total_entries > 0u) {
        if (total_entries > SIZE_MAX / sizeof(boot_entry_t)) {
            set_boot_error(
                out_err,
                BOOT_ERR_OUT_OF_MEMORY,
                FW_OK,
                0u,
                EFI_PARSE_OK,
                "Too many boot entries"
            );
            boot_manager_free_state(out_state);
            return BOOT_ERR_OUT_OF_MEMORY;
        }

        out_state->entries = calloc(total_entries, sizeof(boot_entry_t));
        if (out_state->entries == NULL) {
            set_boot_error(
                out_err,
                BOOT_ERR_OUT_OF_MEMORY,
                FW_OK,
                0u,
                EFI_PARSE_OK,
                "Out of memory allocating boot entries"
            );
            boot_manager_free_state(out_state);
            return BOOT_ERR_OUT_OF_MEMORY;
        }
        out_state->entry_count = total_entries;

        size_t idx = 0u;
        for (size_t i = 0u; i < out_state->boot_order_count; ++i) {
            uint16_t id = out_state->boot_order[i];
            out_state->entries[idx].id = id;
            out_state->entries[idx].in_boot_order = true;
            out_state->entries[idx].is_boot_current =
                out_state->has_boot_current && (id == out_state->boot_current);
            out_state->entries[idx].is_boot_next =
                out_state->has_boot_next && (id == out_state->boot_next);
            ++idx;
        }

        if (add_current) {
            out_state->entries[idx].id = out_state->boot_current;
            out_state->entries[idx].in_boot_order = false;
            out_state->entries[idx].is_boot_current = true;
            out_state->entries[idx].is_boot_next =
                out_state->has_boot_next && (out_state->boot_next == out_state->boot_current);
            ++idx;
        }

        if (add_next) {
            out_state->entries[idx].id = out_state->boot_next;
            out_state->entries[idx].in_boot_order = false;
            out_state->entries[idx].is_boot_current = false;
            out_state->entries[idx].is_boot_next = true;
            ++idx;
        }

        for (size_t i = 0u; i < out_state->entry_count; ++i) {
            bs = populate_entry(&out_state->entries[i], out_err);
            if (bs != BOOT_OK) {
                boot_manager_free_state(out_state);
                return bs;
            }
        }
    }

    return BOOT_OK;
}

boot_status_t boot_manager_set_boot_next(
    uint16_t target_id,
    boot_state_t *out_state,
    boot_error_t *out_err
)
{
    if (out_state == NULL) {
        set_boot_error(
            out_err,
            BOOT_ERR_INVALID_ARG,
            FW_ERR_INVALID_ARG,
            0u,
            EFI_PARSE_OK,
            "Invalid output pointer"
        );
        return BOOT_ERR_INVALID_ARG;
    }

    memset(out_state, 0, sizeof(*out_state));
    if (out_err != NULL) {
        memset(out_err, 0, sizeof(*out_err));
    }

    boot_status_t bs = ensure_uefi_and_privilege(NULL, out_err);
    if (bs != BOOT_OK) {
        return bs;
    }

    wchar_t var_name[16];
    swprintf(
        var_name,
        sizeof(var_name) / sizeof(var_name[0]),
        L"Boot%04X",
        (unsigned)target_id
    );

    fw_variable_t target_var = {0};
    uint32_t win32_err = 0u;
    fw_status_t fws = fw_read_global_variable(var_name, &target_var, &win32_err);
    if (fws == FW_ERR_NOT_FOUND) {
        char msg[128];
        snprintf(
            msg,
            sizeof(msg),
            "Boot entry Boot%04X does not exist in UEFI firmware",
            (unsigned)target_id
        );
        set_boot_error(out_err, BOOT_ERR_NOT_FOUND, fws, win32_err, EFI_PARSE_OK, msg);
        return BOOT_ERR_NOT_FOUND;
    }
    if (fws != FW_OK) {
        char ctx[64];
        snprintf(ctx, sizeof(ctx), "Failed to read Boot%04X", (unsigned)target_id);
        set_fw_error(out_err, map_fw_to_boot_status(fws), fws, win32_err, ctx);
        return map_fw_to_boot_status(fws);
    }

    efi_load_option_t parsed_opt = {0};
    efi_parse_status_t ps = efi_parse_load_option(target_var.data, target_var.size, &parsed_opt);
    fw_free_variable(&target_var);
    efi_free_load_option(&parsed_opt);

    if (ps == EFI_PARSE_ERR_OUT_OF_MEMORY) {
        set_boot_error(
            out_err,
            BOOT_ERR_OUT_OF_MEMORY,
            FW_OK,
            0u,
            ps,
            "Out of memory validating Boot entry"
        );
        return BOOT_ERR_OUT_OF_MEMORY;
    }
    if (ps != EFI_PARSE_OK) {
        char msg[160];
        snprintf(
            msg,
            sizeof(msg),
            "Boot%04X is not a valid EFI load option (%s)",
            (unsigned)target_id,
            efi_parse_status_str(ps)
        );
        set_boot_error(out_err, BOOT_ERR_INVALID_DATA, FW_OK, 0u, ps, msg);
        return BOOT_ERR_INVALID_DATA;
    }

    uint8_t boot_next_bytes[2] = {0};
    if (!efi_encode_u16_le(target_id, boot_next_bytes, sizeof(boot_next_bytes))) {
        set_boot_error(
            out_err,
            BOOT_ERR_INVALID_ARG,
            FW_ERR_INVALID_ARG,
            0u,
            EFI_PARSE_OK,
            "Failed to encode BootNext value"
        );
        return BOOT_ERR_INVALID_ARG;
    }

    uint32_t write_attrs = FW_ATTR_DEFAULT_BOOT_VAR;
    fw_variable_t existing_next = {0};
    fws = fw_read_global_variable(L"BootNext", &existing_next, &win32_err);
    if (fws == FW_OK) {
        if (existing_next.attributes != 0u) {
            write_attrs = existing_next.attributes;
        }
        fw_free_variable(&existing_next);
    } else if (fws != FW_ERR_NOT_FOUND) {
        set_fw_error(
            out_err,
            map_fw_to_boot_status(fws),
            fws,
            win32_err,
            "Failed to inspect existing BootNext attributes"
        );
        return map_fw_to_boot_status(fws);
    }

    fws = fw_enable_system_env_privilege(&win32_err);
    if (fws != FW_OK) {
        set_fw_error(
            out_err,
            map_fw_to_boot_status(fws),
            fws,
            win32_err,
            "Failed to enable SE_SYSTEM_ENVIRONMENT_NAME privilege before writing BootNext"
        );
        return map_fw_to_boot_status(fws);
    }

    fws = fw_write_global_variable(
        L"BootNext",
        boot_next_bytes,
        sizeof(boot_next_bytes),
        write_attrs,
        &win32_err
    );
    if (fws != FW_OK) {
        set_fw_error(
            out_err,
            map_fw_to_boot_status(fws),
            fws,
            win32_err,
            "Failed to write BootNext"
        );
        return map_fw_to_boot_status(fws);
    }

    bs = boot_manager_get_state(out_state, out_err);
    if (bs != BOOT_OK) {
        return bs;
    }

    if (!out_state->has_boot_next || out_state->boot_next != target_id) {
        char msg[160];
        if (out_state->has_boot_next) {
            snprintf(
                msg,
                sizeof(msg),
                "BootNext read-back verification failed (expected %04X, got %04X)",
                (unsigned)target_id,
                (unsigned)out_state->boot_next
            );
        } else {
            snprintf(
                msg,
                sizeof(msg),
                "BootNext read-back verification failed (expected %04X, variable missing)",
                (unsigned)target_id
            );
        }
        boot_manager_free_state(out_state);
        set_boot_error(out_err, BOOT_ERR_VERIFY_FAILED, FW_OK, 0u, EFI_PARSE_OK, msg);
        return BOOT_ERR_VERIFY_FAILED;
    }

    return BOOT_OK;
}

void boot_manager_free_state(boot_state_t *state)
{
    if (state == NULL) {
        return;
    }
    if (state->entries != NULL) {
        for (size_t i = 0u; i < state->entry_count; ++i) {
            efi_free_load_option(&state->entries[i].load_option);
        }
        free(state->entries);
    }
    free(state->boot_order);
    memset(state, 0, sizeof(*state));
}
