#include "efi_parser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

#define ASSERT_TRUE(cond)                                                     \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            ++g_failures;                                                     \
        }                                                                     \
    } while (0)

#define ASSERT_EQ_U64(expected, actual)                                       \
    do {                                                                      \
        unsigned long long e_ = (unsigned long long)(expected);               \
        unsigned long long a_ = (unsigned long long)(actual);                 \
        if (e_ != a_) {                                                       \
            fprintf(                                                          \
                stderr,                                                       \
                "FAIL %s:%d: expected %llu, got %llu\n",                      \
                __FILE__,                                                     \
                __LINE__,                                                     \
                e_,                                                           \
                a_                                                            \
            );                                                                \
            ++g_failures;                                                     \
        }                                                                     \
    } while (0)

#define ASSERT_STR_EQ(expected, actual)                                       \
    do {                                                                      \
        const char *e_ = (expected);                                          \
        const char *a_ = (actual);                                            \
        if (a_ == NULL || strcmp(e_, a_) != 0) {                              \
            fprintf(                                                          \
                stderr,                                                       \
                "FAIL %s:%d: expected \"%s\", got \"%s\"\n",                  \
                __FILE__,                                                     \
                __LINE__,                                                     \
                e_,                                                           \
                a_ ? a_ : "(null)"                                            \
            );                                                                \
            ++g_failures;                                                     \
        }                                                                     \
    } while (0)

static void test_read_u16_le(void)
{
    const uint8_t buf[2] = {0x0A, 0x01};
    uint16_t val = 0u;
    ASSERT_TRUE(efi_read_u16_le(buf, sizeof(buf), &val));
    ASSERT_EQ_U64(0x010Au, val);

    ASSERT_TRUE(!efi_read_u16_le(NULL, 2u, &val));
    ASSERT_TRUE(!efi_read_u16_le(buf, 2u, NULL));
    ASSERT_TRUE(!efi_read_u16_le(buf, 1u, &val));
    ASSERT_TRUE(!efi_read_u16_le(buf, 3u, &val));
}

static void test_encode_u16_le(void)
{
    uint8_t out[2] = {0};
    ASSERT_TRUE(efi_encode_u16_le(0x1A2Bu, out, sizeof(out)));
    ASSERT_EQ_U64(0x2Bu, out[0]);
    ASSERT_EQ_U64(0x1Au, out[1]);

    uint16_t roundtrip = 0u;
    ASSERT_TRUE(efi_read_u16_le(out, sizeof(out), &roundtrip));
    ASSERT_EQ_U64(0x1A2Bu, roundtrip);

    ASSERT_TRUE(!efi_encode_u16_le(0x0001u, NULL, 2u));
    ASSERT_TRUE(!efi_encode_u16_le(0x0001u, out, 1u));
}

static void test_parse_boot_id_hex(void)
{
    uint16_t id = 0u;

    ASSERT_TRUE(efi_parse_boot_id_hex("0000", &id));
    ASSERT_EQ_U64(0x0000u, id);

    ASSERT_TRUE(efi_parse_boot_id_hex("0001", &id));
    ASSERT_EQ_U64(0x0001u, id);

    ASSERT_TRUE(efi_parse_boot_id_hex("aB3f", &id));
    ASSERT_EQ_U64(0xAB3Fu, id);

    ASSERT_TRUE(efi_parse_boot_id_hex("FFFF", &id));
    ASSERT_EQ_U64(0xFFFFu, id);

    ASSERT_TRUE(!efi_parse_boot_id_hex(NULL, &id));
    ASSERT_TRUE(!efi_parse_boot_id_hex("0001", NULL));
    ASSERT_TRUE(!efi_parse_boot_id_hex("", &id));
    ASSERT_TRUE(!efi_parse_boot_id_hex("001", &id));
    ASSERT_TRUE(!efi_parse_boot_id_hex("00001", &id));
    ASSERT_TRUE(!efi_parse_boot_id_hex("0x01", &id));
    ASSERT_TRUE(!efi_parse_boot_id_hex("000G", &id));
    ASSERT_TRUE(!efi_parse_boot_id_hex(" 001", &id));
}

static void test_parse_boot_order(void)
{
    const uint8_t order_bytes[] = {0x01, 0x00, 0x00, 0x00, 0x0A, 0x00};
    uint16_t *ids = NULL;
    size_t count = 0u;

    ASSERT_EQ_U64(
        EFI_PARSE_OK,
        efi_parse_boot_order(order_bytes, sizeof(order_bytes), &ids, &count)
    );
    ASSERT_EQ_U64(3u, count);
    ASSERT_TRUE(ids != NULL);
    ASSERT_EQ_U64(0x0001u, ids[0]);
    ASSERT_EQ_U64(0x0000u, ids[1]);
    ASSERT_EQ_U64(0x000Au, ids[2]);
    free(ids);

    ids = NULL;
    count = 99u;
    ASSERT_EQ_U64(EFI_PARSE_OK, efi_parse_boot_order(NULL, 0u, &ids, &count));
    ASSERT_EQ_U64(0u, count);
    ASSERT_TRUE(ids == NULL);

    const uint8_t odd_bytes[] = {0x01, 0x00, 0x02};
    ASSERT_EQ_U64(
        EFI_PARSE_ERR_INVALID_LENGTH,
        efi_parse_boot_order(odd_bytes, sizeof(odd_bytes), &ids, &count)
    );
}

static void test_valid_windows_boot_option(void)
{
    /*
     * Synthetic Windows Boot Manager EFI_LOAD_OPTION:
     * - Attributes: 0x00000001 (ACTIVE)
     * - FilePathListLength: 42 (HD GPT) + 26 (FilePath "\EFI\a.efi") + 4 (End) = 72
     * - Description: "Win" (UTF-16LE: 'W', 'i', 'n', NUL = 8 bytes)
     * - OptionalData: 4 bytes (0xDE, 0xAD, 0xBE, 0xEF)
     */
    const uint8_t data[] = {
        /* Attributes = 0x00000001 */
        0x01, 0x00, 0x00, 0x00,
        /* FilePathListLength = 72 (0x0048) */
        0x48, 0x00,
        /* Description = "Win\0" */
        'W', 0x00, 'i', 0x00, 'n', 0x00, 0x00, 0x00,

        /* HD Media Device Path (Type 0x04, SubType 0x01, Length 42 = 0x002A) */
        0x04, 0x01, 0x2A, 0x00,
        0x01, 0x00, 0x00, 0x00,                         /* PartitionNumber = 1 */
        0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* PartitionStart = 0x800 */
        0x00, 0x20, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, /* PartitionSize = 0x32000 */
        /* GUID: 11223344-5566-7788-99aa-bbccddeeff00 */
        0x44, 0x33, 0x22, 0x11,
        0x66, 0x55,
        0x88, 0x77,
        0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x00,
        0x02, /* PartitionFormat = GPT */
        0x02, /* SignatureType = GUID */

        /* FilePath Media Device Path (Type 0x04, SubType 0x04, Length 30 = 4 + 26) */
        /* Wait: "\EFI\win.efi\0" is 13 UTF-16 chars = 26 bytes -> total 30 bytes */
        /* Adjust FilePathListLength? Let's use "\EFI\a.efi\0" = 11 chars = 22 bytes -> total 26 */
        0x04, 0x04, 0x1A, 0x00,
        '\\', 0x00, 'E', 0x00, 'F', 0x00, 'I', 0x00, '\\', 0x00,
        'a', 0x00, '.', 0x00, 'e', 0x00, 'f', 0x00, 'i', 0x00, 0x00, 0x00,

        /* End Entire Device Path (Type 0x7F, SubType 0xFF, Length 4) */
        0x7F, 0xFF, 0x04, 0x00,

        /* OptionalData */
        0xDE, 0xAD, 0xBE, 0xEF
    };

    efi_load_option_t opt = {0};
    efi_parse_status_t st = efi_parse_load_option(data, sizeof(data), &opt);
    ASSERT_EQ_U64(EFI_PARSE_OK, st);
    ASSERT_EQ_U64(EFI_LOAD_OPTION_ACTIVE, opt.attributes);
    ASSERT_TRUE(opt.is_active);
    ASSERT_TRUE(!opt.is_hidden);
    ASSERT_EQ_U64(72u, opt.file_path_list_length);
    ASSERT_EQ_U64(4u, opt.optional_data_size);
    ASSERT_TRUE(opt.device_path_valid);
    ASSERT_STR_EQ("Win", opt.description);
    ASSERT_STR_EQ(
        "HD(1,GPT,11223344-5566-7788-99aa-bbccddeeff00,0x800,0x32000)/\\EFI\\a.efi",
        opt.device_path
    );
    efi_free_load_option(&opt);
}

static void test_minimal_empty_load_option(void)
{
    const uint8_t data[8] = {
        0x08, 0x00, 0x00, 0x00, /* HIDDEN, not ACTIVE */
        0x00, 0x00,             /* FilePathListLength = 0 */
        0x00, 0x00              /* Description = "" */
    };

    efi_load_option_t opt = {0};
    ASSERT_EQ_U64(EFI_PARSE_OK, efi_parse_load_option(data, sizeof(data), &opt));
    ASSERT_TRUE(!opt.is_active);
    ASSERT_TRUE(opt.is_hidden);
    ASSERT_EQ_U64(0u, opt.file_path_list_length);
    ASSERT_EQ_U64(0u, opt.optional_data_size);
    ASSERT_TRUE(opt.device_path_valid);
    ASSERT_STR_EQ("", opt.description);
    ASSERT_TRUE(opt.device_path == NULL);
    efi_free_load_option(&opt);
}

static void test_utf16_decoding_edges(void)
{
    /* Description: "A" + U+00E9 (é) + U+20AC (€) + U+1D11E (D834 DD1E) + lone D800 + NUL */
    const uint8_t data[] = {
        0x01, 0x00, 0x00, 0x00,
        0x00, 0x00,
        'A', 0x00,
        0xE9, 0x00,
        0xAC, 0x20,
        0x34, 0xD8, 0x1E, 0xDD,
        0x00, 0xD8,
        0x00, 0x00
    };

    efi_load_option_t opt = {0};
    ASSERT_EQ_U64(EFI_PARSE_OK, efi_parse_load_option(data, sizeof(data), &opt));
    ASSERT_STR_EQ(
        "A\xC3\xA9\xE2\x82\xAC\xF0\x9D\x84\x9E\xEF\xBF\xBD",
        opt.description
    );
    efi_free_load_option(&opt);
}

static void test_malformed_load_options(void)
{
    efi_load_option_t opt = {0};

    /* Null / truncated */
    ASSERT_EQ_U64(EFI_PARSE_ERR_INVALID_ARG, efi_parse_load_option(NULL, 10u, &opt));
    const uint8_t short_buf[7] = {0};
    ASSERT_EQ_U64(EFI_PARSE_ERR_TRUNCATED, efi_parse_load_option(short_buf, 7u, &opt));

    /* Unterminated description (and odd trailing byte) */
    const uint8_t unterm_buf[] = {
        0x01, 0x00, 0x00, 0x00,
        0x00, 0x00,
        'O', 0x00, 'S'
    };
    ASSERT_EQ_U64(
        EFI_PARSE_ERR_UNTERMINATED_DESC,
        efi_parse_load_option(unterm_buf, sizeof(unterm_buf), &opt)
    );

    /* FilePathListLength exceeds buffer bounds */
    const uint8_t bad_len_buf[] = {
        0x01, 0x00, 0x00, 0x00,
        0x10, 0x00, /* claims 16 bytes, only 4 remain */
        'A', 0x00, 0x00, 0x00,
        0x7F, 0xFF, 0x04, 0x00
    };
    ASSERT_EQ_U64(
        EFI_PARSE_ERR_INVALID_FILE_PATH_LEN,
        efi_parse_load_option(bad_len_buf, sizeof(bad_len_buf), &opt)
    );

    /* Valid outer bounds, truncated device path node inside FilePathList */
    const uint8_t bad_dp_buf[] = {
        0x01, 0x00, 0x00, 0x00,
        0x04, 0x00, /* 4 bytes of device path */
        0x00, 0x00, /* empty description */
        0x04, 0x01, 0x2A, 0x00 /* claims length 42, only 4 bytes in FilePathList */
    };
    ASSERT_EQ_U64(
        EFI_PARSE_OK,
        efi_parse_load_option(bad_dp_buf, sizeof(bad_dp_buf), &opt)
    );
    ASSERT_TRUE(!opt.device_path_valid);
    ASSERT_STR_EQ("[invalid-node]", opt.device_path);
    efi_free_load_option(&opt);
}

int main(void)
{
    test_read_u16_le();
    test_encode_u16_le();
    test_parse_boot_id_hex();
    test_parse_boot_order();
    test_valid_windows_boot_option();
    test_minimal_empty_load_option();
    test_utf16_decoding_edges();
    test_malformed_load_options();

    if (g_failures == 0) {
        printf("All efi_parser tests passed.\n");
        return 0;
    }

    fprintf(stderr, "%d test assertion(s) failed.\n", g_failures);
    return 1;
}
