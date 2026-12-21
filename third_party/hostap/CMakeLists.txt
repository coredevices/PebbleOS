# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

set(hostap ${CMAKE_CURRENT_SOURCE_DIR}/hostap)

pbl_include_directories(include)

pbl_library_named(wpa_supplicant)
pbl_library_kind(stlib)
pbl_library_include_directories(
  port/include
  port
  ${hostap}/src
  ${hostap}/src/utils
  ${hostap}/wpa_supplicant
)
pbl_library_compile_options(
  -include ${CMAKE_CURRENT_SOURCE_DIR}/port/include/pbl_hostap.h
  -Wno-unused-parameter
  -Wno-sign-compare
  -Wno-missing-field-initializers
  -Wno-format
  -Wno-unused-variable
  -Wno-unused-but-set-variable
  -Wno-unused-function
)
pbl_library_compile_definitions(
  CONFIG_NO_CONFIG_BLOBS
  CONFIG_NO_CONFIG_WRITE
  CONFIG_NO_RANDOM_POOL
  CONFIG_NO_ROBUST_AV
  CONFIG_NO_RRM
  CONFIG_NO_TKIP
  CONFIG_NO_WMM_AC
  CONFIG_BGSCAN
  CONFIG_BGSCAN_SIMPLE
  CONFIG_ECC
  CONFIG_OWE
  CONFIG_SAE
  CONFIG_SHA256
  CONFIG_SME
  CONFIG_WNM
)
if(NOT CONFIG_WPA_SUPPLICANT_DEBUG)
  pbl_library_compile_definitions(CONFIG_NO_STDOUT_DEBUG CONFIG_NO_WPA_MSG)
endif()

pbl_library_sources(
  port/crypto_mbedtls.c
  port/eloop_pbl.c
  port/os_pbl.c
  port/wpa_pbl.c
  ${hostap}/src/common/dragonfly.c
  ${hostap}/src/common/hw_features_common.c
  ${hostap}/src/common/ieee802_11_common.c
  ${hostap}/src/common/ptksa_cache.c
  ${hostap}/src/common/sae.c
  ${hostap}/src/common/wpa_common.c
  ${hostap}/src/crypto/aes-omac1.c
  ${hostap}/src/crypto/aes-unwrap.c
  ${hostap}/src/crypto/md5.c
  ${hostap}/src/crypto/rc4.c
  ${hostap}/src/crypto/sha1-pbkdf2.c
  ${hostap}/src/crypto/sha1-prf.c
  ${hostap}/src/crypto/sha1.c
  ${hostap}/src/crypto/sha256-kdf.c
  ${hostap}/src/crypto/sha256-prf.c
  ${hostap}/src/crypto/sha256.c
  ${hostap}/src/crypto/sha384-kdf.c
  ${hostap}/src/crypto/sha384-prf.c
  ${hostap}/src/crypto/sha384.c
  ${hostap}/src/crypto/sha512-kdf.c
  ${hostap}/src/crypto/sha512-prf.c
  ${hostap}/src/crypto/sha512.c
  ${hostap}/src/crypto/tls_none.c
  ${hostap}/src/drivers/driver_common.c
  ${hostap}/src/rsn_supp/pmksa_cache.c
  ${hostap}/src/rsn_supp/preauth.c
  ${hostap}/src/rsn_supp/wpa.c
  ${hostap}/src/rsn_supp/wpa_ie.c
  ${hostap}/src/utils/bitfield.c
  ${hostap}/src/utils/common.c
  ${hostap}/src/utils/config.c
  ${hostap}/src/utils/crc32.c
  ${hostap}/src/utils/wpa_debug.c
  ${hostap}/src/utils/wpabuf.c
  ${hostap}/wpa_supplicant/bgscan.c
  ${hostap}/wpa_supplicant/bgscan_simple.c
  ${hostap}/wpa_supplicant/bss.c
  ${hostap}/wpa_supplicant/bssid_ignore.c
  ${hostap}/wpa_supplicant/config.c
  ${hostap}/wpa_supplicant/config_none.c
  ${hostap}/wpa_supplicant/eap_register.c
  ${hostap}/wpa_supplicant/events.c
  ${hostap}/wpa_supplicant/notify.c
  ${hostap}/wpa_supplicant/scan.c
  ${hostap}/wpa_supplicant/sme.c
  ${hostap}/wpa_supplicant/wnm_sta.c
  ${hostap}/wpa_supplicant/twt.c
  ${hostap}/wpa_supplicant/wpa_supplicant.c
  ${hostap}/wpa_supplicant/wpas_glue.c
)
