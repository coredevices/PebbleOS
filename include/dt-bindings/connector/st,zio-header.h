/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: (GPL-2.0-only OR BSD-2-Clause) */

#ifndef _DT_BINDINGS_CONNECTOR_ST_ZIO_HEADER_H
#define _DT_BINDINGS_CONNECTOR_ST_ZIO_HEADER_H

/* Pins of the ST Zio header, as gpio-map and interrupt-map take them: A0 to A8 and D0 to D72 */
#define ST_ZIO_A(n) (n)
#define ST_ZIO_D(n) (9 + (n))

#endif /* _DT_BINDINGS_CONNECTOR_ST_ZIO_HEADER_H */
