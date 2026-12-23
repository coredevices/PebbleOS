/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_esc EtherCAT slave controller
 * @ingroup drivers
 * @brief EtherCAT slave controller (ESC) class.
 *
 * An EtherCAT slave controller is a struct pbl_esc device: the ESC memory, registers from 0x0000
 * and process data RAM from 0x1000, as seen from its process data interface (PDI), and its
 * interrupts. The EtherCAT stack drives the state machine, the mailbox and the process data
 * through it; the frames on the wire are handled by the controller.
 *
 * @code{.c}
 * static void prv_events(const struct pbl_esc *esc, uint32_t events, void *arg) {
 *   // Interrupt context: defer the ESC accesses to a thread
 * }
 *
 * uint16_t al_status;
 *
 * ret = pbl_esc_read(ESC, PBL_ESC_REG_AL_STATUS, &al_status, sizeof(al_status));
 * ret = pbl_esc_set_callback(ESC, prv_events, nullptr);
 * @endcode
 *
 * Values in the ESC memory are little-endian. Accesses lock the controller, so they are made from
 * threads, never interrupts. A read or write touches exactly the bytes asked for: the
 * SyncManagers hand buffers over on the accesses to their first and last bytes.
 *
 * The callback is called when new events are pending, not again for those left pending: the user
 * handles them until the AL event request register shows none of the mask, then waits for the
 * next call.
 * @{
 */

/**
 * @name ESC registers
 * @{
 */
#define PBL_ESC_REG_TYPE             0x0000U
#define PBL_ESC_REG_REVISION         0x0001U
#define PBL_ESC_REG_BUILD            0x0002U
#define PBL_ESC_REG_FMMU_NUM         0x0004U
#define PBL_ESC_REG_SM_NUM           0x0005U
#define PBL_ESC_REG_RAM_SIZE         0x0006U
#define PBL_ESC_REG_PORT_DESC        0x0007U
#define PBL_ESC_REG_FEATURES         0x0008U
#define PBL_ESC_REG_STATION_ADDR     0x0010U
#define PBL_ESC_REG_STATION_ALIAS    0x0012U
#define PBL_ESC_REG_DL_CONTROL       0x0100U
#define PBL_ESC_REG_DL_STATUS        0x0110U
#define PBL_ESC_REG_AL_CONTROL       0x0120U
#define PBL_ESC_REG_AL_STATUS        0x0130U
#define PBL_ESC_REG_AL_STATUS_CODE   0x0134U
#define PBL_ESC_REG_PDI_CONTROL      0x0140U
#define PBL_ESC_REG_ESC_CONFIG       0x0141U
#define PBL_ESC_REG_PDI_CONFIG       0x0150U
#define PBL_ESC_REG_SYNC_CONFIG      0x0151U
#define PBL_ESC_REG_PDI_CONFIG_EXT   0x0152U
#define PBL_ESC_REG_ECAT_EVENT_MASK  0x0200U
#define PBL_ESC_REG_AL_EVENT_MASK    0x0204U
#define PBL_ESC_REG_ECAT_EVENT       0x0210U
#define PBL_ESC_REG_AL_EVENT         0x0220U
#define PBL_ESC_REG_WD_DIVIDER       0x0400U
#define PBL_ESC_REG_WD_TIME_PDI      0x0410U
#define PBL_ESC_REG_WD_TIME_PD       0x0420U
#define PBL_ESC_REG_WD_STATUS_PD     0x0440U
#define PBL_ESC_REG_WD_COUNTER_PD    0x0442U
#define PBL_ESC_REG_WD_COUNTER_PDI   0x0443U
#define PBL_ESC_REG_SII_CONFIG       0x0500U
#define PBL_ESC_REG_SII_PDI_ACCESS   0x0501U
#define PBL_ESC_REG_SII_CONTROL      0x0502U
#define PBL_ESC_REG_SII_ADDRESS      0x0504U
#define PBL_ESC_REG_SII_DATA         0x0508U
#define PBL_ESC_REG_FMMU(n)          (0x0600U + 0x10U * (n))
#define PBL_ESC_REG_SM(n)            (0x0800U + 0x08U * (n))
#define PBL_ESC_REG_DC_RECV_TIME     0x0900U
#define PBL_ESC_REG_DC_SYSTEM_TIME   0x0910U
#define PBL_ESC_REG_DC_RECV_TIME_PU  0x0918U
#define PBL_ESC_REG_DC_SYSTEM_OFFSET 0x0920U
#define PBL_ESC_REG_DC_SYSTEM_DELAY  0x0928U
#define PBL_ESC_REG_DC_SYSTEM_DIFF   0x092cU
#define PBL_ESC_REG_DC_CYCLIC_UNIT   0x0980U
#define PBL_ESC_REG_DC_ACTIVATION    0x0981U
#define PBL_ESC_REG_DC_PULSE_LENGTH  0x0982U
#define PBL_ESC_REG_DC_START_TIME    0x0990U
#define PBL_ESC_REG_DC_SYNC1_TIME    0x0998U
#define PBL_ESC_REG_DC_SYNC0_CYCLE   0x09a0U
#define PBL_ESC_REG_DC_SYNC1_CYCLE   0x09a4U
#define PBL_ESC_REG_DC_LATCH_CONTROL 0x09a8U
#define PBL_ESC_REG_DC_SYNC0_STATUS  0x098eU
#define PBL_ESC_REG_DC_SYNC1_STATUS  0x098fU
#define PBL_ESC_REG_USER_RAM         0x0f80U
/** First address of the process data RAM. */
#define PBL_ESC_RAM_START 0x1000U
/** @} */

/**
 * @name Information and data link bits
 * @{
 */
#define PBL_ESC_FEATURE_FMMU_BYTE PBL_BIT(0)
#define PBL_ESC_FEATURE_DC        PBL_BIT(2)
#define PBL_ESC_FEATURE_DC_64     PBL_BIT(3)

#define PBL_ESC_DL_CONTROL_FWD_RULE PBL_BIT(0)
#define PBL_ESC_DL_CONTROL_ALIAS    PBL_BIT(24)

#define PBL_ESC_DL_STATUS_PDI_OP  PBL_BIT(0)
#define PBL_ESC_DL_STATUS_PDI_WD  PBL_BIT(1)
#define PBL_ESC_DL_STATUS_LINK(n) PBL_BIT(4 + (n))
#define PBL_ESC_DL_STATUS_LOOP(n) PBL_BIT(8 + 2 * (n))
#define PBL_ESC_DL_STATUS_COM(n)  PBL_BIT(9 + 2 * (n))

#define PBL_ESC_CONFIG_EMULATION PBL_BIT(0)

#define PBL_ESC_SYNC_CONFIG_SYNC0_AL_EVENT PBL_BIT(3)
#define PBL_ESC_SYNC_CONFIG_SYNC1_AL_EVENT PBL_BIT(7)
/** @} */

/**
 * @name ECAT event bits, of the ECAT event request and mask registers
 * @{
 */
#define PBL_ESC_ECAT_EVENT_LATCH     PBL_BIT(0)
#define PBL_ESC_ECAT_EVENT_DL_STATUS PBL_BIT(2)
#define PBL_ESC_ECAT_EVENT_AL_STATUS PBL_BIT(3)
#define PBL_ESC_ECAT_EVENT_SM(n)     PBL_BIT(4 + (n))
/** @} */

/**
 * @name SII EEPROM control and status bits
 * @{
 */
#define PBL_ESC_SII_CONTROL_WRITE_EN   PBL_BIT(0)
#define PBL_ESC_SII_CONTROL_EMULATION  PBL_BIT(5)
#define PBL_ESC_SII_CONTROL_READ_8     PBL_BIT(6)
#define PBL_ESC_SII_CONTROL_ADDR_2     PBL_BIT(7)
#define PBL_ESC_SII_CONTROL_CMD        (0x7U << 8)
#define PBL_ESC_SII_CONTROL_CMD_READ   (0x1U << 8)
#define PBL_ESC_SII_CONTROL_CMD_WRITE  (0x2U << 8)
#define PBL_ESC_SII_CONTROL_CMD_RELOAD (0x4U << 8)
#define PBL_ESC_SII_CONTROL_CSUM_ERR   PBL_BIT(11)
#define PBL_ESC_SII_CONTROL_LOAD_ERR   PBL_BIT(12)
#define PBL_ESC_SII_CONTROL_ACK_ERR    PBL_BIT(13)
#define PBL_ESC_SII_CONTROL_WRITE_ERR  PBL_BIT(14)
#define PBL_ESC_SII_CONTROL_BUSY       PBL_BIT(15)
/** @} */

/**
 * @name FMMU register offsets and bits
 * @{
 */
#define PBL_ESC_FMMU_LOG_START      0x0U
#define PBL_ESC_FMMU_LEN            0x4U
#define PBL_ESC_FMMU_LOG_START_BIT  0x6U
#define PBL_ESC_FMMU_LOG_STOP_BIT   0x7U
#define PBL_ESC_FMMU_PHYS_START     0x8U
#define PBL_ESC_FMMU_PHYS_START_BIT 0xaU
#define PBL_ESC_FMMU_TYPE           0xbU
#define PBL_ESC_FMMU_ACTIVATE       0xcU

#define PBL_ESC_FMMU_TYPE_READ       PBL_BIT(0)
#define PBL_ESC_FMMU_TYPE_WRITE      PBL_BIT(1)
#define PBL_ESC_FMMU_ACTIVATE_ENABLE PBL_BIT(0)
/** @} */

/**
 * @name Distributed clocks bits
 * @{
 */
#define PBL_ESC_DC_ACTIVATION_CYCLIC PBL_BIT(0)
#define PBL_ESC_DC_ACTIVATION_SYNC0  PBL_BIT(1)
#define PBL_ESC_DC_ACTIVATION_SYNC1  PBL_BIT(2)

#define PBL_ESC_DC_SYNC_STATUS PBL_BIT(0)
/** @} */

/**
 * @name SyncManager register offsets and bits
 * @{
 */
#define PBL_ESC_SM_START       0x0U
#define PBL_ESC_SM_LEN         0x2U
#define PBL_ESC_SM_CONTROL     0x4U
#define PBL_ESC_SM_STATUS      0x5U
#define PBL_ESC_SM_ACTIVATE    0x6U
#define PBL_ESC_SM_PDI_CONTROL 0x7U

#define PBL_ESC_SM_CONTROL_BUFFERED 0x00U
#define PBL_ESC_SM_CONTROL_MAILBOX  0x02U
#define PBL_ESC_SM_CONTROL_MODE     0x03U
#define PBL_ESC_SM_CONTROL_READ     0x00U
#define PBL_ESC_SM_CONTROL_WRITE    0x04U
#define PBL_ESC_SM_CONTROL_DIR      0x0cU
#define PBL_ESC_SM_CONTROL_ECAT_IRQ PBL_BIT(4)
#define PBL_ESC_SM_CONTROL_PDI_IRQ  PBL_BIT(5)
#define PBL_ESC_SM_CONTROL_WD       PBL_BIT(6)

#define PBL_ESC_SM_STATUS_WRITTEN  PBL_BIT(0)
#define PBL_ESC_SM_STATUS_READ     PBL_BIT(1)
#define PBL_ESC_SM_STATUS_MBX_FULL PBL_BIT(3)
#define PBL_ESC_SM_STATUS_BUFFER   (PBL_BIT(4) | PBL_BIT(5))
#define PBL_ESC_SM_STATUS_RD_OPEN  PBL_BIT(6)
#define PBL_ESC_SM_STATUS_WR_OPEN  PBL_BIT(7)

#define PBL_ESC_SM_ACTIVATE_ENABLE PBL_BIT(0)
#define PBL_ESC_SM_ACTIVATE_REPEAT PBL_BIT(1)

#define PBL_ESC_SM_PDI_DEACTIVATE PBL_BIT(0)
#define PBL_ESC_SM_PDI_REPEAT_ACK PBL_BIT(1)
/** @} */

/**
 * @name AL event bits, of the AL event request and mask registers
 * @{
 */
#define PBL_ESC_AL_EVENT_CONTROL   PBL_BIT(0)
#define PBL_ESC_AL_EVENT_LATCH     PBL_BIT(1)
#define PBL_ESC_AL_EVENT_SYNC0     PBL_BIT(2)
#define PBL_ESC_AL_EVENT_SYNC1     PBL_BIT(3)
#define PBL_ESC_AL_EVENT_SM_CHANGE PBL_BIT(4)
#define PBL_ESC_AL_EVENT_EEPROM    PBL_BIT(5)
#define PBL_ESC_AL_EVENT_WD_PD     PBL_BIT(6)
#define PBL_ESC_AL_EVENT_SM(n)     PBL_BIT(8 + (n))
/** @} */

/**
 * @name AL states, of the AL control and status registers
 * @{
 */
#define PBL_ESC_AL_STATE_INIT   0x01U
#define PBL_ESC_AL_STATE_PREOP  0x02U
#define PBL_ESC_AL_STATE_BOOT   0x03U
#define PBL_ESC_AL_STATE_SAFEOP 0x04U
#define PBL_ESC_AL_STATE_OP     0x08U
#define PBL_ESC_AL_STATE_MASK   0x0fU
/** Error acknowledge in the control register, error indication in the status register. */
#define PBL_ESC_AL_STATE_ERROR PBL_BIT(4)
/** @} */

/**
 * @name Events
 * @{
 */
/** PDI interrupt: an event of the AL event request register (0x0220) is pending. */
#define PBL_ESC_EVENT_IRQ PBL_BIT(0)
/** Distributed clocks SYNC0 pulse. */
#define PBL_ESC_EVENT_SYNC0 PBL_BIT(1)
/** Distributed clocks SYNC1 pulse. */
#define PBL_ESC_EVENT_SYNC1 PBL_BIT(2)
/** @} */

struct pbl_esc;

/**
 * @brief Event callback, called from interrupt context.
 *
 * @param esc Controller.
 * @param events Events, @c PBL_ESC_EVENT_* flags.
 * @param arg Callback argument.
 */
typedef void (*pbl_esc_callback_t)(const struct pbl_esc *esc, uint32_t events, void *arg);

/** @brief The controller of the board's EtherCAT ports. */
extern const struct pbl_esc *const ESC;

/**
 * @brief Read ESC memory.
 *
 * @param esc Controller.
 * @param addr Address.
 * @param[out] buf Data.
 * @param len Length in bytes.
 * @return 0, @c -ENODEV if the controller is not ready, @c -EINVAL past the end of the ESC
 * memory, or a negative errno.
 */
int pbl_esc_read(const struct pbl_esc *esc, uint16_t addr, void *buf, size_t len);

/**
 * @brief Write ESC memory.
 *
 * @param esc Controller.
 * @param addr Address.
 * @param buf Data.
 * @param len Length in bytes.
 * @return 0, @c -ENODEV if the controller is not ready, @c -EINVAL past the end of the ESC
 * memory, or a negative errno.
 */
int pbl_esc_write(const struct pbl_esc *esc, uint16_t addr, const void *buf, size_t len);

/**
 * @brief Set the event callback, and enable the controller's interrupts.
 *
 * Which AL events raise the PDI interrupt is set in the AL event mask register (0x0204).
 *
 * @param esc Controller.
 * @param cb Callback, or NULL to disable the interrupts.
 * @param arg Callback argument.
 * @return 0, @c -ENOTSUP if the controller has no interrupt, @c -ENODEV if the controller is not
 * ready, or a negative errno.
 */
int pbl_esc_set_callback(const struct pbl_esc *esc, pbl_esc_callback_t cb, void *arg);

/**
 * @brief Give the controller the content of its SII EEPROM, on controllers whose EEPROM the PDI
 * emulates.
 *
 * @param esc Controller.
 * @param sii EEPROM content, its bytes as the EEPROM holds them (little-endian words), kept by
 * the caller.
 * @param len Length in bytes.
 * @return 0, @c -ENOTSUP if the controller reads a real EEPROM, @c -ENODEV if the controller is
 * not ready, or a negative errno.
 */
int pbl_esc_set_sii(const struct pbl_esc *esc, const void *sii, size_t len);

/** @} */
