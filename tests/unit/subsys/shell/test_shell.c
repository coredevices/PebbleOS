/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#include <pbl/kernel/work.h>
#include <pbl/shell/backend.h>
#include <pbl/shell/shell.h>
#include <pbl/util/size.h>

#include <pbl_test.h>

// System work queue

struct work {
  pbl_work_call_fn_t fn;
  void *data;
};

static struct work s_work[8];
static size_t s_num_work;
static bool s_work_fail;

bool pbl_sys_work_call(pbl_work_call_fn_t fn, void *data) {
  if (s_work_fail) {
    return false;
  }
  pbl_test_assert(s_num_work < PBL_ARRAY_SIZE(s_work));
  s_work[s_num_work++] = (struct work){fn, data};
  return true;
}

bool pbl_sys_work_call_from_isr(pbl_work_call_fn_t fn, void *data) {
  return pbl_sys_work_call(fn, data);
}

static void prv_run_work(void) {
  while (s_num_work > 0) {
    struct work w = s_work[0];

    memmove(&s_work[0], &s_work[1], (s_num_work - 1) * sizeof(s_work[0]));
    s_num_work--;
    w.fn(w.data);
  }
}

// Backends

static char s_out[2048];
static size_t s_out_len;
static int s_done_ret;
static int s_done_count;
static int s_lock_depth;
static int s_lock_count;

static void prv_write(const struct pbl_shell *sh, const char *data, size_t len) {
  pbl_test_assert(s_out_len + len < sizeof(s_out));
  memcpy(&s_out[s_out_len], data, len);
  s_out_len += len;
  s_out[s_out_len] = '\0';
}

static void prv_done(const struct pbl_shell *sh, int ret) {
  s_done_ret = ret;
  s_done_count++;
}

static void prv_lock(const struct pbl_shell *sh) {
  s_lock_depth++;
  s_lock_count++;
}

static void prv_unlock(const struct pbl_shell *sh) {
  pbl_test_assert(s_lock_depth > 0);
  s_lock_depth--;
}

static const struct pbl_shell_backend_api s_line_api = {
  .write = prv_write,
  .done = prv_done,
};

static const struct pbl_shell_backend_api s_tty_api = {
  .write = prv_write,
  .lock = prv_lock,
  .unlock = prv_unlock,
};

PBL_SHELL_DEFINE(line_sh, nullptr, &s_line_api, nullptr);
PBL_SHELL_DEFINE(tty_sh, "> ", &s_tty_api, nullptr);

// Output written since the last call.
static const char *prv_out(void) {
  static char out[sizeof(s_out)];

  memcpy(out, s_out, s_out_len + 1);
  s_out_len = 0;
  s_out[0] = '\0';
  return out;
}

// Commands

static size_t s_argc;
static char s_argv[8][32];
static const char *s_handler;
static int s_ret;

static int prv_record(const char *name, size_t argc, char **argv) {
  pbl_test_assert(argc <= PBL_ARRAY_SIZE(s_argv));
  pbl_test_assert_ptr_eq(argv[argc], nullptr);
  s_handler = name;
  s_argc = argc;
  for (size_t i = 0; i < argc; i++) {
    snprintf(s_argv[i], sizeof(s_argv[i]), "%s", argv[i]);
  }
  return s_ret;
}

static int prv_echo(const struct pbl_shell *sh, size_t argc, char **argv) {
  for (size_t i = 1; i < argc; i++) {
    pbl_shell_fprintf(sh, "%s%s", (i > 1) ? " " : "", argv[i]);
  }
  pbl_shell_print(sh, "");
  return prv_record("echo", argc, argv);
}

static int prv_one(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_record("one", argc, argv);
}

static int prv_only(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_record("only", argc, argv);
}

static int prv_alpha(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_record("alpha", argc, argv);
}

static int prv_many(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_record("many", argc, argv);
}

static int prv_async(const struct pbl_shell *sh, size_t argc, char **argv) {
  prv_record("async", argc, argv);
  return -EINPROGRESS;
}

static const struct pbl_shell_cmd sub_two[] = {
  PBL_SHELL_CMD(deep, nullptr, nullptr, prv_one),
  PBL_SHELL_SUBCMD_SET_END,
};

static const struct pbl_shell_cmd sub_grp[] = {
  PBL_SHELL_CMD_ARG(one, nullptr, "First", prv_one, 2, 1),
  PBL_SHELL_CMD(only, nullptr, "Only", prv_only),
  PBL_SHELL_CMD(two, sub_two, "Second", nullptr),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_SUBCMD_SET_CREATE(sub_ext);

PBL_SHELL_CMD_REGISTER(echo, nullptr, "Echo arguments", prv_echo);
PBL_SHELL_CMD_REGISTER(grp, sub_grp, "Group", nullptr);
PBL_SHELL_CMD_REGISTER(ext, sub_ext, nullptr, nullptr);
PBL_SHELL_CMD_ARG_REGISTER(many, nullptr, "Many", prv_many, 2, PBL_SHELL_OPT_ARG_MAX);
PBL_SHELL_CMD_REGISTER(async, nullptr, "Async", prv_async);

// Out of order on purpose: sets are listed sorted.
PBL_SHELL_SUBCMD_ADD(sub_ext, gamma, nullptr, nullptr, nullptr, 0, 0);
PBL_SHELL_SUBCMD_ADD(sub_ext, alpha, nullptr, "A", prv_alpha, 0, 0);
PBL_SHELL_SUBCMD_ADD(sub_ext, beta, nullptr, "B", nullptr, 0, 0);

static int prv_exec(const char *line) {
  int ret = pbl_shell_execute_line(&line_sh, line, strlen(line));

  if (ret == 0) {
    prv_run_work();
  }
  return ret;
}

// One character at a time, as the receive buffer is small.
static void prv_type(const char *str) {
  for (; *str != '\0'; str++) {
    pbl_shell_input_from_isr(&tty_sh, *str);
    prv_run_work();
  }
}

static void prv_tty_start(void) {
  pbl_shell_start(&tty_sh);
  prv_run_work();
  prv_out();
}

PBL_TEST_SETUP(shell) {
  s_num_work = 0;
  s_work_fail = false;
  s_out_len = 0;
  s_out[0] = '\0';
  s_done_ret = INT_MIN;
  s_done_count = 0;
  s_lock_depth = 0;
  s_lock_count = 0;
  s_argc = 0;
  memset(s_argv, 0, sizeof(s_argv));
  s_handler = nullptr;
  s_ret = 0;
  memset(line_sh.ctx, 0, sizeof(*line_sh.ctx));
  memset(tty_sh.ctx, 0, sizeof(*tty_sh.ctx));
}

PBL_TEST_TEARDOWN(shell) {
  pbl_test_assert_eq(s_lock_depth, 0);
}

// Line shells

PBL_TEST(shell, execute_line) {
  s_ret = 7;
  pbl_test_assert_eq(prv_exec("echo a  b"), 0);
  pbl_test_assert_str_eq(s_handler, "echo");
  pbl_test_assert_eq(s_argc, 3);
  pbl_test_assert_str_eq(s_argv[0], "echo");
  pbl_test_assert_str_eq(s_argv[1], "a");
  pbl_test_assert_str_eq(s_argv[2], "b");
  pbl_test_assert_str_eq(prv_out(), "a b\r\n");
  pbl_test_assert_eq(s_done_count, 1);
  pbl_test_assert_eq(s_done_ret, 7);
  pbl_test_assert(!pbl_shell_is_busy(&line_sh));
}

PBL_TEST(shell, execute_line_errors) {
  char line[CONFIG_SHELL_CMD_BUFF_SIZE + 1];

  memset(line, 'a', sizeof(line));
  pbl_test_assert_eq(pbl_shell_execute_line(&line_sh, line, sizeof(line)), -ENOSPC);

  pbl_test_assert_eq(pbl_shell_execute_line(&line_sh, "echo", 4), 0);
  pbl_test_assert(pbl_shell_is_busy(&line_sh));
  pbl_test_assert_eq(pbl_shell_execute_line(&line_sh, "echo", 4), -EBUSY);
  prv_run_work();
  pbl_test_assert(!pbl_shell_is_busy(&line_sh));

  s_work_fail = true;
  pbl_test_assert_eq(pbl_shell_execute_line(&line_sh, "echo", 4), -ENOMEM);
  pbl_test_assert(!pbl_shell_is_busy(&line_sh));
}

PBL_TEST(shell, empty_line) {
  pbl_test_assert_eq(prv_exec(" \t "), 0);
  pbl_test_assert_eq(s_done_ret, 0);
  pbl_test_assert_str_eq(prv_out(), "");
  pbl_test_assert_ptr_eq(s_handler, nullptr);
}

PBL_TEST(shell, quotes) {
  pbl_test_assert_eq(prv_exec("echo \"a b\" c\"\"d \"\""), 0);
  pbl_test_assert_eq(s_argc, 4);
  pbl_test_assert_str_eq(s_argv[1], "a b");
  pbl_test_assert_str_eq(s_argv[2], "cd");
  pbl_test_assert_str_eq(s_argv[3], "");
}

PBL_TEST(shell, unknown_command) {
  pbl_test_assert_eq(prv_exec("nope 1"), 0);
  pbl_test_assert_eq(s_done_ret, -ENOEXEC);
  pbl_test_assert_str_eq(prv_out(), "error: nope: command not found, try 'help'\r\n");
}

PBL_TEST(shell, too_many_arguments) {
  pbl_test_assert_eq(prv_exec("echo 1 2 3 4 5 6"), 0);
  pbl_test_assert_eq(s_done_ret, -E2BIG);
  pbl_test_assert_str_eq(prv_out(), "error: too many arguments\r\n");
  pbl_test_assert_ptr_eq(s_handler, nullptr);

  pbl_test_assert_eq(prv_exec("echo 1 2 3 4 5"), 0);
  pbl_test_assert_eq(s_argc, CONFIG_SHELL_ARGC_MAX);
}

PBL_TEST(shell, subcommands) {
  pbl_test_assert_eq(prv_exec("grp one x"), 0);
  pbl_test_assert_eq(s_done_ret, 0);
  pbl_test_assert_str_eq(s_handler, "one");
  pbl_test_assert_eq(s_argc, 2);
  pbl_test_assert_str_eq(s_argv[0], "one");
  pbl_test_assert_str_eq(s_argv[1], "x");

  pbl_test_assert_eq(prv_exec("grp two deep 1 2"), 0);
  pbl_test_assert_eq(s_argc, 3);
  pbl_test_assert_str_eq(s_handler, "one");
  pbl_test_assert_str_eq(s_argv[0], "deep");

  // Arguments past a command without subcommands are its own.
  pbl_test_assert_eq(prv_exec("grp only one"), 0);
  pbl_test_assert_str_eq(s_handler, "only");
  pbl_test_assert_str_eq(s_argv[1], "one");
}

PBL_TEST(shell, argument_count) {
  pbl_test_assert_eq(prv_exec("grp one x y"), 0);
  pbl_test_assert_eq(s_done_ret, 0);
  pbl_test_assert_eq(s_argc, 3);
  prv_out();

  pbl_test_assert_eq(prv_exec("grp one"), 0);
  pbl_test_assert_eq(s_done_ret, -EINVAL);
  pbl_test_assert_str_eq(prv_out(), "error: one: wrong parameter count\r\none - First\r\n");

  pbl_test_assert_eq(prv_exec("grp one x y z"), 0);
  pbl_test_assert_eq(s_done_ret, -EINVAL);
  prv_out();

  pbl_test_assert_eq(prv_exec("many"), 0);
  pbl_test_assert_eq(s_done_ret, -EINVAL);
  pbl_test_assert_eq(prv_exec("many 1 2"), 0);
  pbl_test_assert_eq(s_done_ret, 0);
  pbl_test_assert_eq(s_argc, 3);
}

PBL_TEST(shell, help) {
  pbl_test_assert_eq(prv_exec("echo -h"), 0);
  pbl_test_assert_eq(s_done_ret, 0);
  pbl_test_assert_ptr_eq(s_handler, nullptr);
  pbl_test_assert_str_eq(prv_out(), "echo - Echo arguments\r\n");

  pbl_test_assert_eq(prv_exec("grp --help"), 0);
  pbl_test_assert_str_eq(prv_out(),
                         "grp - Group\r\n"
                         "Subcommands:\r\n"
                         "  one   First\r\n"
                         "  only  Only\r\n"
                         "  two   Second\r\n");

  pbl_test_assert_eq(prv_exec("grp two"), 0);
  pbl_test_assert_eq(s_done_ret, 0);
  pbl_test_assert_str_eq(prv_out(), "two - Second\r\nSubcommands:\r\n  deep  \r\n");

  pbl_test_assert_eq(prv_exec("grp nope"), 0);
  pbl_test_assert_eq(s_done_ret, -EINVAL);
  pbl_test_assert_str_eq(prv_out(),
                         "error: grp: unknown subcommand 'nope'\r\n"
                         "grp - Group\r\n"
                         "Subcommands:\r\n"
                         "  one   First\r\n"
                         "  only  Only\r\n"
                         "  two   Second\r\n");
}

PBL_TEST(shell, subcommand_set) {
  pbl_test_assert_eq(prv_exec("ext"), 0);
  pbl_test_assert_str_eq(prv_out(),
                         "ext\r\n"
                         "Subcommands:\r\n"
                         "  alpha  A\r\n"
                         "  beta   B\r\n"
                         "  gamma  \r\n");

  pbl_test_assert_eq(prv_exec("ext alpha 1"), 0);
  pbl_test_assert_str_eq(s_handler, "alpha");
  pbl_test_assert_eq(s_argc, 2);

  pbl_test_assert_eq(prv_exec("ext beta"), 0);
  pbl_test_assert_str_eq(prv_out(), "beta - B\r\n");
}

PBL_TEST(shell, help_command) {
  pbl_test_assert_eq(prv_exec("help"), 0);
  pbl_test_assert_eq(s_done_ret, 0);
  pbl_test_assert_str_eq(prv_out(),
                         "Commands:\r\n"
                         "  async  Async\r\n"
                         "  echo   Echo arguments\r\n"
                         "  ext    \r\n"
                         "  grp    Group\r\n"
                         "  help   List commands\r\n"
                         "  many   Many\r\n"
                         "Run '<command> -h' for details.\r\n");
}

PBL_TEST(shell, deferred_completion) {
  pbl_test_assert_eq(prv_exec("async"), 0);
  pbl_test_assert_str_eq(s_handler, "async");
  pbl_test_assert_eq(s_done_count, 0);
  pbl_test_assert(pbl_shell_is_busy(&line_sh));
  pbl_test_assert_eq(pbl_shell_execute_line(&line_sh, "echo", 4), -EBUSY);

  pbl_shell_cmd_done(&line_sh, -EIO);
  pbl_test_assert_eq(s_done_count, 1);
  pbl_test_assert_eq(s_done_ret, -EIO);
  pbl_test_assert(!pbl_shell_is_busy(&line_sh));
}

// Output

PBL_TEST(shell, print_truncates) {
  char long_str[CONFIG_SHELL_PRINTF_BUFF_SIZE * 2];
  const char *out;

  memset(long_str, 'x', sizeof(long_str) - 1);
  long_str[sizeof(long_str) - 1] = '\0';

  pbl_shell_fprintf(&line_sh, "%s", long_str);
  pbl_test_assert_eq(strlen(prv_out()), CONFIG_SHELL_PRINTF_BUFF_SIZE - 1);

  pbl_shell_fprintf(&line_sh, "%s", "");
  pbl_test_assert_str_eq(prv_out(), "");

  // Room for the line break is kept.
  pbl_shell_print(&line_sh, "%s", long_str);
  out = prv_out();
  pbl_test_assert_eq(strlen(out), CONFIG_SHELL_PRINTF_BUFF_SIZE - 1);
  pbl_test_assert_str_eq(&out[strlen(out) - 3], "x\r\n");

  pbl_shell_error(&line_sh, "%s", long_str);
  out = prv_out();
  pbl_test_assert_eq(strlen(out), CONFIG_SHELL_PRINTF_BUFF_SIZE - 1);
  pbl_test_assert_mem_eq(out, "error: x", 8);
  pbl_test_assert_str_eq(&out[strlen(out) - 2], "\r\n");

  pbl_shell_error(&line_sh, "bad %d", 3);
  pbl_test_assert_str_eq(prv_out(), "error: bad 3\r\n");
}

PBL_TEST(shell, hexdump) {
  uint8_t data[20];

  for (size_t i = 0; i < sizeof(data); i++) {
    data[i] = 0x3c + i;
  }
  data[0] = 0x00;
  data[1] = 0x7f;

  pbl_shell_hexdump(&line_sh, data, sizeof(data));
  pbl_test_assert_str_eq(
      prv_out(),
      "00000000: 00 7f 3e 3f 40 41 42 43 44 45 46 47 48 49 4a 4b  ..>?@ABCDEFGHIJK\r\n"
      "00000010: 4c 4d 4e 4f                                      LMNO            \r\n");

  pbl_shell_hexdump(&line_sh, data, 0);
  pbl_test_assert_str_eq(prv_out(), "");
}

// Number parsing

PBL_TEST(shell, strtol) {
  long v;

  pbl_test_assert_eq(pbl_shell_strtol("42", &v), 0);
  pbl_test_assert_eq(v, 42);
  pbl_test_assert_eq(pbl_shell_strtol("-0x10", &v), 0);
  pbl_test_assert_eq(v, -16);
  pbl_test_assert_eq(pbl_shell_strtol("010", &v), 0);
  pbl_test_assert_eq(v, 8);

  pbl_test_assert_eq(pbl_shell_strtol(nullptr, &v), -EINVAL);
  pbl_test_assert_eq(pbl_shell_strtol("", &v), -EINVAL);
  pbl_test_assert_eq(pbl_shell_strtol("12a", &v), -EINVAL);
  pbl_test_assert_eq(pbl_shell_strtol("x", &v), -EINVAL);
  pbl_test_assert_eq(pbl_shell_strtol("999999999999999999999999", &v), -EINVAL);
}

PBL_TEST(shell, strtoul) {
  unsigned long v;

  pbl_test_assert_eq(pbl_shell_strtoul("0xff", &v), 0);
  pbl_test_assert_eq(v, 255);
  pbl_test_assert_eq(pbl_shell_strtoul("7", &v), 0);
  pbl_test_assert_eq(v, 7);

  pbl_test_assert_eq(pbl_shell_strtoul("-1", &v), -EINVAL);
  pbl_test_assert_eq(pbl_shell_strtoul("", &v), -EINVAL);
  pbl_test_assert_eq(pbl_shell_strtoul(nullptr, &v), -EINVAL);
  pbl_test_assert_eq(pbl_shell_strtoul("1 ", &v), -EINVAL);
  pbl_test_assert_eq(pbl_shell_strtoul("999999999999999999999999", &v), -EINVAL);
}

// Interactive shells

PBL_TEST(shell, start) {
  pbl_test_assert(!pbl_shell_at_prompt(&tty_sh));
  pbl_shell_start(&tty_sh);
  pbl_test_assert_str_eq(prv_out(), "");
  prv_run_work();
  pbl_test_assert_str_eq(prv_out(), "\r\n> ");
  pbl_test_assert(pbl_shell_at_prompt(&tty_sh));
  pbl_test_assert(s_lock_count > 0);
}

PBL_TEST(shell, start_fails) {
  s_work_fail = true;
  pbl_shell_start(&tty_sh);
  pbl_test_assert(!tty_sh.ctx->rx_scheduled);
  pbl_test_assert(!pbl_shell_at_prompt(&tty_sh));
}

PBL_TEST(shell, input_starts_the_shell) {
  prv_type("e");
  pbl_test_assert_str_eq(prv_out(), "\r\n> e");
  pbl_test_assert(pbl_shell_at_prompt(&tty_sh));
}

PBL_TEST(shell, run_line) {
  prv_tty_start();
  s_ret = -EIO;
  prv_type("echo hi\r\n");
  pbl_test_assert_str_eq(prv_out(), "echo hi\r\nhi\r\n> ");
  pbl_test_assert_str_eq(s_handler, "echo");
  pbl_test_assert_eq(s_argc, 2);

  // A lone LF ends a line too.
  prv_type("echo yo\n");
  pbl_test_assert_str_eq(prv_out(), "echo yo\r\nyo\r\n> ");

  prv_type("\r");
  pbl_test_assert_str_eq(prv_out(), "\r\n> ");
}

PBL_TEST(shell, input_while_busy) {
  prv_tty_start();
  prv_type("async\rec");
  pbl_test_assert_str_eq(prv_out(), "async\r\n");
  pbl_test_assert(!pbl_shell_at_prompt(&tty_sh));

  // Queued input is processed once the command is done.
  pbl_shell_cmd_done(&tty_sh, 0);
  pbl_test_assert_str_eq(prv_out(), "> ");
  prv_run_work();
  pbl_test_assert_str_eq(prv_out(), "ec");
  pbl_test_assert(pbl_shell_at_prompt(&tty_sh));
}

PBL_TEST(shell, input_while_busy_work_fails) {
  prv_tty_start();
  prv_type("async\re");
  prv_out();

  s_work_fail = true;
  pbl_shell_cmd_done(&tty_sh, 0);
  pbl_test_assert(!tty_sh.ctx->rx_scheduled);
  pbl_test_assert_eq(s_num_work, 0);

  s_work_fail = false;
  prv_type("c");
  pbl_test_assert_str_eq(prv_out(), "> ec");
}

PBL_TEST(shell, input_scheduling) {
  prv_tty_start();

  pbl_shell_input_from_isr(&tty_sh, 'a');
  pbl_shell_input_from_isr(&tty_sh, 'b');
  pbl_test_assert_eq(s_num_work, 1);
  prv_run_work();
  pbl_test_assert_str_eq(prv_out(), "ab");

  s_work_fail = true;
  pbl_shell_input_from_isr(&tty_sh, 'c');
  pbl_test_assert(!tty_sh.ctx->rx_scheduled);
  s_work_fail = false;
  prv_type("d");
  pbl_test_assert_str_eq(prv_out(), "cd");
}

PBL_TEST(shell, input_overflow) {
  prv_tty_start();
  for (int i = 0; i < CONFIG_SHELL_RX_BUFF_SIZE + 4; i++) {
    pbl_shell_input_from_isr(&tty_sh, 'a' + (i % 26));
  }
  prv_run_work();
  pbl_test_assert_eq(strlen(prv_out()), CONFIG_SHELL_RX_BUFF_SIZE - 1);
}

PBL_TEST(shell, editing) {
  prv_tty_start();

  prv_type("\x7f");
  pbl_test_assert_str_eq(prv_out(), "\a");

  prv_type("ab\x7f\bx");
  pbl_test_assert_str_eq(prv_out(), "ab\b \b\b \bx");

  // Control characters are dropped.
  prv_type("\x01\x02");
  pbl_test_assert_str_eq(prv_out(), "");

  prv_type("\x03");
  pbl_test_assert_str_eq(prv_out(), "^C\r\n> ");
  pbl_test_assert_eq(tty_sh.ctx->len, 0);

  prv_type("echo z\r");
  pbl_test_assert_str_eq(s_argv[1], "z");
}

PBL_TEST(shell, line_full) {
  char line[CONFIG_SHELL_CMD_BUFF_SIZE + 2];

  prv_tty_start();
  memset(line, 'a', sizeof(line) - 1);
  line[sizeof(line) - 1] = '\0';
  for (size_t i = 0; i < sizeof(line) - 1; i++) {
    pbl_shell_input_from_isr(&tty_sh, line[i]);
    prv_run_work();
  }
  pbl_test_assert_eq(tty_sh.ctx->len, CONFIG_SHELL_CMD_BUFF_SIZE);
  pbl_test_assert_str_eq(&prv_out()[CONFIG_SHELL_CMD_BUFF_SIZE], "\a");
}

PBL_TEST(shell, escape_sequences) {
  prv_tty_start();

  // Unknown sequences and their parameters are swallowed.
  prv_type("a\x1b[1;5Cb\x1bOPc\x1bxd");
  pbl_test_assert_str_eq(prv_out(), "abcd");
}

PBL_TEST(shell, redraw) {
  prv_tty_start();
  prv_type("ec");
  prv_out();
  pbl_shell_redraw(&tty_sh);
  pbl_test_assert_str_eq(prv_out(), "> ec");
}

// History

PBL_TEST(shell, history) {
  prv_tty_start();

  // Nothing to recall yet.
  prv_type("\x1b[A");
  pbl_test_assert_str_eq(prv_out(), "\a");
  prv_type("\x1b[B");
  pbl_test_assert_str_eq(prv_out(), "\a");

  // Blank lines and repeats are not kept.
  prv_type("echo a\recho b\r  \recho b\r");
  prv_out();

  prv_type("\x1b[A");
  pbl_test_assert_str_eq(prv_out(), "\r\x1b[K> echo b");
  prv_type("\x10");
  pbl_test_assert_str_eq(prv_out(), "\r\x1b[K> echo a");
  prv_type("\x1bOA");
  pbl_test_assert_str_eq(prv_out(), "\a");

  prv_type("\x1b[B");
  pbl_test_assert_str_eq(prv_out(), "\r\x1b[K> echo b");
  prv_type("\x0e");
  pbl_test_assert_str_eq(prv_out(), "\r\x1b[K> ");
  prv_type("\x1bOB");
  pbl_test_assert_str_eq(prv_out(), "\a");

  // A recalled line runs as typed.
  prv_type("\x1b[A\x1b[A\r");
  pbl_test_assert_str_eq(s_argv[1], "a");

  // Ctrl-C stops browsing.
  prv_type("\x1b[A\x03\x1b[A");
  prv_out();
  pbl_test_assert_eq(tty_sh.ctx->len, 6);
}

PBL_TEST(shell, history_drops_oldest) {
  // Each line takes 7 bytes, so only the last 4 fit.
  static const char *const lines[] = {"echo 1", "echo 2", "echo 3", "echo 4", "echo 5", "echo 6"};
  char expected[32];

  static_assert(CONFIG_SHELL_HISTORY_BUFF_SIZE / 7 == 4);

  prv_tty_start();
  for (size_t i = 0; i < PBL_ARRAY_SIZE(lines); i++) {
    prv_type(lines[i]);
    prv_type("\r");
  }
  prv_out();

  for (size_t i = PBL_ARRAY_SIZE(lines); i > PBL_ARRAY_SIZE(lines) - 4; i--) {
    prv_type("\x1b[A");
    snprintf(expected, sizeof(expected), "\r\x1b[K> %s", lines[i - 1]);
    pbl_test_assert_str_eq(prv_out(), expected);
  }
  prv_type("\x1b[A");
  pbl_test_assert_str_eq(prv_out(), "\a");
}

// Completion

PBL_TEST(shell, complete_unique) {
  prv_tty_start();
  prv_type("ec\t");
  pbl_test_assert_str_eq(prv_out(), "echo ");

  prv_type("\x03gr\t");
  prv_out();
  prv_type("t\t");
  pbl_test_assert_str_eq(prv_out(), "two ");
  prv_type("d\t");
  pbl_test_assert_str_eq(prv_out(), "deep ");
  pbl_test_assert_mem_eq(tty_sh.ctx->line, "grp two deep ", 13);
}

PBL_TEST(shell, complete_common_prefix) {
  prv_tty_start();
  prv_type("grp o\t");
  pbl_test_assert_str_eq(prv_out(), "grp on");

  prv_type("\t");
  pbl_test_assert_str_eq(prv_out(), "\r\n  one\r\n  only\r\n> grp on");
}

PBL_TEST(shell, complete_list) {
  prv_tty_start();
  prv_type("e\t");
  pbl_test_assert_str_eq(prv_out(), "e\r\n  echo\r\n  ext\r\n> e");

  prv_type(
      "\x03"
      "ext \t");
  pbl_test_assert_str_eq(prv_out(), "^C\r\n> ext \r\n  alpha\r\n  beta\r\n  gamma\r\n> ext ");
}

PBL_TEST(shell, complete_nothing) {
  prv_tty_start();

  prv_type("zz\t");
  pbl_test_assert_str_eq(prv_out(), "zz\a");

  // Unknown commands and commands without subcommands have nothing to offer.
  prv_type("\x03zz a\t");
  pbl_test_assert_str_eq(prv_out(), "^C\r\n> zz a");
  prv_type(
      "\x03"
      "echo a\t");
  pbl_test_assert_str_eq(prv_out(), "^C\r\n> echo a");

  // Nor lines with too many words already.
  prv_type(
      "\x03"
      "a b c d e f g h\t");
  pbl_test_assert_str_eq(prv_out(), "^C\r\n> a b c d e f g h");
}

PBL_TEST(shell, complete_fills_line) {
  char line[CONFIG_SHELL_CMD_BUFF_SIZE + 1];
  char expected[CONFIG_SHELL_CMD_BUFF_SIZE + 8];

  // Room for "d" and one more character.
  memset(line, ' ', sizeof(line));
  memcpy(line, "grp two", 7);
  line[CONFIG_SHELL_CMD_BUFF_SIZE - 2] = 'd';
  line[CONFIG_SHELL_CMD_BUFF_SIZE - 1] = '\0';
  snprintf(expected, sizeof(expected), "%se\a\a", line);

  prv_tty_start();
  prv_type(line);
  prv_type("\t");
  pbl_test_assert_eq(tty_sh.ctx->len, CONFIG_SHELL_CMD_BUFF_SIZE);
  pbl_test_assert_str_eq(prv_out(), expected);
}
