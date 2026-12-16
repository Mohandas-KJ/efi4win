#ifndef EFI4WIN_CLI_H
#define EFI4WIN_CLI_H

#include "boot_manager.h"

#include <stdbool.h>
#include <stdio.h>

typedef enum cli_action {
    CLI_ACTION_LIST = 0,
    CLI_ACTION_SET_BOOTNEXT,
    CLI_ACTION_HELP,
    CLI_ACTION_ERROR
} cli_action_t;

typedef struct cli_options {
    cli_action_t action;
    uint16_t boot_next_id;
    char error_message[128];
} cli_options_t;

/* Parses command-line arguments into cli_options_t. */
bool cli_parse_args(int argc, char *argv[], cli_options_t *out_opts);

/* Prints CLI usage information. */
void cli_print_usage(FILE *stream, const char *prog_name);

/* Displays UEFI boot state in efibootmgr-style formatting. */
void cli_print_boot_state(const boot_state_t *state, FILE *stream);

/* Displays a formatted boot manager error message. */
void cli_print_error(const boot_error_t *err, FILE *stream);

#endif /* EFI4WIN_CLI_H */
