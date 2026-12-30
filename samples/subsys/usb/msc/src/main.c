/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>

#include <pbl/drivers/disk.h>
#include <pbl/usb/msc.h>
#include <pbl/usb/usbd.h>

#ifdef CONFIG_SAMPLE_READ_ONLY
#define READ_ONLY true
#else
#define READ_ONLY false
#endif

#ifdef CONFIG_SAMPLE_DISK_SD_CARD

PBL_USB_MSC_LUN_DEFINE_ROLE(sd, SD_CARD, READ_ONLY);

static void prv_report(void) {
  struct pbl_disk_info info;

  if (pbl_disk_get_info(SD_CARD, &info) != 0) {
    printf("msc: no SD card\n");
    return;
  }

  printf("msc: SD card of %u MiB%s\n",
         (unsigned int)((uint64_t)info.sector_count * info.sector_size / (1024U * 1024U)),
         (READ_ONLY || info.read_only) ? ", read-only" : "");
}

static void prv_media_changed(const struct pbl_disk *disk, bool present,
                              struct pbl_disk_listener *listener) {
  prv_report();
}

static struct pbl_disk_listener s_listener = {
  .media_changed = prv_media_changed,
};

/* The card belongs to the host: the device mounts no file system on it. */
static int prv_disk_init(void) {
  prv_report();
  pbl_disk_add_listener(SD_CARD, &s_listener);

  return 0;
}

#else

#include <pbl/drivers/disk/ram.h>
#include <pbl/fs/fat.h>
#include <pbl/fs/fs.h>

#define README "Hello from PebbleOS!\n"

PBL_USB_MSC_LUN_DEFINE(ram, &pbl_disk_ram, READ_ONLY);

static struct pbl_fs_mount s_mount = {
  .mnt_point = "/disk",
  .ops = &pbl_fs_fat_ops,
  .fs_data = (void *)&pbl_disk_ram,
};

static int prv_write_readme(void) {
  struct pbl_fs_file file;
  ssize_t written;
  int ret;

  ret = pbl_fs_open(&file, "/disk/README.TXT", PBL_FS_O_WRITE | PBL_FS_O_CREATE);
  if (ret < 0) {
    return ret;
  }

  written = pbl_fs_write(&file, README, sizeof(README) - 1U);
  ret = pbl_fs_close(&file);

  return (written < 0) ? (int)written : ret;
}

/* The host owns the disk once it is given over USB, so the device unmounts it first. */
static int prv_format(void) {
  int ret;

  ret = pbl_fs_fat_mkfs(&pbl_disk_ram, "PEBBLEOS");
  if (ret != 0) {
    return ret;
  }

  ret = pbl_fs_mount(&s_mount);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_readme();
  if (ret != 0) {
    (void)pbl_fs_unmount(&s_mount);
    return ret;
  }

  return pbl_fs_unmount(&s_mount);
}

static int prv_disk_init(void) {
  struct pbl_disk_info info;
  int ret;

  ret = pbl_disk_get_info(&pbl_disk_ram, &info);
  if (ret == 0) {
    ret = prv_format();
  }
  if (ret != 0) {
    fprintf(stderr, "msc: formatting the RAM disk failed (%d)\n", ret);
    return ret;
  }
  printf("msc: RAM disk of %u KiB, FAT with README.TXT%s\n",
         (unsigned int)(info.sector_count * info.sector_size / 1024U),
         READ_ONLY ? ", read-only" : "");

  return 0;
}

#endif

int main(void) {
  int ret;

  ret = prv_disk_init();
  if (ret != 0) {
    return ret;
  }

  ret = pbl_usbd_enable();
  if (ret != 0) {
    fprintf(stderr, "msc: USB failed (%d)\n", ret);
    return ret;
  }

  /* The device now serves the host from the controller's interrupt and the system work queue. */
  printf("msc: ready\n");

  return 0;
}
