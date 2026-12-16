#include "efi_parser.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EFI_LOAD_OPTION_MIN_SIZE 8u

#define EFI_DP_TYPE_HARDWARE  0x01u
#define EFI_DP_TYPE_ACPI      0x02u
#define EFI_DP_TYPE_MESSAGING 0x03u
#define EFI_DP_TYPE_MEDIA     0x04u
#define EFI_DP_TYPE_BIOS      0x05u
#define EFI_DP_TYPE_END       0x7Fu

#define EFI_DP_END_INSTANCE   0x01u
#define EFI_DP_END_ENTIRE     0xFFu

#define EFI_DP_MEDIA_HD       0x01u
#define EFI_DP_MEDIA_FILEPATH 0x04u
#define EFI_DP_MEDIA_FV_FILE  0x06u

#define EFI_DP_HW_PCI         0x01u
#define EFI_DP_ACPI_NORMAL    0x01u
#define EFI_DP_MSG_USB        0x05u
#define EFI_DP_MSG_MAC        0x0Bu
#define EFI_DP_MSG_SATA       0x12u
#define EFI_DP_MSG_NVME       0x17u

static uint16_t read_u16_raw(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_u32_raw(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint64_t read_u64_raw(const uint8_t *p)
{
    return (uint64_t)p[0] |
           ((uint64_t)p[1] << 8) |
           ((uint64_t)p[2] << 16) |
           ((uint64_t)p[3] << 24) |
           ((uint64_t)p[4] << 32) |
           ((uint64_t)p[5] << 40) |
           ((uint64_t)p[6] << 48) |
           ((uint64_t)p[7] << 56);
}

typedef struct strbuf {
    char *data;
    size_t len;
    size_t cap;
} strbuf_t;

static void strbuf_free(strbuf_t *sb)
{
    free(sb->data);
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
}

static bool strbuf_reserve(strbuf_t *sb, size_t extra)
{
    if (sb->len >= SIZE_MAX - 1u || extra > (SIZE_MAX - 1u) - sb->len) {
        return false;
    }

    size_t needed = sb->len + extra + 1u;
    if (needed <= sb->cap) {
        return true;
    }

    size_t new_cap = (sb->cap == 0u) ? 64u : sb->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }

    char *resized = realloc(sb->data, new_cap);
    if (resized == NULL) {
        return false;
    }
    sb->data = resized;
    sb->cap = new_cap;
    return true;
}

static bool strbuf_append_bytes(strbuf_t *sb, const char *bytes, size_t count)
{
    if (!strbuf_reserve(sb, count)) {
        return false;
    }
    if (count > 0u) {
        memcpy(sb->data + sb->len, bytes, count);
        sb->len += count;
    }
    sb->data[sb->len] = '\0';
    return true;
}

static bool strbuf_append_str(strbuf_t *sb, const char *s)
{
    return strbuf_append_bytes(sb, s, strlen(s));
}

static bool strbuf_append_fmt(strbuf_t *sb, const char *fmt, ...)
{
    va_list ap;
    va_list ap_copy;
    va_start(ap, fmt);
    va_copy(ap_copy, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);

    if (n < 0) {
        va_end(ap_copy);
        return false;
    }

    if (!strbuf_reserve(sb, (size_t)n)) {
        va_end(ap_copy);
        return false;
    }

    vsnprintf(sb->data + sb->len, (size_t)n + 1u, fmt, ap_copy);
    va_end(ap_copy);
    sb->len += (size_t)n;
    return true;
}

static bool append_codepoint_utf8(strbuf_t *sb, uint32_t cp)
{
    char buf[4];
    size_t n = 0u;

    if (cp <= 0x7Fu) {
        buf[0] = (char)cp;
        n = 1u;
    } else if (cp <= 0x7FFu) {
        buf[0] = (char)(0xC0u | (cp >> 6));
        buf[1] = (char)(0x80u | (cp & 0x3Fu));
        n = 2u;
    } else if (cp <= 0xFFFFu) {
        buf[0] = (char)(0xE0u | (cp >> 12));
        buf[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        buf[2] = (char)(0x80u | (cp & 0x3Fu));
        n = 3u;
    } else if (cp <= 0x10FFFFu) {
        buf[0] = (char)(0xF0u | (cp >> 18));
        buf[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        buf[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        buf[3] = (char)(0x80u | (cp & 0x3Fu));
        n = 4u;
    } else {
        return append_codepoint_utf8(sb, 0xFFFDu);
    }

    return strbuf_append_bytes(sb, buf, n);
}

/* Decodes a UTF-16LE byte slice (stopping on NUL if present) into UTF-8. */
static bool decode_utf16le_to_strbuf(const uint8_t *bytes, size_t byte_len, strbuf_t *sb)
{
    if (!strbuf_reserve(sb, 0u)) {
        return false;
    }
    sb->data[sb->len] = '\0';

    size_t i = 0u;
    while (i + 2u <= byte_len) {
        uint16_t u1 = read_u16_raw(bytes + i);
        i += 2u;
        if (u1 == 0u) {
            break;
        }

        if (u1 >= 0xD800u && u1 <= 0xDBFFu) {
            if (i + 2u <= byte_len) {
                uint16_t u2 = read_u16_raw(bytes + i);
                if (u2 >= 0xDC00u && u2 <= 0xDFFFu) {
                    i += 2u;
                    uint32_t cp = 0x10000u + (((uint32_t)(u1 - 0xD800u) << 10) |
                                              (uint32_t)(u2 - 0xDC00u));
                    if (!append_codepoint_utf8(sb, cp)) {
                        return false;
                    }
                    continue;
                }
            }
            if (!append_codepoint_utf8(sb, 0xFFFDu)) {
                return false;
            }
        } else if (u1 >= 0xDC00u && u1 <= 0xDFFFu) {
            if (!append_codepoint_utf8(sb, 0xFFFDu)) {
                return false;
            }
        } else {
            if (!append_codepoint_utf8(sb, (uint32_t)u1)) {
                return false;
            }
        }
    }

    return true;
}

static bool append_efi_guid(strbuf_t *sb, const uint8_t *g)
{
    uint32_t d1 = read_u32_raw(g);
    uint16_t d2 = read_u16_raw(g + 4);
    uint16_t d3 = read_u16_raw(g + 6);
    return strbuf_append_fmt(
        sb,
        "%08" PRIx32 "-%04" PRIx16 "-%04" PRIx16 "-%02x%02x-%02x%02x%02x%02x%02x%02x",
        d1,
        d2,
        d3,
        g[8],
        g[9],
        g[10],
        g[11],
        g[12],
        g[13],
        g[14],
        g[15]
    );
}

static bool format_dp_node(const uint8_t *node, uint16_t node_len, strbuf_t *sb)
{
    uint8_t type = node[0];
    uint8_t subtype = node[1];

    if (type == EFI_DP_TYPE_MEDIA && subtype == EFI_DP_MEDIA_HD && node_len == 42u) {
        uint32_t part_num = read_u32_raw(node + 4);
        uint64_t part_start = read_u64_raw(node + 8);
        uint64_t part_size = read_u64_raw(node + 16);
        uint8_t sig_type = node[41];

        if (sig_type == 0x02u) {
            if (!strbuf_append_fmt(sb, "HD(%" PRIu32 ",GPT,", part_num)) {
                return false;
            }
            if (!append_efi_guid(sb, node + 24)) {
                return false;
            }
            return strbuf_append_fmt(sb, ",0x%" PRIx64 ",0x%" PRIx64 ")", part_start, part_size);
        }
        if (sig_type == 0x01u) {
            uint32_t mbr_sig = read_u32_raw(node + 24);
            return strbuf_append_fmt(
                sb,
                "HD(%" PRIu32 ",MBR,0x%08" PRIx32 ",0x%" PRIx64 ",0x%" PRIx64 ")",
                part_num,
                mbr_sig,
                part_start,
                part_size
            );
        }
        return strbuf_append_fmt(
            sb,
            "HD(%" PRIu32 ",%u,0x%" PRIx64 ",0x%" PRIx64 ")",
            part_num,
            (unsigned)sig_type,
            part_start,
            part_size
        );
    }

    if (type == EFI_DP_TYPE_MEDIA && subtype == EFI_DP_MEDIA_FILEPATH && node_len >= 6u) {
        return decode_utf16le_to_strbuf(node + 4, (size_t)node_len - 4u, sb);
    }

    if (type == EFI_DP_TYPE_MEDIA && subtype == EFI_DP_MEDIA_FV_FILE && node_len == 20u) {
        if (!strbuf_append_str(sb, "FvFile(")) {
            return false;
        }
        if (!append_efi_guid(sb, node + 4)) {
            return false;
        }
        return strbuf_append_str(sb, ")");
    }

    if (type == EFI_DP_TYPE_HARDWARE && subtype == EFI_DP_HW_PCI && node_len == 6u) {
        return strbuf_append_fmt(sb, "Pci(0x%02x,0x%02x)", node[5], node[4]);
    }

    if (type == EFI_DP_TYPE_ACPI && subtype == EFI_DP_ACPI_NORMAL && node_len == 12u) {
        uint32_t hid = read_u32_raw(node + 4);
        uint32_t uid = read_u32_raw(node + 8);
        if (hid == 0x0A0341D0u || hid == 0x0A0841D0u) {
            return strbuf_append_fmt(sb, "PciRoot(0x%" PRIx32 ")", uid);
        }
        return strbuf_append_fmt(sb, "Acpi(0x%08" PRIx32 ",0x%" PRIx32 ")", hid, uid);
    }

    if (type == EFI_DP_TYPE_MESSAGING && subtype == EFI_DP_MSG_USB && node_len == 6u) {
        return strbuf_append_fmt(sb, "USB(0x%x,0x%x)", node[4], node[5]);
    }

    if (type == EFI_DP_TYPE_MESSAGING && subtype == EFI_DP_MSG_SATA && node_len == 10u) {
        uint16_t hba_port = read_u16_raw(node + 4);
        uint16_t pmp_port = read_u16_raw(node + 6);
        uint16_t lun = read_u16_raw(node + 8);
        return strbuf_append_fmt(
            sb,
            "Sata(0x%x,0x%x,0x%x)",
            (unsigned)hba_port,
            (unsigned)pmp_port,
            (unsigned)lun
        );
    }

    if (type == EFI_DP_TYPE_MESSAGING && subtype == EFI_DP_MSG_NVME && node_len == 16u) {
        uint32_t nsid = read_u32_raw(node + 4);
        return strbuf_append_fmt(
            sb,
            "NVMe(0x%" PRIx32 ",%02x-%02x-%02x-%02x-%02x-%02x-%02x-%02x)",
            nsid,
            node[8],
            node[9],
            node[10],
            node[11],
            node[12],
            node[13],
            node[14],
            node[15]
        );
    }

    if (type == EFI_DP_TYPE_MESSAGING && subtype == EFI_DP_MSG_MAC && node_len == 37u) {
        return strbuf_append_fmt(
            sb,
            "MAC(%02x%02x%02x%02x%02x%02x,0x%x)",
            node[4],
            node[5],
            node[6],
            node[7],
            node[8],
            node[9],
            node[36]
        );
    }

    if (type == EFI_DP_TYPE_BIOS && subtype == 0x01u && node_len >= 8u) {
        uint16_t dev_type = read_u16_raw(node + 4);
        return strbuf_append_fmt(sb, "BBS(0x%x)", (unsigned)dev_type);
    }

    return strbuf_append_fmt(sb, "Node(0x%02x,0x%02x)", type, subtype);
}

static bool format_device_path(
    const uint8_t *dp,
    size_t dp_len,
    char **out_str,
    bool *out_valid
)
{
    *out_str = NULL;
    *out_valid = true;

    if (dp_len == 0u) {
        return true;
    }

    strbuf_t sb = {0};
    size_t pos = 0u;
    bool need_slash = false;
    bool need_instance_sep = false;

    while (pos < dp_len) {
        if (dp_len - pos < 4u) {
            *out_valid = false;
            if (!strbuf_append_str(&sb, need_slash ? "/[truncated]" : "[truncated]")) {
                strbuf_free(&sb);
                return false;
            }
            break;
        }

        uint8_t type = dp[pos];
        uint8_t subtype = dp[pos + 1u];
        uint16_t node_len = read_u16_raw(dp + pos + 2u);

        if (node_len < 4u || (size_t)node_len > dp_len - pos) {
            *out_valid = false;
            if (!strbuf_append_str(&sb, need_slash ? "/[invalid-node]" : "[invalid-node]")) {
                strbuf_free(&sb);
                return false;
            }
            break;
        }

        if (type == EFI_DP_TYPE_END && subtype == EFI_DP_END_ENTIRE) {
            break;
        }

        if (type == EFI_DP_TYPE_END && subtype == EFI_DP_END_INSTANCE) {
            need_slash = false;
            need_instance_sep = true;
            pos += (size_t)node_len;
            continue;
        }

        if (need_instance_sep) {
            if (!strbuf_append_str(&sb, ", ")) {
                strbuf_free(&sb);
                return false;
            }
            need_instance_sep = false;
        } else if (need_slash) {
            if (!strbuf_append_str(&sb, "/")) {
                strbuf_free(&sb);
                return false;
            }
        }

        if (!format_dp_node(dp + pos, node_len, &sb)) {
            strbuf_free(&sb);
            return false;
        }

        need_slash = true;
        pos += (size_t)node_len;
    }

    if (sb.data == NULL) {
        if (!strbuf_append_str(&sb, "")) {
            return false;
        }
    }

    *out_str = sb.data;
    return true;
}

bool efi_read_u16_le(const uint8_t *data, size_t size, uint16_t *out)
{
    if (data == NULL || out == NULL || size != 2u) {
        return false;
    }
    *out = read_u16_raw(data);
    return true;
}

bool efi_encode_u16_le(uint16_t value, uint8_t *out, size_t size)
{
    if (out == NULL || size < 2u) {
        return false;
    }
    out[0] = (uint8_t)(value & 0xFFu);
    out[1] = (uint8_t)((value >> 8) & 0xFFu);
    return true;
}

bool efi_parse_boot_id_hex(const char *str, uint16_t *out_id)
{
    if (str == NULL || out_id == NULL) {
        return false;
    }

    uint16_t value = 0u;
    size_t i = 0u;
    for (; i < 4u; ++i) {
        char c = str[i];
        uint16_t digit = 0u;
        if (c >= '0' && c <= '9') {
            digit = (uint16_t)(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = (uint16_t)(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            digit = (uint16_t)(c - 'A' + 10);
        } else {
            return false;
        }
        value = (uint16_t)((value << 4) | digit);
    }

    if (str[4] != '\0') {
        return false;
    }

    *out_id = value;
    return true;
}

efi_parse_status_t efi_parse_boot_order(
    const uint8_t *data,
    size_t size,
    uint16_t **out_ids,
    size_t *out_count
)
{
    if (out_ids == NULL || out_count == NULL) {
        return EFI_PARSE_ERR_INVALID_ARG;
    }
    *out_ids = NULL;
    *out_count = 0u;

    if (size == 0u) {
        return EFI_PARSE_OK;
    }
    if (data == NULL) {
        return EFI_PARSE_ERR_INVALID_ARG;
    }
    if ((size % 2u) != 0u) {
        return EFI_PARSE_ERR_INVALID_LENGTH;
    }

    size_t count = size / 2u;
    if (count > SIZE_MAX / sizeof(uint16_t)) {
        return EFI_PARSE_ERR_OUT_OF_MEMORY;
    }

    uint16_t *ids = malloc(count * sizeof(uint16_t));
    if (ids == NULL) {
        return EFI_PARSE_ERR_OUT_OF_MEMORY;
    }

    for (size_t i = 0u; i < count; ++i) {
        ids[i] = read_u16_raw(data + (i * 2u));
    }

    *out_ids = ids;
    *out_count = count;
    return EFI_PARSE_OK;
}

efi_parse_status_t efi_parse_load_option(
    const uint8_t *data,
    size_t size,
    efi_load_option_t *out
)
{
    if (out == NULL) {
        return EFI_PARSE_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    if (data == NULL) {
        return EFI_PARSE_ERR_INVALID_ARG;
    }
    if (size < EFI_LOAD_OPTION_MIN_SIZE) {
        return EFI_PARSE_ERR_TRUNCATED;
    }

    uint32_t attributes = read_u32_raw(data);
    uint16_t file_path_list_length = read_u16_raw(data + 4u);

    size_t offset = 6u;
    bool found_null = false;
    size_t desc_bytes = 0u;

    while (offset + 2u <= size) {
        uint16_t ch = read_u16_raw(data + offset);
        offset += 2u;
        if (ch == 0u) {
            found_null = true;
            desc_bytes = (offset - 2u) - 6u;
            break;
        }
    }

    if (!found_null) {
        return EFI_PARSE_ERR_UNTERMINATED_DESC;
    }

    if ((size_t)file_path_list_length > size - offset) {
        return EFI_PARSE_ERR_INVALID_FILE_PATH_LEN;
    }

    size_t file_path_offset = offset;
    size_t optional_offset = file_path_offset + (size_t)file_path_list_length;
    size_t optional_size = size - optional_offset;

    strbuf_t desc_sb = {0};
    if (!decode_utf16le_to_strbuf(data + 6u, desc_bytes, &desc_sb)) {
        strbuf_free(&desc_sb);
        return EFI_PARSE_ERR_OUT_OF_MEMORY;
    }

    char *dp_str = NULL;
    bool dp_valid = true;
    if (!format_device_path(
            data + file_path_offset,
            (size_t)file_path_list_length,
            &dp_str,
            &dp_valid
        )) {
        strbuf_free(&desc_sb);
        return EFI_PARSE_ERR_OUT_OF_MEMORY;
    }

    out->attributes = attributes;
    out->file_path_list_length = file_path_list_length;
    out->description = desc_sb.data;
    out->device_path = dp_str;
    out->optional_data_size = optional_size;
    out->is_active = (attributes & EFI_LOAD_OPTION_ACTIVE) != 0u;
    out->is_hidden = (attributes & EFI_LOAD_OPTION_HIDDEN) != 0u;
    out->device_path_valid = dp_valid;

    return EFI_PARSE_OK;
}

void efi_free_load_option(efi_load_option_t *opt)
{
    if (opt == NULL) {
        return;
    }
    free(opt->description);
    free(opt->device_path);
    memset(opt, 0, sizeof(*opt));
}

const char *efi_parse_status_str(efi_parse_status_t status)
{
    switch (status) {
    case EFI_PARSE_OK:
        return "OK";
    case EFI_PARSE_ERR_INVALID_ARG:
        return "Invalid argument";
    case EFI_PARSE_ERR_TRUNCATED:
        return "Load option buffer is truncated";
    case EFI_PARSE_ERR_UNTERMINATED_DESC:
        return "Load option description is not null-terminated";
    case EFI_PARSE_ERR_INVALID_FILE_PATH_LEN:
        return "Load option FilePathListLength exceeds buffer bounds";
    case EFI_PARSE_ERR_INVALID_LENGTH:
        return "Variable buffer length is invalid";
    case EFI_PARSE_ERR_OUT_OF_MEMORY:
        return "Out of memory";
    default:
        return "Unknown parse error";
    }
}
