/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/work.h>
#include <pbl/shell/backend.h>
#include <pbl/shell/shell.h>

#define ESC_NONE  0
#define ESC_START 1
#define ESC_CSI   2
#define ESC_SS3   3

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_shell_cmd, shell_root);
PBL_ITERABLE_SECTION_DECLARE(const struct pbl_shell_subcmd_entry, shell_subcmds);

// A set is a one-entry array without a name, its help naming the set.
static bool prv_is_set(const struct pbl_shell_cmd *subcmd) {
  return subcmd->syntax == nullptr && subcmd->help != nullptr;
}

// @p cmd if its name sorts between those of @p prev and @p next, else @p next.
static const struct pbl_shell_cmd *prv_pick(const struct pbl_shell_cmd *cmd,
                                            const struct pbl_shell_cmd *prev,
                                            const struct pbl_shell_cmd *next) {
  if (prev != nullptr && strcmp(cmd->syntax, prev->syntax) <= 0) {
    return next;
  }
  if (next != nullptr && strcmp(cmd->syntax, next->syntax) >= 0) {
    return next;
  }
  return cmd;
}

// The command of a level after @p prev, or its first one if @p prev is NULL. Commands gathered
// from many files come in name order, whatever order the linker left them in.
static const struct pbl_shell_cmd *prv_next(const struct pbl_shell_cmd *parent,
                                            const struct pbl_shell_cmd *prev) {
  const struct pbl_shell_cmd *next = nullptr;
  const struct pbl_shell_cmd *subcmd;

  if (parent == nullptr) {
    PBL_ITERABLE_SECTION_FOREACH(const struct pbl_shell_cmd, shell_root, cmd) {
      next = prv_pick(cmd, prev, next);
    }
    return next;
  }

  subcmd = parent->subcmd;
  if (subcmd == nullptr) {
    return nullptr;
  }

  if (!prv_is_set(subcmd)) {
    next = (prev == nullptr) ? subcmd : prev + 1;
    return (next->syntax != nullptr) ? next : nullptr;
  }

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_shell_subcmd_entry, shell_subcmds, e) {
    if (strcmp(e->set, subcmd->help) == 0) {
      next = prv_pick(&e->cmd, prev, next);
    }
  }
  return next;
}

static const struct pbl_shell_cmd *prv_find(const struct pbl_shell_cmd *parent, const char *name) {
  const struct pbl_shell_cmd *cmd;

  for (cmd = prv_next(parent, nullptr); cmd != nullptr; cmd = prv_next(parent, cmd)) {
    if (strcmp(cmd->syntax, name) == 0) {
      return cmd;
    }
  }

  return nullptr;
}

static void prv_write(const struct pbl_shell *sh, const char *data, size_t len) {
  sh->api->write(sh, data, len);
}

static void prv_puts(const struct pbl_shell *sh, const char *str) {
  prv_write(sh, str, strlen(str));
}

void pbl_shell_vfprintf(const struct pbl_shell *sh, const char *fmt, va_list args) {
  char buf[CONFIG_SHELL_PRINTF_BUFF_SIZE];
  int len;

  len = vsnprintf(buf, sizeof(buf), fmt, args);
  if (len <= 0) {
    return;
  }

  prv_write(sh, buf, ((size_t)len < sizeof(buf)) ? (size_t)len : sizeof(buf) - 1);
}

void pbl_shell_fprintf(const struct pbl_shell *sh, const char *fmt, ...) {
  va_list args;

  va_start(args, fmt);
  pbl_shell_vfprintf(sh, fmt, args);
  va_end(args);
}

static void prv_vprintln(const struct pbl_shell *sh, const char *prefix, const char *fmt,
                         va_list args) {
  char buf[CONFIG_SHELL_PRINTF_BUFF_SIZE];
  size_t pos = strlen(prefix);
  size_t space = sizeof(buf) - pos - 2U;
  int len;

  memcpy(buf, prefix, pos);
  len = vsnprintf(&buf[pos], space, fmt, args);
  if (len > 0) {
    pos += ((size_t)len < space) ? (size_t)len : space - 1U;
  }
  buf[pos++] = '\r';
  buf[pos++] = '\n';

  prv_write(sh, buf, pos);
}

void pbl_shell_print(const struct pbl_shell *sh, const char *fmt, ...) {
  va_list args;

  va_start(args, fmt);
  prv_vprintln(sh, "", fmt, args);
  va_end(args);
}

void pbl_shell_error(const struct pbl_shell *sh, const char *fmt, ...) {
  va_list args;

  va_start(args, fmt);
  prv_vprintln(sh, "error: ", fmt, args);
  va_end(args);
}

void pbl_shell_hexdump(const struct pbl_shell *sh, const void *data, size_t len) {
  const uint8_t *bytes = data;

  for (size_t off = 0; off < len; off += 16) {
    char ascii[17];
    size_t n = ((len - off) < 16) ? (len - off) : 16;

    pbl_shell_fprintf(sh, "%08x:", (unsigned int)off);
    for (size_t i = 0; i < 16; i++) {
      if (i < n) {
        pbl_shell_fprintf(sh, " %02x", bytes[off + i]);
        ascii[i] = (bytes[off + i] >= 0x20 && bytes[off + i] < 0x7f) ? bytes[off + i] : '.';
      } else {
        prv_puts(sh, "   ");
        ascii[i] = ' ';
      }
    }
    ascii[16] = '\0';
    pbl_shell_print(sh, "  %s", ascii);
  }
}

static void prv_print_level(const struct pbl_shell *sh, const struct pbl_shell_cmd *parent) {
  const struct pbl_shell_cmd *cmd;
  int width = 0;

  for (cmd = prv_next(parent, nullptr); cmd != nullptr; cmd = prv_next(parent, cmd)) {
    int len = strlen(cmd->syntax);
    if (len > width) {
      width = len;
    }
  }

  for (cmd = prv_next(parent, nullptr); cmd != nullptr; cmd = prv_next(parent, cmd)) {
    pbl_shell_print(sh, "  %-*s  %s", width, cmd->syntax, cmd->help ? cmd->help : "");
  }
}

void pbl_shell_help(const struct pbl_shell *sh, const struct pbl_shell_cmd *cmd) {
  if (cmd->help != nullptr) {
    pbl_shell_print(sh, "%s - %s", cmd->syntax, cmd->help);
  } else {
    pbl_shell_print(sh, "%s", cmd->syntax);
  }

  if (cmd->subcmd != nullptr) {
    pbl_shell_print(sh, "Subcommands:");
    prv_print_level(sh, cmd);
  }
}

static size_t prv_tokenize(char *line, char **argv, size_t max) {
  char *r = line;
  size_t argc = 0;

  while (*r != '\0') {
    char *w;
    bool quoted = false;

    while (*r == ' ' || *r == '\t') {
      r++;
    }
    if (*r == '\0') {
      break;
    }
    if (argc == max) {
      return max + 1;
    }

    argv[argc++] = w = r;
    while (*r != '\0' && (quoted || (*r != ' ' && *r != '\t'))) {
      if (*r == '"') {
        quoted = !quoted;
        r++;
        continue;
      }
      *w++ = *r++;
    }
    if (*r != '\0') {
      r++;
    }
    *w = '\0';
  }

  return argc;
}

static int prv_execute(const struct pbl_shell *sh) {
  struct pbl_shell_ctx *ctx = sh->ctx;
  const struct pbl_shell_cmd *cmd;
  char *argv[CONFIG_SHELL_ARGC_MAX + 1];
  char **args = argv;
  size_t argc;

  ctx->line[ctx->len] = '\0';
  argc = prv_tokenize(ctx->line, argv, CONFIG_SHELL_ARGC_MAX);
  if (argc == 0) {
    return 0;
  }
  if (argc > CONFIG_SHELL_ARGC_MAX) {
    pbl_shell_error(sh, "too many arguments");
    return -E2BIG;
  }

  cmd = prv_find(nullptr, argv[0]);
  if (cmd == nullptr) {
    pbl_shell_error(sh, "%s: command not found, try 'help'", argv[0]);
    return -ENOEXEC;
  }

  while (argc > 1 && cmd->subcmd != nullptr) {
    const struct pbl_shell_cmd *sub = prv_find(cmd, args[1]);
    if (sub == nullptr) {
      break;
    }
    cmd = sub;
    args++;
    argc--;
  }

  if (argc > 1 && (strcmp(args[1], "-h") == 0 || strcmp(args[1], "--help") == 0)) {
    pbl_shell_help(sh, cmd);
    return 0;
  }

  if (cmd->handler == nullptr) {
    if (argc > 1) {
      pbl_shell_error(sh, "%s: unknown subcommand '%s'", args[0], args[1]);
    }
    pbl_shell_help(sh, cmd);
    return (argc > 1) ? -EINVAL : 0;
  }

  if (cmd->mandatory != 0 && (argc < cmd->mandatory || (cmd->optional != PBL_SHELL_OPT_ARG_MAX &&
                                                        argc > cmd->mandatory + cmd->optional))) {
    pbl_shell_error(sh, "%s: wrong parameter count", args[0]);
    pbl_shell_help(sh, cmd);
    return -EINVAL;
  }

  args[argc] = nullptr;
  return cmd->handler(sh, argc, args);
}

static void prv_lock(const struct pbl_shell *sh) {
  if (sh->api->lock != nullptr) {
    sh->api->lock(sh);
  }
}

static void prv_unlock(const struct pbl_shell *sh) {
  if (sh->api->unlock != nullptr) {
    sh->api->unlock(sh);
  }
}

static void prv_print_prompt(const struct pbl_shell *sh) {
  prv_puts(sh, sh->prompt);
}

static void prv_rx_process(void *data);

static void prv_finish(const struct pbl_shell *sh, int ret) {
  struct pbl_shell_ctx *ctx = sh->ctx;

  prv_lock(sh);
  ctx->len = 0;
  ctx->busy = false;

  if (sh->api->done != nullptr) {
    sh->api->done(sh, ret);
  }

  if (sh->prompt != nullptr && ctx->active) {
    prv_print_prompt(sh);
  }
  prv_unlock(sh);

  if (sh->prompt != nullptr && ctx->active) {
    if (ctx->rx_head != ctx->rx_tail && !ctx->rx_scheduled) {
      ctx->rx_scheduled = true;
      if (!pbl_sys_work_call(prv_rx_process, (void *)sh)) {
        ctx->rx_scheduled = false;
      }
    }
  }
}

static void prv_run(const struct pbl_shell *sh) {
  int ret;

  sh->ctx->busy = true;
  ret = prv_execute(sh);
  if (ret != -EINPROGRESS) {
    prv_finish(sh, ret);
  }
}

void pbl_shell_cmd_done(const struct pbl_shell *sh, int ret) {
  prv_finish(sh, ret);
}

bool pbl_shell_is_busy(const struct pbl_shell *sh) {
  return sh->ctx->busy;
}

static void prv_line_run(void *data) {
  prv_run(data);
}

int pbl_shell_execute_line(const struct pbl_shell *sh, const char *line, size_t len) {
  struct pbl_shell_ctx *ctx = sh->ctx;

  if (ctx->busy) {
    return -EBUSY;
  }
  if (len > CONFIG_SHELL_CMD_BUFF_SIZE) {
    return -ENOSPC;
  }

  ctx->busy = true;
  memcpy(ctx->line, line, len);
  ctx->len = len;

  if (!pbl_sys_work_call(prv_line_run, (void *)sh)) {
    ctx->busy = false;
    return -ENOMEM;
  }

  return 0;
}

static void prv_append(const struct pbl_shell *sh, const char *str, size_t len) {
  struct pbl_shell_ctx *ctx = sh->ctx;

  for (size_t i = 0; i < len; i++) {
    if (ctx->len >= CONFIG_SHELL_CMD_BUFF_SIZE) {
      prv_puts(sh, "\a");
      return;
    }
    ctx->line[ctx->len++] = str[i];
    prv_write(sh, &str[i], 1);
  }
}

static void prv_complete(const struct pbl_shell *sh) {
  struct pbl_shell_ctx *ctx = sh->ctx;
  const struct pbl_shell_cmd *parent = nullptr;
  const struct pbl_shell_cmd *first = nullptr;
  const struct pbl_shell_cmd *cmd;
  char tmp[CONFIG_SHELL_CMD_BUFF_SIZE + 1];
  char *argv[CONFIG_SHELL_ARGC_MAX + 1];
  size_t start, argc, plen, common = 0, count = 0;
  const char *prefix;

  start = ctx->len;
  while (start > 0 && ctx->line[start - 1] != ' ') {
    start--;
  }

  memcpy(tmp, ctx->line, start);
  tmp[start] = '\0';
  argc = prv_tokenize(tmp, argv, CONFIG_SHELL_ARGC_MAX);
  if (argc > CONFIG_SHELL_ARGC_MAX) {
    return;
  }

  for (size_t i = 0; i < argc; i++) {
    cmd = prv_find(parent, argv[i]);
    if (cmd == nullptr || cmd->subcmd == nullptr) {
      return;
    }
    parent = cmd;
  }

  prefix = &ctx->line[start];
  plen = ctx->len - start;

  for (cmd = prv_next(parent, nullptr); cmd != nullptr; cmd = prv_next(parent, cmd)) {
    if (strncmp(cmd->syntax, prefix, plen) != 0) {
      continue;
    }
    if (first == nullptr) {
      first = cmd;
      common = strlen(cmd->syntax);
    } else {
      size_t k = plen;
      while (k < common && first->syntax[k] == cmd->syntax[k]) {
        k++;
      }
      common = k;
    }
    count++;
  }

  if (count == 0) {
    prv_puts(sh, "\a");
    return;
  }

  if (count == 1) {
    prv_append(sh, &first->syntax[plen], common - plen);
    prv_append(sh, " ", 1);
    return;
  }

  if (common > plen) {
    prv_append(sh, &first->syntax[plen], common - plen);
    return;
  }

  prv_puts(sh, "\r\n");
  for (cmd = prv_next(parent, nullptr); cmd != nullptr; cmd = prv_next(parent, cmd)) {
    if (strncmp(cmd->syntax, prefix, plen) == 0) {
      pbl_shell_print(sh, "  %s", cmd->syntax);
    }
  }
  prv_print_prompt(sh);
  prv_write(sh, ctx->line, ctx->len);
}

#ifdef CONFIG_SHELL_HISTORY
// Lines are kept oldest first, each NUL-terminated; hist_pos == hist_len when not browsing.
static size_t prv_history_prev(const struct pbl_shell_ctx *ctx, size_t pos) {
  pos--;
  while (pos > 0 && ctx->hist[pos - 1] != '\0') {
    pos--;
  }

  return pos;
}

static void prv_history_add(struct pbl_shell_ctx *ctx) {
  size_t len = ctx->len;
  size_t i = 0;

  while (i < len && (ctx->line[i] == ' ' || ctx->line[i] == '\t')) {
    i++;
  }

  if (i < len) {
    size_t last = (ctx->hist_len > 0) ? prv_history_prev(ctx, ctx->hist_len) : 0;

    if (ctx->hist_len == 0 || ctx->hist_len - last - 1 != len ||
        memcmp(&ctx->hist[last], ctx->line, len) != 0) {
      while (ctx->hist_len + len + 1 > sizeof(ctx->hist)) {
        size_t drop = strlen(ctx->hist) + 1;

        memmove(ctx->hist, &ctx->hist[drop], ctx->hist_len - drop);
        ctx->hist_len -= drop;
      }

      memcpy(&ctx->hist[ctx->hist_len], ctx->line, len);
      ctx->hist[ctx->hist_len + len] = '\0';
      ctx->hist_len += len + 1;
    }
  }

  ctx->hist_pos = ctx->hist_len;
}

static void prv_history_move(const struct pbl_shell *sh, bool up) {
  struct pbl_shell_ctx *ctx = sh->ctx;
  size_t pos = ctx->hist_pos;

  if (up) {
    if (pos == 0) {
      prv_puts(sh, "\a");
      return;
    }
    pos = prv_history_prev(ctx, pos);
  } else {
    if (pos == ctx->hist_len) {
      prv_puts(sh, "\a");
      return;
    }
    pos += strlen(&ctx->hist[pos]) + 1;
  }

  ctx->hist_pos = pos;
  ctx->len = (pos < ctx->hist_len) ? strlen(&ctx->hist[pos]) : 0;
  memcpy(ctx->line, &ctx->hist[pos], ctx->len);

  prv_puts(sh, "\r\x1b[K");
  pbl_shell_redraw(sh);
}
#endif

static void prv_handle_esc(const struct pbl_shell *sh, char c) {
#ifdef CONFIG_SHELL_HISTORY
  if (c == 'A' || c == 'B') {
    prv_history_move(sh, c == 'A');
  }
#endif
}

static void prv_handle_char(const struct pbl_shell *sh, char c) {
  struct pbl_shell_ctx *ctx = sh->ctx;

  if (ctx->esc == ESC_START) {
    ctx->esc = (c == '[') ? ESC_CSI : (c == 'O') ? ESC_SS3 : ESC_NONE;
    return;
  }
  if (ctx->esc == ESC_SS3 || ctx->esc == ESC_CSI) {
    if (ctx->esc == ESC_SS3 || (c >= 0x40 && c <= 0x7e)) {
      ctx->esc = ESC_NONE;
      prv_handle_esc(sh, c);
    }
    return;
  }

  if (c == '\n' && ctx->last_cr) {
    ctx->last_cr = false;
    return;
  }
  ctx->last_cr = (c == '\r');

  switch (c) {
    case '\r':
    case '\n':
      ctx->busy = true;
#ifdef CONFIG_SHELL_HISTORY
      prv_history_add(ctx);
#endif
      prv_puts(sh, "\r\n");
      prv_unlock(sh);
      prv_run(sh);
      prv_lock(sh);
      break;
    case 0x03:
      prv_puts(sh, "^C\r\n");
      ctx->len = 0;
#ifdef CONFIG_SHELL_HISTORY
      ctx->hist_pos = ctx->hist_len;
#endif
      prv_print_prompt(sh);
      break;
    case 0x08:
    case 0x7f:
      if (ctx->len > 0) {
        ctx->len--;
        prv_puts(sh, "\b \b");
      } else {
        prv_puts(sh, "\a");
      }
      break;
    case '\t':
      prv_complete(sh);
      break;
#ifdef CONFIG_SHELL_HISTORY
    case 0x10:
    case 0x0e:
      prv_history_move(sh, c == 0x10);
      break;
#endif
    case 0x1b:
      ctx->esc = ESC_START;
      break;
    default:
      if (c >= 0x20 && c < 0x7f) {
        prv_append(sh, &c, 1);
      }
      break;
  }
}

static void prv_rx_process(void *data) {
  const struct pbl_shell *sh = data;
  struct pbl_shell_ctx *ctx = sh->ctx;

  ctx->rx_scheduled = false;

  prv_lock(sh);
  if (!ctx->active) {
    ctx->len = 0;
    ctx->esc = ESC_NONE;
    prv_puts(sh, "\r\n");
    prv_print_prompt(sh);
    ctx->active = true;
  }

  while (!ctx->busy && ctx->rx_tail != ctx->rx_head) {
    char c = ctx->rx[ctx->rx_tail];
    ctx->rx_tail = (ctx->rx_tail + 1) % CONFIG_SHELL_RX_BUFF_SIZE;
    prv_handle_char(sh, c);
  }
  prv_unlock(sh);
}

static void prv_schedule_from_isr(const struct pbl_shell *sh) {
  struct pbl_shell_ctx *ctx = sh->ctx;

  if (ctx->rx_scheduled) {
    return;
  }

  ctx->rx_scheduled = true;
  if (!pbl_sys_work_call_from_isr(prv_rx_process, (void *)sh)) {
    ctx->rx_scheduled = false;
  }
}

void pbl_shell_start(const struct pbl_shell *sh) {
  sh->ctx->rx_scheduled = true;
  if (!pbl_sys_work_call(prv_rx_process, (void *)sh)) {
    sh->ctx->rx_scheduled = false;
  }
}

bool pbl_shell_at_prompt(const struct pbl_shell *sh) {
  return sh->ctx->active && !sh->ctx->busy;
}

void pbl_shell_redraw(const struct pbl_shell *sh) {
  prv_print_prompt(sh);
  prv_write(sh, sh->ctx->line, sh->ctx->len);
}

void pbl_shell_input_from_isr(const struct pbl_shell *sh, char c) {
  struct pbl_shell_ctx *ctx = sh->ctx;
  uint8_t next = (ctx->rx_head + 1) % CONFIG_SHELL_RX_BUFF_SIZE;

  if (next == ctx->rx_tail) {
    return;
  }

  ctx->rx[ctx->rx_head] = c;
  ctx->rx_head = next;
  prv_schedule_from_isr(sh);
}

static int prv_strto(const char *str, bool is_signed, long *sout, unsigned long *uout) {
  char *end;

  if (str == nullptr || *str == '\0') {
    return -EINVAL;
  }

  errno = 0;
  if (is_signed) {
    *sout = strtol(str, &end, 0);
  } else {
    if (*str == '-') {
      return -EINVAL;
    }
    *uout = strtoul(str, &end, 0);
  }

  return (errno != 0 || *end != '\0') ? -EINVAL : 0;
}

int pbl_shell_strtol(const char *str, long *out) {
  return prv_strto(str, true, out, nullptr);
}

int pbl_shell_strtoul(const char *str, unsigned long *out) {
  return prv_strto(str, false, nullptr, out);
}

int pbl_shell_strtoll(const char *str, long long *out) {
  char *end;

  if (str == nullptr || *str == '\0') {
    return -EINVAL;
  }

  errno = 0;
  *out = strtoll(str, &end, 0);
  return (errno != 0 || *end != '\0') ? -EINVAL : 0;
}

static int prv_cmd_help(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_shell_print(sh, "Commands:");
  prv_print_level(sh, nullptr);
  pbl_shell_print(sh, "Run '<command> -h' for details.");
  return 0;
}

PBL_SHELL_CMD_REGISTER(help, nullptr, "List commands", prv_cmd_help);
