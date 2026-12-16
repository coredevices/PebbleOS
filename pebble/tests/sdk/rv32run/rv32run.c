/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

// Runs an app binary of the rv32imc ABI on the host: loads it with the firmware's loader, as
// process_loader_storage.c does, and interprets its code. A call into the firmware's table of
// functions is printed, with its arguments, and returns what the command line says.
//
//   rv32run APP.bin [INDEX=VALUE ...]
//
// "call INDEX A0 .. A7" is followed by "mem N BYTES" for each argument that points into the
// app's memory, and the run ends with "exit A0" when the entry point returns.

#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/loader/loader.h>

#include <pebble/process_management/pebble_process_info.h>

#define APP_BASE      0x20000000u
#define STACK_BASE    0x30000000u
#define STACK_SIZE    0x10000u
#define TABLE_BASE    0x10000000u
#define TABLE_ENTRIES 4096u
#define TRAP_BASE     0x40000000u
#define EXIT_ADDRESS  0x50000000u
//! What a call returns unless told otherwise: zeroed memory the app can read and write
#define SCRATCH_BASE 0x60000000u
#define SCRATCH_SIZE 0x1000u

#define MAX_INSTRUCTIONS 10000000u
#define MEM_DUMP_SIZE    32u

struct region {
  uint32_t base;
  uint32_t size;
  uint8_t *data;
};

enum {
  REGION_APP,
  REGION_STACK,
  REGION_SCRATCH,
  REGION_TABLE,
  REGION_COUNT
};

static struct region s_regions[REGION_COUNT];
static uint32_t s_x[32];
static uint32_t s_pc;
static uint64_t s_returns[TABLE_ENTRIES];
static bool s_has_return[TABLE_ENTRIES];

[[noreturn]] static void prv_fault(const char *format, ...) {
  va_list args;
  va_start(args, format);
  printf("fault pc=%08" PRIx32 " ", s_pc);
  vprintf(format, args);
  printf("\n");
  va_end(args);
  exit(1);
}

static uint8_t *prv_host(uint32_t address, uint32_t size, bool write) {
  for (int i = 0; i < REGION_COUNT; ++i) {
    const struct region *r = &s_regions[i];
    if ((address >= r->base) && (size <= r->size) && ((address - r->base) <= (r->size - size))) {
      if (write && (i == REGION_TABLE)) {
        break;
      }
      return r->data + (address - r->base);
    }
  }
  prv_fault("%s of %" PRIu32 " bytes at %08" PRIx32, write ? "write" : "read", size, address);
}

static uint32_t prv_load(uint32_t address, uint32_t size) {
  uint32_t value = 0;
  memcpy(&value, prv_host(address, size, false), size);
  return value;
}

static void prv_store(uint32_t address, uint32_t size, uint32_t value) {
  memcpy(prv_host(address, size, true), &value, size);
}

static void prv_set(uint32_t reg, uint32_t value) {
  if (reg != 0) {
    s_x[reg] = value;
  }
}

static uint32_t prv_bits(uint32_t value, int high, int low) {
  return (value >> low) & ((1u << (high - low + 1)) - 1);
}

static int32_t prv_sign_extend(uint32_t value, int bits) {
  const uint32_t sign = 1u << (bits - 1);
  return (int32_t)((value ^ sign) - sign);
}

static uint32_t prv_alu(uint32_t f3, bool alt, uint32_t a, uint32_t b) {
  switch (f3) {
    case 0:
      return alt ? (a - b) : (a + b);
    case 1:
      return a << (b & 31);
    case 2:
      return (int32_t)a < (int32_t)b;
    case 3:
      return a < b;
    case 4:
      return a ^ b;
    case 5:
      return alt ? (uint32_t)((int32_t)a >> (b & 31)) : (a >> (b & 31));
    case 6:
      return a | b;
    default:
      return a & b;
  }
}

static uint32_t prv_muldiv(uint32_t f3, uint32_t a, uint32_t b) {
  const int64_t sa = (int32_t)a;
  const int64_t sb = (int32_t)b;
  switch (f3) {
    case 0:
      return a * b;
    case 1:
      return (uint32_t)((uint64_t)(sa * sb) >> 32);
    case 2:
      return (uint32_t)((uint64_t)(sa * (int64_t)(uint64_t)b) >> 32);
    case 3:
      return (uint32_t)(((uint64_t)a * b) >> 32);
    case 4:
      if (b == 0) {
        return UINT32_MAX;
      }
      return ((a == 0x80000000u) && (b == UINT32_MAX)) ? a : (uint32_t)(sa / sb);
    case 5:
      return (b == 0) ? UINT32_MAX : (a / b);
    case 6:
      if (b == 0) {
        return a;
      }
      return ((a == 0x80000000u) && (b == UINT32_MAX)) ? 0 : (uint32_t)(sa % sb);
    default:
      return (b == 0) ? a : (a % b);
  }
}

static bool prv_branch(uint32_t f3, uint32_t a, uint32_t b) {
  switch (f3) {
    case 0:
      return a == b;
    case 1:
      return a != b;
    case 4:
      return (int32_t)a < (int32_t)b;
    case 5:
      return (int32_t)a >= (int32_t)b;
    case 6:
      return a < b;
    case 7:
      return a >= b;
    default:
      prv_fault("branch %" PRIu32, f3);
  }
}

static void prv_step_32(uint32_t in) {
  const uint32_t opcode = in & 0x7f;
  const uint32_t rd = prv_bits(in, 11, 7);
  const uint32_t f3 = prv_bits(in, 14, 12);
  const uint32_t rs1 = s_x[prv_bits(in, 19, 15)];
  const uint32_t rs2 = s_x[prv_bits(in, 24, 20)];
  const uint32_t f7 = prv_bits(in, 31, 25);
  const int32_t imm_i = prv_sign_extend(in >> 20, 12);
  const int32_t imm_s = prv_sign_extend((f7 << 5) | rd, 12);
  uint32_t next = s_pc + 4;

  switch (opcode) {
    case 0x37: // lui
      prv_set(rd, in & 0xfffff000);
      break;
    case 0x17: // auipc
      prv_set(rd, s_pc + (in & 0xfffff000));
      break;
    case 0x6f: { // jal
      const uint32_t imm = (prv_bits(in, 31, 31) << 20) | (prv_bits(in, 19, 12) << 12) |
                           (prv_bits(in, 20, 20) << 11) | (prv_bits(in, 30, 21) << 1);
      prv_set(rd, next);
      next = s_pc + prv_sign_extend(imm, 21);
      break;
    }
    case 0x67: // jalr
      if (f3 != 0) {
        prv_fault("instruction %08" PRIx32, in);
      }
      prv_set(rd, next);
      next = (rs1 + imm_i) & ~1u;
      break;
    case 0x63: { // branches
      const uint32_t imm = (prv_bits(in, 31, 31) << 12) | (prv_bits(in, 7, 7) << 11) |
                           (prv_bits(in, 30, 25) << 5) | (prv_bits(in, 11, 8) << 1);
      if (prv_branch(f3, rs1, rs2)) {
        next = s_pc + prv_sign_extend(imm, 13);
      }
      break;
    }
    case 0x03: { // loads
      const uint32_t address = rs1 + imm_i;
      switch (f3) {
        case 0:
          prv_set(rd, prv_sign_extend(prv_load(address, 1), 8));
          break;
        case 1:
          prv_set(rd, prv_sign_extend(prv_load(address, 2), 16));
          break;
        case 2:
          prv_set(rd, prv_load(address, 4));
          break;
        case 4:
          prv_set(rd, prv_load(address, 1));
          break;
        case 5:
          prv_set(rd, prv_load(address, 2));
          break;
        default:
          prv_fault("load %" PRIu32, f3);
      }
      break;
    }
    case 0x23: // stores
      if (f3 > 2) {
        prv_fault("store %" PRIu32, f3);
      }
      prv_store(rs1 + imm_s, 1u << f3, rs2);
      break;
    case 0x13: // immediates
      // Only the right shifts have an alternative, in what the others take as immediate. A shift
      // with anything else there is an instruction of an extension.
      if (((f3 == 1) && (f7 != 0)) || ((f3 == 5) && (f7 != 0) && (f7 != 0x20))) {
        prv_fault("instruction %08" PRIx32, in);
      }
      prv_set(rd, prv_alu(f3, (f3 == 5) && (f7 == 0x20), rs1, imm_i));
      break;
    case 0x33:
      if (f7 == 1) {
        prv_set(rd, prv_muldiv(f3, rs1, rs2));
      } else if ((f7 == 0) || ((f7 == 0x20) && ((f3 == 0) || (f3 == 5)))) {
        // sub and sra are the only alternatives
        prv_set(rd, prv_alu(f3, f7 == 0x20, rs1, rs2));
      } else {
        prv_fault("instruction %08" PRIx32, in);
      }
      break;
    case 0x0f: // fence, fence.i
      if (f3 > 1) {
        prv_fault("instruction %08" PRIx32, in);
      }
      break;
    default:
      // Atomics, floats, CSRs and the calls of the environment are not of the ABI.
      prv_fault("instruction %08" PRIx32, in);
  }
  s_pc = next;
}

static void prv_step_16(uint32_t in) {
  const uint32_t f3 = prv_bits(in, 15, 13);
  const uint32_t rd = prv_bits(in, 11, 7);
  const uint32_t rs2 = prv_bits(in, 6, 2);
  // The registers the short forms name with three bits
  const uint32_t rd_short = 8 + prv_bits(in, 4, 2);
  const uint32_t rs1_short = 8 + prv_bits(in, 9, 7);
  const int32_t imm6 = prv_sign_extend((prv_bits(in, 12, 12) << 5) | prv_bits(in, 6, 2), 6);
  const uint32_t jump = (prv_bits(in, 12, 12) << 11) | (prv_bits(in, 8, 8) << 10) |
                        (prv_bits(in, 10, 9) << 8) | (prv_bits(in, 6, 6) << 7) |
                        (prv_bits(in, 7, 7) << 6) | (prv_bits(in, 2, 2) << 5) |
                        (prv_bits(in, 11, 11) << 4) | (prv_bits(in, 5, 3) << 1);
  const uint32_t branch = (prv_bits(in, 12, 12) << 8) | (prv_bits(in, 6, 5) << 6) |
                          (prv_bits(in, 2, 2) << 5) | (prv_bits(in, 11, 10) << 3) |
                          (prv_bits(in, 4, 3) << 1);
  const uint32_t word_offset =
      (prv_bits(in, 5, 5) << 6) | (prv_bits(in, 12, 10) << 3) | (prv_bits(in, 6, 6) << 2);
  uint32_t next = s_pc + 2;

  switch ((in & 3) | (f3 << 2)) {
    case 0x00: { // c.addi4spn
      const uint32_t imm = (prv_bits(in, 10, 7) << 6) | (prv_bits(in, 12, 11) << 4) |
                           (prv_bits(in, 5, 5) << 3) | (prv_bits(in, 6, 6) << 2);
      if (imm == 0) {
        prv_fault("instruction %04" PRIx32, in);
      }
      prv_set(rd_short, s_x[2] + imm);
      break;
    }
    case 0x08: // c.lw
      prv_set(rd_short, prv_load(s_x[rs1_short] + word_offset, 4));
      break;
    case 0x18: // c.sw
      prv_store(s_x[rs1_short] + word_offset, 4, s_x[rd_short]);
      break;
    case 0x01: // c.addi
      prv_set(rd, s_x[rd] + imm6);
      break;
    case 0x05: // c.jal
      prv_set(1, next);
      next = s_pc + prv_sign_extend(jump, 12);
      break;
    case 0x09: // c.li
      prv_set(rd, imm6);
      break;
    case 0x0d:
      if (rd == 2) { // c.addi16sp
        const uint32_t imm = (prv_bits(in, 12, 12) << 9) | (prv_bits(in, 4, 3) << 7) |
                             (prv_bits(in, 5, 5) << 6) | (prv_bits(in, 2, 2) << 5) |
                             (prv_bits(in, 6, 6) << 4);
        if (imm == 0) {
          prv_fault("instruction %04" PRIx32, in);
        }
        prv_set(2, s_x[2] + prv_sign_extend(imm, 10));
      } else { // c.lui
        if (imm6 == 0) {
          prv_fault("instruction %04" PRIx32, in);
        }
        prv_set(rd, (uint32_t)imm6 << 12);
      }
      break;
    case 0x11: {
      const uint32_t shift = prv_bits(in, 6, 2);
      // A shift by 32 or more is not one of a 32-bit register
      if ((prv_bits(in, 11, 10) < 2) && prv_bits(in, 12, 12)) {
        prv_fault("instruction %04" PRIx32, in);
      }
      switch (prv_bits(in, 11, 10)) {
        case 0: // c.srli
          prv_set(rs1_short, s_x[rs1_short] >> shift);
          break;
        case 1: // c.srai
          prv_set(rs1_short, (uint32_t)((int32_t)s_x[rs1_short] >> shift));
          break;
        case 2: // c.andi
          prv_set(rs1_short, s_x[rs1_short] & imm6);
          break;
        default: {
          if (prv_bits(in, 12, 12)) {
            prv_fault("instruction %04" PRIx32, in);
          }
          // c.sub, c.xor, c.or, c.and
          static const uint32_t s_f3[] = {0, 4, 6, 7};
          const uint32_t op = prv_bits(in, 6, 5);
          prv_set(rs1_short, prv_alu(s_f3[op], op == 0, s_x[rs1_short], s_x[rd_short]));
        }
      }
      break;
    }
    case 0x15: // c.j
      next = s_pc + prv_sign_extend(jump, 12);
      break;
    case 0x19: // c.beqz
    case 0x1d: // c.bnez
      if ((s_x[rs1_short] == 0) == (f3 == 6)) {
        next = s_pc + prv_sign_extend(branch, 9);
      }
      break;
    case 0x02: // c.slli
      if (prv_bits(in, 12, 12)) {
        prv_fault("instruction %04" PRIx32, in);
      }
      prv_set(rd, s_x[rd] << prv_bits(in, 6, 2));
      break;
    case 0x0a: { // c.lwsp
      const uint32_t offset =
          (prv_bits(in, 3, 2) << 6) | (prv_bits(in, 12, 12) << 5) | (prv_bits(in, 6, 4) << 2);
      if (rd == 0) {
        prv_fault("instruction %04" PRIx32, in);
      }
      prv_set(rd, prv_load(s_x[2] + offset, 4));
      break;
    }
    case 0x12:
      if (!prv_bits(in, 12, 12)) {
        if (rs2 == 0) { // c.jr
          if (rd == 0) {
            prv_fault("instruction %04" PRIx32, in);
          }
          next = s_x[rd] & ~1u;
        } else { // c.mv
          prv_set(rd, s_x[rs2]);
        }
      } else if (rs2 != 0) { // c.add
        prv_set(rd, s_x[rd] + s_x[rs2]);
      } else if (rd != 0) { // c.jalr
        const uint32_t target = s_x[rd] & ~1u;
        prv_set(1, next);
        next = target;
      } else {
        prv_fault("ebreak");
      }
      break;
    case 0x1a: { // c.swsp
      const uint32_t offset = (prv_bits(in, 8, 7) << 6) | (prv_bits(in, 12, 9) << 2);
      prv_store(s_x[2] + offset, 4, s_x[rs2]);
      break;
    }
    default:
      prv_fault("instruction %04" PRIx32, in);
  }
  s_pc = next;
}

//! A call through the table: say so, and return to the app
static void prv_call(void) {
  const uint32_t index = (s_pc - TRAP_BASE) / 4;
  // As the calling convention has the stack where a function is entered
  if (s_x[2] % 16) {
    prv_fault("call %" PRIu32 " with the stack at %08" PRIx32, index, s_x[2]);
  }
  printf("call %" PRIu32, index);
  for (int i = 0; i < 8; ++i) {
    printf(" %08" PRIx32, s_x[10 + i]);
  }
  printf("\n");
  for (int i = 0; i < 8; ++i) {
    const uint32_t address = s_x[10 + i];
    for (int r = REGION_APP; r <= REGION_STACK; ++r) {
      const struct region *region = &s_regions[r];
      if ((address < region->base) || ((address - region->base) >= region->size)) {
        continue;
      }
      uint32_t size = region->size - (address - region->base);
      size = (size < MEM_DUMP_SIZE) ? size : MEM_DUMP_SIZE;
      printf("mem %d ", i);
      for (uint32_t b = 0; b < size; ++b) {
        printf("%02x", region->data[address - region->base + b]);
      }
      printf("\n");
    }
  }

  const uint64_t value = s_has_return[index] ? s_returns[index] : SCRATCH_BASE;
  s_x[10] = (uint32_t)value;
  s_x[11] = (uint32_t)(value >> 32);
  // What a function need not keep is not kept
  for (int reg = 5; reg <= 7; ++reg) {
    s_x[reg] = 0xdeadbeef;
  }
  for (int reg = 12; reg <= 17; ++reg) {
    s_x[reg] = 0xdeadbeef;
  }
  for (int reg = 28; reg <= 31; ++reg) {
    s_x[reg] = 0xdeadbeef;
  }
  s_pc = s_x[1] & ~1u;
}

struct file {
  uint8_t *data;
  size_t size;
};

static int prv_read(void *ctx, size_t offset, void *buf, size_t len) {
  const struct file *file = ctx;
  if ((offset > file->size) || (len > (file->size - offset))) {
    return -EIO;
  }
  memcpy(buf, file->data + offset, len);
  return 0;
}

static uint32_t prv_address(void *ctx, const void *address) {
  const struct region *app = ctx;
  return app->base + (uint32_t)((const uint8_t *)address - app->data);
}

static uint8_t *prv_region(int index, uint32_t base, uint32_t size) {
  s_regions[index] = (struct region){.base = base, .size = size, .data = calloc(1, size)};
  return s_regions[index].data;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: %s APP.bin [INDEX=VALUE ...]\n", argv[0]);
    return 2;
  }
  for (int i = 2; i < argc; ++i) {
    char *end;
    const unsigned long index = strtoul(argv[i], &end, 0);
    if ((*end != '=') || (index >= TABLE_ENTRIES)) {
      fprintf(stderr, "%s: not INDEX=VALUE\n", argv[i]);
      return 2;
    }
    s_returns[index] = strtoull(end + 1, nullptr, 0);
    s_has_return[index] = true;
  }

  FILE *f = fopen(argv[1], "rb");
  if (!f) {
    perror(argv[1]);
    return 2;
  }
  struct file file = {.data = malloc(1 << 24)};
  file.size = fread(file.data, 1, 1 << 24, f);
  fclose(f);

  PebbleProcessInfo info;
  if ((file.size < sizeof(info)) || (memcmp(file.data, "PBLAPP", 6) != 0)) {
    fprintf(stderr, "%s: not an app binary\n", argv[1]);
    return 2;
  }
  memcpy(&info, file.data, sizeof(info));
  const size_t load_size = info.load_size | ((size_t)info.load_size_hi << 16);
  const size_t virtual_size = info.virtual_size | ((size_t)info.virtual_size_hi << 16);

  // The relocation table follows the image, and is read over the start of .bss
  const struct pbl_loader_image img = {
    .file_size = load_size,
    .mem_size = virtual_size,
    .header_size = sizeof(info),
    .reloc_offset = load_size,
    .reloc_count = info.num_reloc_entries,
  };
  const size_t table_end = load_size + (size_t)info.num_reloc_entries * sizeof(uint32_t);
  const size_t app_size = ((table_end > virtual_size) ? table_end : virtual_size) + 3u;
  uint8_t *app = prv_region(REGION_APP, APP_BASE, (uint32_t)(app_size & ~(size_t)3));
  const size_t segment_size = s_regions[REGION_APP].size;
  const struct pbl_loader_source src = {.read = prv_read, .ctx = &file};

  int ret = pbl_loader_copy(&img, &src, app, segment_size);
  if (ret == 0) {
    ret = pbl_loader_relocate(&img, &src, app, segment_size, prv_address, &s_regions[REGION_APP]);
  }
  if (ret < 0) {
    printf("fault load %d\n", ret);
    return 1;
  }
  if ((info.sym_table_addr % 4) || (info.sym_table_addr < sizeof(info)) ||
      (info.sym_table_addr > (virtual_size - 4)) || (info.offset >= load_size) ||
      (info.offset < sizeof(info)) || (info.offset % 2)) {
    printf("fault header\n");
    return 1;
  }
  const uint32_t table_address = TABLE_BASE;
  memcpy(app + info.sym_table_addr, &table_address, sizeof(table_address));

  uint8_t *table = prv_region(REGION_TABLE, TABLE_BASE, TABLE_ENTRIES * 4);
  for (uint32_t i = 0; i < TABLE_ENTRIES; ++i) {
    const uint32_t trap = TRAP_BASE + (i * 4);
    memcpy(table + (i * 4), &trap, sizeof(trap));
  }
  prv_region(REGION_STACK, STACK_BASE, STACK_SIZE);
  prv_region(REGION_SCRATCH, SCRATCH_BASE, SCRATCH_SIZE);

  s_x[1] = EXIT_ADDRESS;
  s_x[2] = STACK_BASE + STACK_SIZE;
  s_pc = APP_BASE + info.offset;

  for (uint32_t count = 0; count < MAX_INSTRUCTIONS; ++count) {
    if (s_pc == EXIT_ADDRESS) {
      if (s_x[2] != (STACK_BASE + STACK_SIZE)) {
        prv_fault("returned with the stack at %08" PRIx32, s_x[2]);
      }
      printf("exit %08" PRIx32 "\n", s_x[10]);
      return 0;
    }
    if ((s_pc >= TRAP_BASE) && (s_pc < (TRAP_BASE + (TABLE_ENTRIES * 4))) && !(s_pc % 4)) {
      prv_call();
      continue;
    }
    if ((s_pc < APP_BASE) || ((s_pc - APP_BASE) >= load_size)) {
      prv_fault("not in the app's code");
    }
    const uint32_t low = prv_load(s_pc, 2);
    if ((low & 3) == 3) {
      prv_step_32(low | (prv_load(s_pc + 2, 2) << 16));
    } else {
      prv_step_16(low);
    }
  }
  prv_fault("still running after %u instructions", MAX_INSTRUCTIONS);
}
