# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_circular_buffer)

pbl_unit_test(test_list)

pbl_unit_test(test_slist)

pbl_unit_test(test_math)

pbl_unit_test(test_string)

pbl_unit_test(test_math_fixed)

pbl_unit_test(test_uuid)

pbl_unit_test(test_circular_cache)

pbl_unit_test(test_keyed_circular_cache)

pbl_unit_test(test_struct)

pbl_unit_test(test_sort)

pbl_unit_test(test_byteorder)

pbl_unit_test(test_bitops)

pbl_unit_test(test_bits)

pbl_unit_test(test_misc)

pbl_unit_test(test_ratio)

pbl_unit_test(test_base64)

pbl_unit_test(test_buffer)

pbl_unit_test(test_string_list)

pbl_unit_test(test_pstring)

pbl_unit_test(test_generic_attr)

pbl_unit_test(test_stats)

pbl_unit_test(test_ringbuf)

pbl_unit_test(test_shared_cbuf)

pbl_unit_test(test_time)

pbl_unit_test(test_gmtime)

pbl_unit_test(test_mktime)

pbl_unit_test(test_freq_track)

pbl_unit_test(test_hash)

pbl_unit_test(test_utf8)

pbl_unit_test(test_utf8_iterator)

pbl_unit_test(test_bidi)

pbl_unit_test(test_arabic_shaping)

pbl_unit_test(test_order)

pbl_unit_test(test_hpke
  SOURCES
    lib/util/hpke.c
    third_party/mbedtls/mbedtls/library/aes.c
    third_party/mbedtls/mbedtls/library/bignum.c
    third_party/mbedtls/mbedtls/library/bignum_core.c
    third_party/mbedtls/mbedtls/library/constant_time.c
    third_party/mbedtls/mbedtls/library/ecp.c
    third_party/mbedtls/mbedtls/library/ecp_curves.c
    third_party/mbedtls/mbedtls/library/gcm.c
    third_party/mbedtls/mbedtls/library/cipher.c
    third_party/mbedtls/mbedtls/library/cipher_wrap.c
    third_party/mbedtls/mbedtls/library/hkdf.c
    third_party/mbedtls/mbedtls/library/md.c
    third_party/mbedtls/mbedtls/library/platform.c
    third_party/mbedtls/mbedtls/library/platform_util.c
    third_party/mbedtls/mbedtls/library/sha256.c
  DEFINES
    CONFIG_HPKE=1
    "MBEDTLS_CONFIG_FILE=\"pbl_mbedtls_config.h\""
  INCLUDES
    third_party/mbedtls/mbedtls/include
    third_party/mbedtls/include
)
