/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: (GPL-2.0-only OR BSD-2-Clause) */

#ifndef _DT_BINDINGS_INPUT_INPUT_H
#define _DT_BINDINGS_INPUT_INPUT_H

/* Key codes for linux,code, with the values of the Linux input event codes */
#define KEY_1          2
#define KEY_2          3
#define KEY_3          4
#define KEY_4          5
#define KEY_0          11
#define KEY_BACKSPACE  14
#define KEY_Q          16
#define KEY_W          17
#define KEY_E          18
#define KEY_R          19
#define KEY_T          20
#define KEY_Y          21
#define KEY_U          22
#define KEY_I          23
#define KEY_O          24
#define KEY_P          25
#define KEY_ENTER      28
#define KEY_A          30
#define KEY_S          31
#define KEY_D          32
#define KEY_F          33
#define KEY_G          34
#define KEY_H          35
#define KEY_J          36
#define KEY_K          37
#define KEY_L          38
#define KEY_LEFTSHIFT  42
#define KEY_Z          44
#define KEY_X          45
#define KEY_C          46
#define KEY_V          47
#define KEY_B          48
#define KEY_N          49
#define KEY_M          50
#define KEY_RIGHTSHIFT 54
#define KEY_LEFTALT    56
#define KEY_SPACE      57
#define KEY_RIGHTALT   100
#define KEY_UP         103
#define KEY_LEFT       105
#define KEY_RIGHT      106
#define KEY_DOWN       108
#define KEY_WAKEUP     143
#define KEY_BACK       158
#define KEY_HOMEPAGE   172
#define KEY_SELECT     0x161
#define KEY_DOLLAR     0x1b2
#define KEY_APPSELECT  0x244

/* Entry of linux,keymap: a key code at a row and column of a matrix */
#define MATRIX_KEY(row, col, code) \
  ((((row) & 0xFF) << 24) | (((col) & 0xFF) << 16) | ((code) & 0xFFFF))

/* Relative axes for linux,axis, with the values of the Linux input event codes */
#define REL_X     0x00
#define REL_Y     0x01
#define REL_WHEEL 0x08

#endif /* _DT_BINDINGS_INPUT_INPUT_H */
