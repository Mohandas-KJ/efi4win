#include "boot_manager.h"
#include "cli.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <stdio.h>

int main(int argc, char *argv[])
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    cli_options_t opts = {0};
    if (!cli_parse_args(argc, argv, &opts)) {
        fprintf(stderr, "Error: %s\n\n", opts.error_message);
        cli_print_usage(stderr, (argc > 0) ? argv[0] : "efi4win");
        return 1;
    }

    if (opts.action == CLI_ACTION_HELP) {
        cli_print_usage(stdout, (argc > 0) ? argv[0] : "efi4win");
        return 0;
    }

    boot_state_t state = {0};
    boot_error_t err = {0};
    boot_status_t status = BOOT_OK;

    if (opts.action == CLI_ACTION_SET_BOOTNEXT) {
        status = boot_manager_set_boot_next(opts.boot_next_id, &state, &err);
    } else {
        status = boot_manager_get_state(&state, &err);
    }

    if (status != BOOT_OK) {
        cli_print_error(&err, stderr);
        return 1;
    }

    cli_print_boot_state(&state, stdout);
    boot_manager_free_state(&state);
    return 0;
}
