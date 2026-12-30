/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>
#include <pbl/wire/wire.h>

PBL_WEAK struct pbl_wire_domain pbl_wire_sys_workq;

PBL_WEAK const struct pbl_wire_domain_ops pbl_wire__workq_ops;

PBL_WEAK void pbl_wire__dispatch(struct pbl_wire_channel *chan, void *data) {
}

PBL_WEAK void pbl_wire__changed_run(struct pbl_work *work) {
}

PBL_WEAK void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
}

PBL_WEAK void pbl_wire_unsubscribe(struct pbl_wire_subscriber *subscriber) {
}

PBL_WEAK void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
}

PBL_WEAK void pbl_wire_domain_clear(struct pbl_wire_domain *domain) {
}

PBL_WEAK void pbl_wire_publish_except(struct pbl_wire_channel *chan,
                                      const struct pbl_wire_domain *except, void *data) {
}
