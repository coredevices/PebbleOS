/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: (GPL-2.0-only OR BSD-2-Clause) */

#ifndef _DT_BINDINGS_CONNECTOR_ST_MORPHO_HEADER_H
#define _DT_BINDINGS_CONNECTOR_ST_MORPHO_HEADER_H

/*
 * Pins of the ST morpho header, as gpio-map and interrupt-map take them: pin n, from 1, of the
 * left and of the right connector
 */
#define ST_MORPHO_L(n) (n)
#define ST_MORPHO_R(n) (128 + (n))

#endif /* _DT_BINDINGS_CONNECTOR_ST_MORPHO_HEADER_H */
