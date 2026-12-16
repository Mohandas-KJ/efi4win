#ifndef EFI4WIN_EFI_PARSER_H
#define EFI4WIN_EFI_PARSER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EFI_LOAD_OPTION_ACTIVE          0x00000001u
#define EFI_LOAD_OPTION_FORCE_RECONNECT 0x00000002u
#define EFI_LOAD_OPTION_HIDDEN          0x00000008u
#define EFI_LOAD_OPTION_CATEGORY_MASK   0x00001F00u
#define EFI_LOAD_OPTION_CATEGORY_BOOT   0x00000000u
#define EFI_LOAD_OPTION_CATEGORY_APP    0x00000100u

typedef enum efi_parse_status {
    EFI_PARSE_OK = 0,
    EFI_PARSE_ERR_INVALID_ARG,
    EFI_PARSE_ERR_TRUNCATED,
    EFI_PARSE_ERR_UNTERMINATED_DESC,
    EFI_PARSE_ERR_INVALID_FILE_PATH_LEN,
    EFI_PARSE_ERR_INVALID_LENGTH,
    EFI_PARSE_ERR_OUT_OF_MEMORY
} efi_parse_status_t;

typedef struct efi_load_option {
    uint32_t attributes;
    uint16_t file_path_list_length;
    char *description;
    char *device_path;
    size_t optional_data_size;
    bool is_active;
    bool is_hidden;
    bool device_path_valid;
} efi_load_option_t;

/* Reads a 2-byte little-endian unsigned integer from an exact 2-byte buffer. */
bool efi_read_u16_le(const uint8_t *data, size_t size, uint16_t *out);

/* Encodes a 16-bit unsigned integer into a 2-byte little-endian buffer. */
bool efi_encode_u16_le(uint16_t value, uint8_t *out, size_t size);

/* Parses a strict 4-digit hexadecimal boot identifier (XXXX) into uint16_t. */
bool efi_parse_boot_id_hex(const char *str, uint16_t *out_id);

/* Parses a UEFI BootOrder byte buffer (array of little-endian UINT16 IDs). */
efi_parse_status_t efi_parse_boot_order(
    const uint8_t *data,
    size_t size,
    uint16_t **out_ids,
    size_t *out_count
);

/* Parses a raw EFI_LOAD_OPTION binary buffer into a structured representation. */
efi_parse_status_t efi_parse_load_option(
    const uint8_t *data,
    size_t size,
    efi_load_option_t *out
);

/* Releases heap allocations owned by an efi_load_option_t instance. */
void efi_free_load_option(efi_load_option_t *opt);

/* Returns a human-readable string for an efi_parse_status_t code. */
const char *efi_parse_status_str(efi_parse_status_t status);

#endif /* EFI4WIN_EFI_PARSER_H */
