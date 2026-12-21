/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/console/console.h>
#include <pbl/net/net.h>

int main(void) {
  int ret;

  ret = pbl_net_init();
  if (ret != 0) {
    fprintf(stderr, "net: init failed (%d)\n", ret);
    return ret;
  }

  printf("net: started, see the net wifi command\n");
  pbl_console_enable_prompt();

  return 0;
}
