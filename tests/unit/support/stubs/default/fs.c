/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/compiler.h>

PBL_WEAK int pbl_fs_unlink(const char *path) {
  return 0;
}

PBL_WEAK off_t pbl_fs_seek(struct pbl_fs_file *file, off_t offset, int whence) {
  return 0;
}

PBL_WEAK ssize_t pbl_fs_read(struct pbl_fs_file *file, void *buf, size_t len) {
  return 0;
}

PBL_WEAK int pbl_fs_stat(const char *path, struct pbl_fs_dirent *entry) {
  return -ENOENT;
}

PBL_WEAK int pbl_fs_open(struct pbl_fs_file *file, const char *path, uint32_t flags) {
  return -ENOENT;
}

PBL_WEAK off_t pbl_fs_size(struct pbl_fs_file *file) {
  return 0;
}

PBL_WEAK int pbl_fs_truncate(struct pbl_fs_file *file, off_t length) {
  return 0;
}

PBL_WEAK int pbl_fs_close(struct pbl_fs_file *file) {
  return 0;
}
