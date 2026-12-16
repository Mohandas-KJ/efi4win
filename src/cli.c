#include "cli.h"

#include <string.h>

static void print_entry(const boot_entry_t *entry, bool show_ref_tag, FILE *stream)
{
    if (entry->status == BOOT_ENTRY_OK) {
        char marker = entry->load_option.is_active ? '*' : ' ';
        const char *desc = (entry->load_option.description != NULL &&
                            entry->load_option.description[0] != '\0')
                               ? entry->load_option.description
                               : "<no description>";

        fprintf(stream, "Boot%04X%c %s", (unsigned)entry->id, marker, desc);

        if (entry->load_option.is_hidden) {
            fprintf(stream, " [hidden]");
        }

        if (entry->load_option.device_path != NULL &&
            entry->load_option.device_path[0] != '\0') {
            fprintf(stream, "\t%s", entry->load_option.device_path);
        }
    } else if (entry->status == BOOT_ENTRY_NOT_FOUND) {
        fprintf(stream, "Boot%04X  <entry not found in firmware>", (unsigned)entry->id);
    } else if (entry->status == BOOT_ENTRY_PARSE_ERROR) {
        fprintf(
            stream,
            "Boot%04X  <invalid load option: %s>",
            (unsigned)entry->id,
            efi_parse_status_str(entry->parse_status)
        );
    } else {
        char win32_msg[128];
        fw_format_win32_error(entry->win32_err, win32_msg, sizeof(win32_msg));
        fprintf(
            stream,
            "Boot%04X  <read error (%s, Win32 %lu: %s)>",
            (unsigned)entry->id,
            fw_status_str(entry->fw_status),
            (unsigned long)entry->win32_err,
            win32_msg
        );
    }

    if (show_ref_tag) {
        if (entry->is_boot_current && entry->is_boot_next) {
            fprintf(stream, " [BootCurrent, BootNext]");
        } else if (entry->is_boot_current) {
            fprintf(stream, " [BootCurrent]");
        } else if (entry->is_boot_next) {
            fprintf(stream, " [BootNext]");
        }
    }

    fprintf(stream, "\n");
}

bool cli_parse_args(int argc, char *argv[], cli_options_t *out_opts)
{
    if (out_opts == NULL) {
        return false;
    }

    memset(out_opts, 0, sizeof(*out_opts));

    if (argc <= 1) {
        out_opts->action = CLI_ACTION_LIST;
        return true;
    }

    if (argc == 2 && argv != NULL && argv[1] != NULL) {
        if (strcmp(argv[1], "-h") == 0 ||
            strcmp(argv[1], "--help") == 0 ||
            strcmp(argv[1], "/?") == 0) {
            out_opts->action = CLI_ACTION_HELP;
            return true;
        }
    }

    if (argv != NULL && argv[1] != NULL && strcmp(argv[1], "-n") == 0) {
        if (argc < 3 || argv[2] == NULL) {
            out_opts->action = CLI_ACTION_ERROR;
            snprintf(
                out_opts->error_message,
                sizeof(out_opts->error_message),
                "Option -n requires a 4-digit hexadecimal boot identifier (XXXX)"
            );
            return false;
        }

        if (argc > 3) {
            out_opts->action = CLI_ACTION_ERROR;
            snprintf(
                out_opts->error_message,
                sizeof(out_opts->error_message),
                "Unexpected extra argument: %s",
                argv[3] ? argv[3] : ""
            );
            return false;
        }

        if (!efi_parse_boot_id_hex(argv[2], &out_opts->boot_next_id)) {
            out_opts->action = CLI_ACTION_ERROR;
            snprintf(
                out_opts->error_message,
                sizeof(out_opts->error_message),
                "Invalid boot identifier '%s': expected 4 hexadecimal digits (e.g. 0001)",
                argv[2]
            );
            return false;
        }

        out_opts->action = CLI_ACTION_SET_BOOTNEXT;
        return true;
    }

    out_opts->action = CLI_ACTION_ERROR;
    if (argv != NULL && argv[1] != NULL) {
        snprintf(
            out_opts->error_message,
            sizeof(out_opts->error_message),
            "Unexpected or unsupported argument: %s",
            argv[1]
        );
    } else {
        snprintf(
            out_opts->error_message,
            sizeof(out_opts->error_message),
            "Invalid command-line arguments"
        );
    }
    return false;
}

void cli_print_usage(FILE *stream, const char *prog_name)
{
    const char *name = (prog_name != NULL && prog_name[0] != '\0') ? prog_name : "efi4win";
    fprintf(stream, "Usage:\n");
    fprintf(stream, "  %s            Display UEFI boot variables and ordered boot entries\n", name);
    fprintf(stream, "  %s -n XXXX    Set BootNext to 4-digit hex boot entry XXXX\n", name);
    fprintf(stream, "  %s -h|--help  Show this help message\n", name);
}

void cli_print_boot_state(const boot_state_t *state, FILE *stream)
{
    if (state == NULL || stream == NULL) {
        return;
    }

    if (state->has_boot_current) {
        fprintf(stream, "BootCurrent: %04X\n", (unsigned)state->boot_current);
    } else {
        fprintf(stream, "BootCurrent: <not set>\n");
    }

    if (state->has_boot_next) {
        fprintf(stream, "BootNext: %04X\n", (unsigned)state->boot_next);
    } else {
        fprintf(stream, "BootNext: <not set>\n");
    }

    fprintf(stream, "BootOrder: ");
    if (state->boot_order_count == 0u || state->boot_order == NULL) {
        fprintf(stream, "<not set>\n");
    } else {
        for (size_t i = 0u; i < state->boot_order_count; ++i) {
            if (i > 0u) {
                fprintf(stream, ",");
            }
            fprintf(stream, "%04X", (unsigned)state->boot_order[i]);
        }
        fprintf(stream, "\n");
    }

    bool has_extra = false;
    for (size_t i = 0u; i < state->entry_count; ++i) {
        if (state->entries[i].in_boot_order) {
            print_entry(&state->entries[i], false, stream);
        } else {
            has_extra = true;
        }
    }

    if (has_extra) {
        fprintf(stream, "\nReferenced entries not in BootOrder:\n");
        for (size_t i = 0u; i < state->entry_count; ++i) {
            if (!state->entries[i].in_boot_order) {
                print_entry(&state->entries[i], true, stream);
            }
        }
    }
}

void cli_print_error(const boot_error_t *err, FILE *stream)
{
    if (err == NULL || stream == NULL) {
        return;
    }

    if (err->message[0] != '\0') {
        fprintf(stream, "Error: %s\n", err->message);
    } else {
        fprintf(stream, "Error: Operation failed (status %d)\n", (int)err->status);
    }

    if (err->status == BOOT_ERR_PERMISSION) {
        fprintf(
            stream,
            "Hint: Accessing UEFI firmware variables requires the SE_SYSTEM_ENVIRONMENT_NAME "
            "privilege (typically available in an elevated Administrator session).\n"
        );
    }
}
