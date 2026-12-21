/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/console/console.h>
#include <pbl/drivers/disk/ram.h>
#include <pbl/fs/fat.h>
#include <pbl/fs/fs.h>
#include <pbl/net/net.h>

// Saved networks go to a settings file, here on a RAM disk that each reset empties
static struct pbl_fs_mount s_mount = {
  .mnt_point = "/",
  .ops = &pbl_fs_fat_ops,
  .fs_data = (void *)&pbl_disk_ram,
};

int main(void) {
  int ret;

  ret = pbl_fs_fat_mkfs(&pbl_disk_ram, "WIFI");
  if (ret == 0) {
    ret = pbl_fs_mount(&s_mount);
  }
  if (ret != 0) {
    fprintf(stderr, "net: no file system for the saved networks (%d)\n", ret);
    return ret;
  }

  ret = pbl_net_init();
  if (ret != 0) {
    fprintf(stderr, "net: init failed (%d)\n", ret);
    return ret;
  }

  printf("net: started, see the net wifi command\n");
  pbl_console_enable_prompt();

  return 0;
}
