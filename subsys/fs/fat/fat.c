/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include <pbl/drivers/disk.h>
#include <pbl/fs/fat.h>
#include <pbl/fs/fs.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/time.h>

// clang-format off
#include <ff.h>
#include <diskio.h>
// clang-format on

/* "N:/", the name and its NUL */
#define PATH_SIZE  (3U + PBL_FS_NAME_MAX + 1U)
#define LABEL_SIZE 32U
// Suffixes of the file that replaces another: while written, then complete but not yet renamed
#define WRITE_SUFFIX   "~~"
#define REPLACE_SUFFIX "~"

struct pbl_fs_fat__vol {
  const struct pbl_disk *disk;
  struct pbl_fs_mount *mp;
  struct pbl_disk_listener listener;
  // The medium changed: what the volume holds of it is stale until it is mounted again
  atomic_bool changed;
  FATFS fs;
};

struct pbl_fs_fat__file {
  FIL fil;
  bool replace;
  char name[];
};

static struct pbl_fs_fat__vol s_vols[FF_VOLUMES];
static struct pbl_mutex s_ff_locks[FF_VOLUMES + 1];
static PBL_MUTEX_DEFINE(s_lock);

static int prv_errno(FRESULT res) {
  switch (res) {
    case FR_OK:
      return 0;
    case FR_NO_FILE:
    case FR_NO_PATH:
      return -ENOENT;
    case FR_INVALID_NAME:
    case FR_INVALID_DRIVE:
    case FR_MKFS_ABORTED:
    case FR_INVALID_PARAMETER:
      return -EINVAL;
    case FR_DENIED:
      return -EACCES;
    case FR_EXIST:
      return -EEXIST;
    case FR_INVALID_OBJECT:
      return -EBADF;
    case FR_WRITE_PROTECTED:
      return -EROFS;
    case FR_NOT_ENABLED:
    case FR_NO_FILESYSTEM:
      return -ENODEV;
    case FR_TIMEOUT:
    case FR_LOCKED:
      return -EBUSY;
    case FR_NOT_ENOUGH_CORE:
      return -ENOMEM;
    case FR_TOO_MANY_OPEN_FILES:
      return -EMFILE;
    default:
      return -EIO;
  }
}

static void prv_drive(int vol, char drive[3]) {
  drive[0] = (char)('0' + vol);
  drive[1] = ':';
  drive[2] = '\0';
}

static int prv_vol(const struct pbl_fs_mount *mp) {
  for (int i = 0; i < FF_VOLUMES; i++) {
    if (s_vols[i].mp == mp) {
      return i;
    }
  }

  return -EINVAL;
}

static int prv_path(const struct pbl_fs_mount *mp, const char *name, char path[PATH_SIZE]) {
  int vol = prv_vol(mp);
  if (vol < 0) {
    return vol;
  }

  size_t len = strlen(name);
  if (len > PBL_FS_NAME_MAX) {
    return -ENAMETOOLONG;
  }

  prv_drive(vol, path);
  path[2] = '/';
  memcpy(&path[3], name, len + 1U);

  return 0;
}

static bool prv_sector_size_ok(uint32_t size) {
  return (size >= FF_MIN_SS) && (size <= FF_MAX_SS) && ((size & (size - 1U)) == 0U);
}

static void prv_media_changed(const struct pbl_disk *disk, bool present,
                              struct pbl_disk_listener *listener) {
  struct pbl_fs_fat__vol *vol = PBL_CONTAINER_OF(listener, struct pbl_fs_fat__vol, listener);

  atomic_store(&vol->changed, true);
}

/* Takes a free volume for a disk; s_lock held */
static int prv_claim(const struct pbl_disk *disk) {
  struct pbl_disk_info info;
  int vol = -EBUSY;

  int ret = pbl_disk_get_info(disk, &info);
  if (ret != 0) {
    return ret;
  }

  if (!prv_sector_size_ok(info.sector_size)) {
    return -ENOTSUP;
  }

  for (int i = 0; i < FF_VOLUMES; i++) {
    if (s_vols[i].disk == disk) {
      return -EBUSY;
    }
    if ((s_vols[i].disk == nullptr) && (vol < 0)) {
      vol = i;
    }
  }

  if (vol >= 0) {
    s_vols[vol].disk = disk;
    s_vols[vol].listener.media_changed = prv_media_changed;
    atomic_store(&s_vols[vol].changed, false);
    pbl_disk_add_listener(disk, &s_vols[vol].listener);
  }

  return vol;
}

static void prv_release(int vol) {
  pbl_disk_remove_listener(s_vols[vol].disk, &s_vols[vol].listener);
  s_vols[vol].mp = nullptr;
  s_vols[vol].disk = nullptr;
}

/* Writes zeros from the end of the file to length, where it leaves the position */
static int prv_extend(FIL *fil, FSIZE_t length) {
  static const uint8_t zeros[64];

  FRESULT res = f_lseek(fil, f_size(fil));
  while ((res == FR_OK) && (f_size(fil) < length)) {
    UINT bw;
    res = f_write(fil, zeros, (UINT)PBL_MIN(length - f_size(fil), sizeof(zeros)), &bw);
    if ((res == FR_OK) && (bw == 0U)) {
      return -ENOSPC;
    }
  }

  return prv_errno(res);
}

static FIL *prv_fil(struct pbl_fs_file *file) {
  return &((struct pbl_fs_fat__file *)file->filep)->fil;
}

static int prv_open(struct pbl_fs_file *file, const char *name, uint32_t flags) {
  bool replace = (flags & PBL_FS_O_REPLACE) != 0U;
  char path[PATH_SIZE];
  BYTE mode = 0U;

  int ret = prv_path(file->mp, name, path);
  if (ret < 0) {
    return ret;
  }
  if (strlen(path) + sizeof(REPLACE_SUFFIX) <= sizeof(path)) {
    char aside[PATH_SIZE];

    // A replacement left complete by a reset between removing the file and renaming it
    strcpy(aside, path);
    strcat(aside, REPLACE_SUFFIX);
    if (f_stat(path, nullptr) == FR_NO_FILE && f_stat(aside, nullptr) == FR_OK) {
      (void)f_rename(aside, path);
    }
  }
  if (replace) {
    // Written aside, then renamed over the file when closed
    FRESULT res = f_stat(path, nullptr);

    if (res == FR_NO_FILE && (flags & PBL_FS_O_CREATE) == 0U) {
      return -ENOENT;
    }
    if (res != FR_OK && res != FR_NO_FILE) {
      return prv_errno(res);
    }
    if (strlen(path) + sizeof(WRITE_SUFFIX) > sizeof(path)) {
      return -ENAMETOOLONG;
    }
    strcat(path, WRITE_SUFFIX);
  }

  size_t len = strlen(name);
  struct pbl_fs_fat__file *f = pbl_malloc(sizeof(*f) + len + 1U);
  if (f == nullptr) {
    return -ENOMEM;
  }

  if ((flags & PBL_FS_O_READ) != 0U) {
    mode |= FA_READ;
  }
  if ((flags & PBL_FS_O_WRITE) != 0U) {
    mode |= FA_WRITE;
  }
  if (replace) {
    mode |= FA_CREATE_ALWAYS;
  } else if ((flags & PBL_FS_O_CREATE) != 0U) {
    mode |= FA_OPEN_ALWAYS;
  }

  FRESULT res = f_open(&f->fil, path, mode);
  if (res != FR_OK) {
    pbl_free(f);
    return prv_errno(res);
  }

  memcpy(f->name, name, len + 1U);
  f->replace = replace;
  file->filep = f;
  file->name = f->name;

  return 0;
}

static ssize_t prv_read(struct pbl_fs_file *file, void *buf, size_t len) {
  UINT br;

  FRESULT res = f_read(prv_fil(file), buf, (UINT)len, &br);
  if (res != FR_OK) {
    return prv_errno(res);
  }

  return (ssize_t)br;
}

static ssize_t prv_write(struct pbl_fs_file *file, const void *buf, size_t len) {
  UINT bw;

  FRESULT res = f_write(prv_fil(file), buf, (UINT)len, &bw);
  if (res != FR_OK) {
    return prv_errno(res);
  }

  if ((bw == 0U) && (len != 0U)) {
    return -ENOSPC;
  }

  return (ssize_t)bw;
}

static off_t prv_lseek(struct pbl_fs_file *file, off_t offset, int whence) {
  FIL *fil = prv_fil(file);
  off_t pos;

  switch (whence) {
    case PBL_FS_SEEK_SET:
      pos = offset;
      break;
    case PBL_FS_SEEK_CUR:
      pos = (off_t)f_tell(fil) + offset;
      break;
    case PBL_FS_SEEK_END:
      pos = (off_t)f_size(fil) + offset;
      break;
    default:
      return -EINVAL;
  }

  if (pos < 0) {
    return -EINVAL;
  }

  if ((FSIZE_t)pos > f_size(fil)) {
    if ((file->flags & PBL_FS_O_WRITE) == 0U) {
      return -EINVAL;
    }

    int ret = prv_extend(fil, (FSIZE_t)pos);
    if (ret < 0) {
      return ret;
    }
  }

  FRESULT res = f_lseek(fil, (FSIZE_t)pos);
  if (res != FR_OK) {
    return prv_errno(res);
  }

  return (off_t)f_tell(fil);
}

static off_t prv_tell(struct pbl_fs_file *file) {
  return (off_t)f_tell(prv_fil(file));
}

static off_t prv_size(struct pbl_fs_file *file) {
  return (off_t)f_size(prv_fil(file));
}

static int prv_truncate(struct pbl_fs_file *file, off_t length) {
  FIL *fil = prv_fil(file);
  FSIZE_t pos = f_tell(fil);
  int ret;

  if (length < 0) {
    return -EINVAL;
  }

  if ((FSIZE_t)length > f_size(fil)) {
    ret = prv_extend(fil, (FSIZE_t)length);
  } else {
    FRESULT res = f_lseek(fil, (FSIZE_t)length);
    if (res == FR_OK) {
      res = f_truncate(fil);
    }
    ret = prv_errno(res);
  }

  if (ret < 0) {
    return ret;
  }

  return prv_errno(f_lseek(fil, PBL_MIN(pos, (FSIZE_t)length)));
}

static int prv_sync(struct pbl_fs_file *file) {
  return prv_errno(f_sync(prv_fil(file)));
}

static int prv_rename(struct pbl_fs_mount *mp, const char *from, const char *to);

static int prv_close(struct pbl_fs_file *file) {
  struct pbl_fs_fat__file *f = file->filep;
  FRESULT res = f_close(&f->fil);
  int ret = prv_errno(res);

  if (ret == 0 && f->replace) {
    char from[PBL_FS_NAME_MAX + 1];
    char aside[PBL_FS_NAME_MAX + 1];

    strcpy(from, f->name);
    strcat(from, WRITE_SUFFIX);
    strcpy(aside, f->name);
    strcat(aside, REPLACE_SUFFIX);
    ret = prv_rename(file->mp, from, aside);
    if (ret == 0) {
      ret = prv_rename(file->mp, aside, f->name);
    }
  }

  pbl_free(f);

  return ret;
}

static int prv_discard(struct pbl_fs_file *file) {
  struct pbl_fs_fat__file *f = file->filep;
  char path[PATH_SIZE];
  FRESULT res = f_close(&f->fil);
  int ret = prv_path(file->mp, f->name, path);

  if (ret == 0) {
    strcat(path, WRITE_SUFFIX);
    ret = prv_errno(f_unlink(path));
  }

  pbl_free(f);

  return (res != FR_OK) ? prv_errno(res) : ret;
}

static int prv_opendir(struct pbl_fs_dir *dir, const char *name) {
  char path[PATH_SIZE];

  int ret = prv_path(dir->mp, name, path);
  if (ret < 0) {
    return ret;
  }

  DIR *dp = pbl_malloc(sizeof(*dp));
  if (dp == nullptr) {
    return -ENOMEM;
  }

  FRESULT res = f_opendir(dp, path);
  if (res != FR_OK) {
    pbl_free(dp);
    return prv_errno(res);
  }

  dir->dirp = dp;

  return 0;
}

static void prv_dirent(const FILINFO *fno, struct pbl_fs_dirent *entry) {
  *entry = (struct pbl_fs_dirent){
    .type = ((fno->fattrib & AM_DIR) != 0U) ? PBL_FS_DIR_ENTRY_DIR : PBL_FS_DIR_ENTRY_FILE,
    .size = (size_t)PBL_MIN(fno->fsize, (FSIZE_t)SIZE_MAX),
  };
  strncpy(entry->name, fno->fname, sizeof(entry->name) - 1U);
}

static int prv_readdir(struct pbl_fs_dir *dir, struct pbl_fs_dirent *entry) {
  FILINFO fno;

  FRESULT res = f_readdir(dir->dirp, &fno);
  if (res != FR_OK) {
    return prv_errno(res);
  }

  prv_dirent(&fno, entry);

  return 0;
}

static int prv_closedir(struct pbl_fs_dir *dir) {
  FRESULT res = f_closedir(dir->dirp);

  pbl_free(dir->dirp);

  return prv_errno(res);
}

static int prv_mount(struct pbl_fs_mount *mp) {
  char drive[3];

  if (mp->fs_data == nullptr) {
    return -EINVAL;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  int vol = prv_claim(mp->fs_data);
  if (vol < 0) {
    pbl_mutex_unlock(&s_lock);
    return vol;
  }

  prv_drive(vol, drive);
  FRESULT res = f_mount(&s_vols[vol].fs, drive, 1U);
  if (res != FR_OK) {
    (void)f_mount(nullptr, drive, 0U);
    prv_release(vol);
  } else {
    s_vols[vol].mp = mp;
  }

  pbl_mutex_unlock(&s_lock);

  return prv_errno(res);
}

static int prv_unmount(struct pbl_fs_mount *mp) {
  char drive[3];

  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  int vol = prv_vol(mp);
  if (vol < 0) {
    pbl_mutex_unlock(&s_lock);
    return vol;
  }

  prv_drive(vol, drive);
  FRESULT res = f_mount(nullptr, drive, 0U);
  prv_release(vol);

  pbl_mutex_unlock(&s_lock);

  return prv_errno(res);
}

#if FF_USE_MKFS
static int prv_mkfs(int vol) {
  char drive[3];
  const MKFS_PARM opt = {
    .fmt = FM_FAT | FM_FAT32 | (FF_FS_EXFAT ? FM_EXFAT : 0U) | FM_SFD,
    .n_fat = 2U,
  };

  void *work = pbl_malloc(FF_MAX_SS);
  if (work == nullptr) {
    return -ENOMEM;
  }

  prv_drive(vol, drive);
  FRESULT res = f_mkfs(drive, &opt, work, FF_MAX_SS);

  pbl_free(work);

  return prv_errno(res);
}

static int prv_format(struct pbl_fs_mount *mp) {
  int vol = prv_vol(mp);
  if (vol < 0) {
    return vol;
  }

  return prv_mkfs(vol);
}

static int prv_label(int vol, const char *label) {
  char drive[3];
  char path[LABEL_SIZE];

  size_t len = strlen(label);
  if (len + 3U > sizeof(path)) {
    return -EINVAL;
  }

  prv_drive(vol, path);
  memcpy(&path[2], label, len + 1U);

  prv_drive(vol, drive);
  FRESULT res = f_mount(&s_vols[vol].fs, drive, 0U);
  if (res == FR_OK) {
    res = f_setlabel(path);
    if (res == FR_OK) {
      res = f_mount(nullptr, drive, 0U);
    } else {
      (void)f_mount(nullptr, drive, 0U);
    }
  }

  return prv_errno(res);
}

int pbl_fs_fat_mkfs(const struct pbl_disk *disk, const char *label) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);

  int vol = prv_claim(disk);
  if (vol < 0) {
    pbl_mutex_unlock(&s_lock);
    return vol;
  }

  int ret = prv_mkfs(vol);
  if ((ret == 0) && (label != nullptr)) {
    ret = prv_label(vol, label);
  }

  prv_release(vol);

  pbl_mutex_unlock(&s_lock);

  return ret;
}
#endif

static int prv_unlink(struct pbl_fs_mount *mp, const char *name) {
  char path[PATH_SIZE];

  int ret = prv_path(mp, name, path);
  if (ret < 0) {
    return ret;
  }

  return prv_errno(f_unlink(path));
}

static int prv_rename(struct pbl_fs_mount *mp, const char *from, const char *to) {
  char from_path[PATH_SIZE];
  char to_path[PATH_SIZE];

  int ret = prv_path(mp, from, from_path);
  if (ret < 0) {
    return ret;
  }

  ret = prv_path(mp, to, to_path);
  if (ret < 0) {
    return ret;
  }

  FRESULT res = f_rename(from_path, to_path);
  if (res == FR_EXIST) {
    res = f_unlink(to_path);
    if (res == FR_OK) {
      res = f_rename(from_path, to_path);
    }
  }

  return prv_errno(res);
}

static int prv_mkdir(struct pbl_fs_mount *mp, const char *name) {
  char path[PATH_SIZE];

  int ret = prv_path(mp, name, path);
  if (ret < 0) {
    return ret;
  }

  return prv_errno(f_mkdir(path));
}

static int prv_stat(struct pbl_fs_mount *mp, const char *name, struct pbl_fs_dirent *entry) {
  char path[PATH_SIZE];
  FILINFO fno;

  int ret = prv_path(mp, name, path);
  if (ret < 0) {
    return ret;
  }

  if (*name == '\0') {
    *entry = (struct pbl_fs_dirent){.type = PBL_FS_DIR_ENTRY_DIR};
    return 0;
  }

  FRESULT res = f_stat(path, &fno);
  if (res != FR_OK) {
    return prv_errno(res);
  }

  prv_dirent(&fno, entry);

  return 0;
}

static int prv_statvfs(struct pbl_fs_mount *mp, const char *name, struct pbl_fs_statvfs *stat) {
  char path[PATH_SIZE];
  DWORD free_clusters;
  FATFS *fs;

  int ret = prv_path(mp, "", path);
  if (ret < 0) {
    return ret;
  }

  FRESULT res = f_getfree(path, &free_clusters, &fs);
  if (res != FR_OK) {
    return prv_errno(res);
  }

#if FF_MAX_SS != FF_MIN_SS
  unsigned long cluster = (unsigned long)fs->csize * fs->ssize;
#else
  unsigned long cluster = (unsigned long)fs->csize * FF_MAX_SS;
#endif

  *stat = (struct pbl_fs_statvfs){
    .f_bsize = cluster,
    .f_frsize = cluster,
    .f_blocks = fs->n_fatent - 2U,
    .f_bfree = free_clusters,
  };

  return 0;
}

const struct pbl_fs_ops pbl_fs_fat_ops = {
  .open = prv_open,
  .read = prv_read,
  .write = prv_write,
  .lseek = prv_lseek,
  .tell = prv_tell,
  .size = prv_size,
  .truncate = prv_truncate,
  .sync = prv_sync,
  .close = prv_close,
  .discard = prv_discard,
  .opendir = prv_opendir,
  .readdir = prv_readdir,
  .closedir = prv_closedir,
  .mount = prv_mount,
  .unmount = prv_unmount,
#if FF_USE_MKFS
  .format = prv_format,
#endif
  .unlink = prv_unlink,
  .rename = prv_rename,
  .mkdir = prv_mkdir,
  .stat = prv_stat,
  .statvfs = prv_statvfs,
};

static const struct pbl_disk *prv_disk(BYTE pdrv) {
  return (pdrv < FF_VOLUMES) ? s_vols[pdrv].disk : nullptr;
}

DSTATUS disk_status(BYTE pdrv) {
  const struct pbl_disk *disk = prv_disk(pdrv);
  struct pbl_disk_info info;

  if ((disk == nullptr) || atomic_load(&s_vols[pdrv].changed) ||
      (pbl_disk_get_info(disk, &info) != 0) || !prv_sector_size_ok(info.sector_size)) {
    return STA_NOINIT;
  }

  return info.read_only ? STA_PROTECT : 0U;
}

DSTATUS disk_initialize(BYTE pdrv) {
  if (pdrv < FF_VOLUMES) {
    atomic_store(&s_vols[pdrv].changed, false);
  }

  return disk_status(pdrv);
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
  const struct pbl_disk *disk = prv_disk(pdrv);

  if (disk == nullptr) {
    return RES_NOTRDY;
  }

  return (pbl_disk_read(disk, (uint32_t)sector, count, buff) == 0) ? RES_OK : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count) {
  const struct pbl_disk *disk = prv_disk(pdrv);

  if (disk == nullptr) {
    return RES_NOTRDY;
  }

  int ret = pbl_disk_write(disk, (uint32_t)sector, count, buff);
  if (ret == -EROFS) {
    return RES_WRPRT;
  }

  return (ret == 0) ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
  const struct pbl_disk *disk = prv_disk(pdrv);
  struct pbl_disk_info info;

  if (disk == nullptr) {
    return RES_NOTRDY;
  }

  if (cmd == CTRL_SYNC) {
    return (pbl_disk_sync(disk) == 0) ? RES_OK : RES_ERROR;
  }

  if (pbl_disk_get_info(disk, &info) != 0) {
    return RES_ERROR;
  }

  switch (cmd) {
    case GET_SECTOR_COUNT:
      *(LBA_t *)buff = info.sector_count;
      return RES_OK;
    case GET_SECTOR_SIZE:
      *(WORD *)buff = (WORD)info.sector_size;
      return RES_OK;
    case GET_BLOCK_SIZE:
      /* Unknown */
      *(DWORD *)buff = 1U;
      return RES_OK;
    default:
      return RES_PARERR;
  }
}

#if FF_USE_LFN == 3
void *ff_memalloc(UINT msize) {
  return pbl_malloc(msize);
}

void ff_memfree(void *mblock) {
  pbl_free(mblock);
}
#endif

int ff_mutex_create(int vol) {
  pbl_mutex_init(&s_ff_locks[vol]);

  return 1;
}

void ff_mutex_delete(int vol) {
  pbl_mutex_deinit(&s_ff_locks[vol]);
}

int ff_mutex_take(int vol) {
  return (pbl_mutex_lock(&s_ff_locks[vol], PBL_FOREVER) == 0) ? 1 : 0;
}

void ff_mutex_give(int vol) {
  pbl_mutex_unlock(&s_ff_locks[vol]);
}

DWORD get_fattime(void) {
  time_t now = pbl_realtime();
  struct pbl_tm tm;

  /* FAT dates run from 1980 to 2107 */
  if ((pbl_gmtime_r(&now, &tm) == nullptr) || (tm.tm_year < 80)) {
    return (1UL << 21) | (1UL << 16);
  }

  return ((DWORD)PBL_MIN(tm.tm_year - 80, 127) << 25) | ((DWORD)(tm.tm_mon + 1) << 21) |
         ((DWORD)tm.tm_mday << 16) | ((DWORD)tm.tm_hour << 11) | ((DWORD)tm.tm_min << 5) |
         ((DWORD)tm.tm_sec / 2U);
}
