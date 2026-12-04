// SPDX-FileCopyrightText: Simon A. F. Lund <os@safl.dk>
//
// SPDX-License-Identifier: BSD-3-Clause

/**
 * urdma ionic: the register map and the device commands of the ionic NIC
 * =======================================================================
 *
 * The layouts are those of the Linux driver's ionic_if.h
 * (drivers/net/ethernet/pensando/ionic), written out for the part urdma uses.
 * Multi-byte fields are little-endian.
 *
 * @file urdma/ionic/regs.h
 */
#ifndef URDMA_IONIC_REGS_H
#define URDMA_IONIC_REGS_H

#include <stddef.h>
#include <stdint.h>

/** PCI vendor ID of AMD Pensando */
#define URDMA_IONIC_PCI_VENDOR 0x1dd8
/** PCI device ID of the ionic physical function */
#define URDMA_IONIC_PCI_DEVICE_PF 0x1002

/** Size of the register window at the start of BAR0; the MSI-X table may follow it */
#define URDMA_IONIC_BAR0_SIZE 0x8000

/** BAR0 offset of the device info registers */
#define URDMA_IONIC_DEV_INFO 0x0000
/** BAR0 offset of the device info signature, URDMA_IONIC_DEV_INFO_SIGNATURE */
#define URDMA_IONIC_DEV_INFO_SIGNATURE_OFS (URDMA_IONIC_DEV_INFO + 0x00)
/** BAR0 offset of the 32-bit word whose top byte is fw_status; bit 0 of fw_status is "running" */
#define URDMA_IONIC_DEV_INFO_STATUS_WORD_OFS (URDMA_IONIC_DEV_INFO + 0x04)
/** "DEVI", read at the start of BAR0 */
#define URDMA_IONIC_DEV_INFO_SIGNATURE 0x44455649

/** BAR0 offset of the device command registers */
#define URDMA_IONIC_DEV_CMD 0x0800
/** Written non-zero to run the command */
#define URDMA_IONIC_DEV_CMD_DOORBELL_OFS (URDMA_IONIC_DEV_CMD + 0x00)
/** Bit 0 is set by the device when the command has completed */
#define URDMA_IONIC_DEV_CMD_DONE_OFS (URDMA_IONIC_DEV_CMD + 0x04)
/** The 64-byte command */
#define URDMA_IONIC_DEV_CMD_CMD_OFS (URDMA_IONIC_DEV_CMD + 0x08)
/** The 16-byte completion */
#define URDMA_IONIC_DEV_CMD_COMP_OFS (URDMA_IONIC_DEV_CMD + 0x48)
/** The data window, which carries identities in and out of a command */
#define URDMA_IONIC_DEV_CMD_DATA_OFS (URDMA_IONIC_DEV_CMD + 0x88)
/** Length of the data window in 32-bit words */
#define URDMA_IONIC_DEV_CMD_DATA_WORDS 478

/** Device command opcodes, enum ionic_cmd_opcode */
enum urdma_ionic_cmd_opcode {
	URDMA_IONIC_CMD_NOP = 0,
	URDMA_IONIC_CMD_IDENTIFY = 1,
	URDMA_IONIC_CMD_RESET = 3,
	URDMA_IONIC_CMD_LIF_IDENTIFY = 20,
	URDMA_IONIC_CMD_LIF_INIT = 21,
	URDMA_IONIC_CMD_LIF_RESET = 22,
};

/** Completion status of a command, enum ionic_status_code; 0 is success */
enum urdma_ionic_status {
	URDMA_IONIC_RC_SUCCESS = 0,
	URDMA_IONIC_RC_EAGAIN = 9,
};

/** Version 1 of the device and the LIF identities */
#define URDMA_IONIC_IDENTITY_VERSION_1 1
/** LIF capability: Ethernet */
#define URDMA_IONIC_LIF_CAP_ETH (1ull << 0)
/** LIF capability: RDMA */
#define URDMA_IONIC_LIF_CAP_RDMA (1ull << 1)

/** Link status of a port that is up, IONIC_PORT_OPER_STATUS_UP */
#define URDMA_IONIC_PORT_OPER_STATUS_UP 1

/** IDENTIFY: the device identity comes in the data window */
struct urdma_ionic_identify_cmd {
	uint8_t opcode; ///< URDMA_IONIC_CMD_IDENTIFY
	uint8_t ver;    ///< The version of the identity asked for
};

/** LIF_IDENTIFY: the LIF identity comes in the data window */
struct urdma_ionic_lif_identify_cmd {
	uint8_t opcode; ///< URDMA_IONIC_CMD_LIF_IDENTIFY
	uint8_t type;   ///< 0, the classic LIF
	uint8_t ver;    ///< The version of the identity asked for
};

/** LIF_INIT */
struct urdma_ionic_lif_init_cmd {
	uint8_t opcode; ///< URDMA_IONIC_CMD_LIF_INIT
	uint8_t type;   ///< 0, the classic LIF
	uint16_t index; ///< The LIF
	uint32_t rsvd;
	uint64_t info_pa; ///< DMA address of the LIF's struct urdma_ionic_lif_info
};

/** A device command: opcode first, 64 bytes in all */
union urdma_ionic_dev_cmd {
	uint32_t words[16];                               ///< As the registers take it
	uint8_t opcode;                                   ///< enum urdma_ionic_cmd_opcode
	struct urdma_ionic_identify_cmd identify;         ///< IDENTIFY
	struct urdma_ionic_lif_identify_cmd lif_identify; ///< LIF_IDENTIFY
	struct urdma_ionic_lif_init_cmd lif_init;         ///< LIF_INIT
};

/** The completion of any device command, and of LIF_INIT */
struct urdma_ionic_dev_cmd_status {
	uint8_t status; ///< enum urdma_ionic_status
	uint8_t rsvd;
	uint16_t hw_index; ///< LIF_INIT: the hardware index of the LIF
};

/** A device command's completion, 16 bytes */
union urdma_ionic_dev_cmd_comp {
	uint32_t words[4];                      ///< As the registers give it
	struct urdma_ionic_dev_cmd_status comp; ///< The status, and what LIF_INIT returns
};

/** The device identity, read from the data window after IDENTIFY */
struct urdma_ionic_dev_identity {
	uint8_t version;
	uint8_t type;
	uint8_t rsvd[2];
	uint8_t nports;
	uint8_t rsvd2[3];
	uint32_t nlifs;
	uint32_t nintrs;
	uint32_t ndbpgs_per_lif; ///< Doorbell pages per LIF
	uint32_t intr_coal_mult;
	uint32_t intr_coal_div;
	uint32_t eq_count;
};

/** The start of the LIF identity, read from the data window after LIF_IDENTIFY */
struct urdma_ionic_lif_identity {
	uint64_t capabilities; ///< URDMA_IONIC_LIF_CAP_*
};

/** The LIF status the device writes into struct urdma_ionic_lif_info, struct ionic_lif_status */
struct urdma_ionic_lif_status {
	uint64_t eid;
	uint8_t port_num;
	uint8_t rsvd;
	uint16_t link_status; ///< URDMA_IONIC_PORT_OPER_STATUS_UP when the link is up
	uint32_t link_speed;  ///< In Mbit/s
	uint16_t link_down_count;
	uint8_t rsvd2[46];
};

/**
 * DMA memory the LIF reports to, given by LIF_INIT, struct ionic_lif_info
 *
 * The device writes the status when the LIF is initialized and later the
 * statistics, which follow and are not laid out here.
 */
struct urdma_ionic_lif_info {
	uint32_t config[64]; ///< union ionic_lif_config
	struct urdma_ionic_lif_status status;
};

/// @cond
_Static_assert(sizeof(union urdma_ionic_dev_cmd) == 64, "dev_cmd is 64 bytes");
_Static_assert(sizeof(union urdma_ionic_dev_cmd_comp) == 16, "dev_cmd_comp is 16 bytes");
_Static_assert(offsetof(struct urdma_ionic_lif_init_cmd, info_pa) == 8, "info_pa at 8");
_Static_assert(offsetof(struct urdma_ionic_dev_identity, nlifs) == 8, "nlifs at 8");
_Static_assert(offsetof(struct urdma_ionic_lif_status, link_status) == 10, "link_status at 10");
_Static_assert(sizeof(struct urdma_ionic_lif_status) == 64, "lif_status is 64 bytes");
_Static_assert(sizeof(struct urdma_ionic_lif_info) == 256 + 64, "status at 256");
/// @endcond

#endif /* URDMA_IONIC_REGS_H */
