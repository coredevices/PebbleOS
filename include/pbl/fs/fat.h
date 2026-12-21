/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/disk.h>
#include <pbl/fs/fs.h>

/**
 * @defgroup fs_fat FAT
 * @ingroup fs
 * @brief FAT12, FAT16, FAT32 and, with @c CONFIG_FATFS_EXFAT, exFAT file systems on disks.
 *
 * A mount takes the disk in struct pbl_fs_mount::fs_data; the disk holds the file system on its
 * own, without a partition table; pbl_fs_mount() fails with @c -ENODEV when it holds none, and
 * with @c -ENOTSUP when its sectors are larger than @c CONFIG_FATFS_MAX_SECTOR_SIZE. Paths below a
 * mount are at most 255 bytes.
 *
 * - Files grow as they are written; the space pbl_fs_truncate() or a seek past the end of a file
 *   opened for writing adds reads as zeros.
 * - @ref PBL_FS_O_REPLACE writes to the name with "~~" after it until the file is closed.
 * - A file open for writing cannot be opened again, removed or renamed (@c -EBUSY).
 * - Renaming over a file removes it first.
 * - Timestamps are UTC.
 * - The host and the device must not use a file system at the same time, such as over USB mass
 *   storage.
 *
 * @code{.c}
 * static struct pbl_fs_mount s_mnt = {
 *   .mnt_point = "/disk",
 *   .ops = &pbl_fs_fat_ops,
 *   .fs_data = (void *)&pbl_disk_ram,
 * };
 *
 * ret = pbl_fs_fat_mkfs(&pbl_disk_ram, "DISK");
 * if (ret == 0) {
 *   ret = pbl_fs_mount(&s_mnt);
 * }
 * @endcode
 * @{
 */

/** @brief FAT format, for struct pbl_fs_mount::ops. */
extern const struct pbl_fs_ops pbl_fs_fat_ops;

/**
 * @brief Create an empty FAT file system on a disk that is not mounted.
 *
 * The type and cluster size follow from the size of the disk. pbl_fs_format() does the same on a
 * mounted disk, without a label. Requires @c CONFIG_FATFS_MKFS.
 *
 * @param disk Disk.
 * @param label Volume label, or NULL for none.
 * @retval -EBUSY The disk is mounted.
 * @retval -EINVAL The disk is too small or too large, or @p label is not a valid label.
 * @retval -ENOTSUP The sectors of the disk are larger than @c CONFIG_FATFS_MAX_SECTOR_SIZE.
 * @retval -EROFS The disk is read-only.
 * @return Other negative errno on failure.
 */
int pbl_fs_fat_mkfs(const struct pbl_disk *disk, const char *label);

/** @} */
