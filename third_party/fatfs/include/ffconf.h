/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#define FFCONF_DEF 80386

#define FF_FS_READONLY 0
#define FF_FS_MINIMIZE 0
#define FF_USE_FIND    0
#ifdef CONFIG_FATFS_MKFS
#define FF_USE_MKFS 1
#else
#define FF_USE_MKFS 0
#endif
#define FF_USE_FASTSEEK 0
#define FF_USE_EXPAND   0
#define FF_USE_CHMOD    0
#define FF_USE_LABEL    1
#define FF_USE_FORWARD  0
#define FF_USE_STRFUNC  0
#define FF_PRINT_LLI    0
#define FF_PRINT_FLOAT  0
#define FF_STRF_ENCODE  0

#define FF_CODE_PAGE 437
#ifdef CONFIG_FATFS_LFN
/* On the heap */
#define FF_USE_LFN 3
#else
#define FF_USE_LFN 0
#endif
#define FF_MAX_LFN 255
/* UTF-8 */
#define FF_LFN_UNICODE 2
#define FF_LFN_BUF     255
#define FF_SFN_BUF     12
#define FF_FS_RPATH    0
#define FF_PATH_DEPTH  10

#define FF_VOLUMES         CONFIG_FATFS_VOLUMES
#define FF_STR_VOLUME_ID   0
#define FF_MULTI_PARTITION 0
#define FF_MIN_SS          512
#define FF_MAX_SS          CONFIG_FATFS_MAX_SECTOR_SIZE
#define FF_LBA64           0
#define FF_MIN_GPT         0x10000000
#define FF_USE_TRIM        0

#define FF_FS_TINY 0
#ifdef CONFIG_FATFS_EXFAT
#define FF_FS_EXFAT 1
#else
#define FF_FS_EXFAT 0
#endif
#define FF_FS_NORTC    0
#define FF_NORTC_MON   1
#define FF_NORTC_MDAY  1
#define FF_NORTC_YEAR  2026
#define FF_FS_CRTIME   0
#define FF_FS_NOFSINFO 0

#define FF_FS_LOCK      CONFIG_FATFS_OPEN_OBJECTS
#define FF_FS_REENTRANT 1
#define FF_FS_TIMEOUT   1000
