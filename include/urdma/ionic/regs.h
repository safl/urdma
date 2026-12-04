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
	URDMA_IONIC_CMD_Q_INIT = 40,
	URDMA_IONIC_CMD_RDMA_RESET_LIF = 50,
	URDMA_IONIC_CMD_RDMA_CREATE_EQ = 51,
	URDMA_IONIC_CMD_RDMA_CREATE_CQ = 52,
	URDMA_IONIC_CMD_RDMA_CREATE_ADMINQ = 53,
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

/** Queue type of the Ethernet admin queue, IONIC_QTYPE_ADMINQ */
#define URDMA_IONIC_QTYPE_ADMINQ 0
/** Q_INIT flag: enable the queue */
#define URDMA_IONIC_QINIT_F_ENA 0x02
/** Q_INIT interrupt index of a queue without an interrupt, so it is polled */
#define URDMA_IONIC_INTR_NONE 0xffff

/** Size of a doorbell page; a LIF has ndbpgs_per_lif of them in the doorbell BAR */
#define URDMA_IONIC_DBPAGE_SIZE 4096
/** A doorbell's queue id field, written with the producer index; a queue type has one 64-bit
 * doorbell in the page, at its queue type times 8 */
#define URDMA_IONIC_DBELL_QID(qid) ((uint64_t)(qid) << 24)
/** A doorbell's ring field: 0 posts work, 1 arms a CQ */
#define URDMA_IONIC_DBELL_RING(ring) ((uint64_t)(ring) << 16)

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

/** Q_INIT, which the Ethernet admin queue is created with */
struct __attribute__((packed)) urdma_ionic_q_init_cmd {
	uint8_t opcode; ///< URDMA_IONIC_CMD_Q_INIT
	uint8_t rsvd;
	uint16_t lif_index;    ///< The LIF
	uint8_t type;          ///< The queue type, URDMA_IONIC_QTYPE_ADMINQ
	uint8_t ver;           ///< The version of the queue type
	uint8_t rsvd1[2];      ///< Reserved
	uint32_t index;        ///< The queue's index among the LIF's queues of its type
	uint16_t pid;          ///< The doorbell page
	uint16_t intr_index;   ///< The interrupt, or URDMA_IONIC_INTR_NONE
	uint16_t flags;        ///< URDMA_IONIC_QINIT_F_*
	uint8_t cos;           ///< Class of service
	uint8_t ring_size;     ///< log2 of the number of descriptors
	uint64_t ring_base;    ///< DMA address of the descriptor ring
	uint64_t cq_ring_base; ///< DMA address of the completion ring
};

/** A device command: opcode first, 64 bytes in all */
union urdma_ionic_dev_cmd {
	uint32_t words[16];                               ///< As the registers take it
	uint8_t opcode;                                   ///< enum urdma_ionic_cmd_opcode
	struct urdma_ionic_identify_cmd identify;         ///< IDENTIFY
	struct urdma_ionic_lif_identify_cmd lif_identify; ///< LIF_IDENTIFY
	struct urdma_ionic_lif_init_cmd lif_init;         ///< LIF_INIT
	struct urdma_ionic_q_init_cmd q_init;             ///< Q_INIT
};

/** The completion of any device command, and of LIF_INIT */
struct urdma_ionic_dev_cmd_status {
	uint8_t status; ///< enum urdma_ionic_status
	uint8_t rsvd;
	uint16_t hw_index; ///< LIF_INIT: the hardware index of the LIF
};

/** What Q_INIT completes with */
struct urdma_ionic_q_init_status {
	uint8_t status; ///< enum urdma_ionic_status
	uint8_t rsvd;
	uint16_t comp_index;
	uint32_t hw_index; ///< The queue id its doorbells carry
	uint8_t hw_type;   ///< The queue type its doorbells are rung at
};

/** A device command's completion, 16 bytes */
union urdma_ionic_dev_cmd_comp {
	uint32_t words[4];                       ///< As the registers give it
	struct urdma_ionic_dev_cmd_status comp;  ///< The status, and what LIF_INIT returns
	struct urdma_ionic_q_init_status q_init; ///< What Q_INIT returns
};

/** RDMA_RESET_LIF, posted on the Ethernet admin queue */
struct urdma_ionic_rdma_reset_cmd {
	uint8_t opcode; ///< URDMA_IONIC_CMD_RDMA_RESET_LIF
	uint8_t rsvd;
	uint16_t lif_index; ///< The LIF
};

/** RDMA_CREATE_EQ, _CQ and _ADMINQ, posted on the Ethernet admin queue */
struct urdma_ionic_rdma_queue_cmd {
	uint8_t opcode; ///< URDMA_IONIC_CMD_RDMA_CREATE_*
	uint8_t rsvd;
	uint16_t lif_index;  ///< The LIF
	uint32_t qid_ver;    ///< The queue id
	uint32_t cid;        ///< EQ: its interrupt; CQ: its EQ; ADMINQ: its CQ
	uint16_t dbid;       ///< The doorbell page the process rings, 0 as the Linux driver's
	uint8_t depth_log2;  ///< log2 of the number of entries
	uint8_t stride_log2; ///< log2 of the size of an entry
	uint64_t dma_addr;   ///< DMA address of the ring, contiguous
};

/** A command on the Ethernet admin queue, 64 bytes */
union urdma_ionic_admin_cmd {
	uint32_t words[16];                           ///< As the ring holds it
	uint8_t opcode;                               ///< enum urdma_ionic_cmd_opcode
	struct urdma_ionic_rdma_reset_cmd rdma_reset; ///< RDMA_RESET_LIF
	struct urdma_ionic_rdma_queue_cmd rdma_queue; ///< RDMA_CREATE_*
};

/** A completion on the Ethernet admin queue's completion ring, 16 bytes */
struct urdma_ionic_admin_comp {
	uint8_t status; ///< enum urdma_ionic_status
	uint8_t rsvd;
	uint16_t comp_index;  ///< The index of the command completed
	uint8_t cmd_data[11]; ///< What the command returns
	uint8_t color;        ///< Bit 7 is the colour, which flips each time the ring wraps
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

/** One of the RDMA queue types of a LIF, struct ionic_lif_logical_qtype */
struct urdma_ionic_lif_qtype {
	uint8_t qtype; ///< The queue type its doorbells are rung at
	uint8_t rsvd[3];
	uint32_t qid_count; ///< How many queues of the type the LIF has
	uint32_t qid_base;  ///< The id of the first of them
};

/** The RDMA part of the LIF identity */
struct __attribute__((packed)) urdma_ionic_lif_rdma_identity {
	uint8_t version;       ///< The version of the RDMA queue formats
	uint8_t qp_opcodes;    ///< How many QP opcodes the device knows
	uint8_t admin_opcodes; ///< How many RDMA admin opcodes the device knows
	uint8_t minor_version;
	uint32_t npts_per_lif; ///< Page table entries
	uint32_t nmrs_per_lif; ///< Memory regions
	uint32_t nahs_per_lif; ///< Address handles
	uint8_t max_stride;    ///< log2 of the largest WQE
	uint8_t cl_stride;
	uint8_t pte_stride;
	uint8_t rrq_stride;
	uint8_t rsq_stride;
	uint8_t dcqcn_profiles;
	uint8_t udma_shift;
	uint8_t rsvd_dimensions;
	uint64_t page_size_cap;                ///< The page sizes the device takes, as a bitmask
	struct urdma_ionic_lif_qtype aq_qtype; ///< RDMA admin queues
	struct urdma_ionic_lif_qtype sq_qtype; ///< Send queues
	struct urdma_ionic_lif_qtype rq_qtype; ///< Receive queues
	struct urdma_ionic_lif_qtype cq_qtype; ///< Completion queues
	struct urdma_ionic_lif_qtype eq_qtype; ///< Event queues
};

/** The LIF identity, read from the data window after LIF_IDENTIFY: what urdma uses of it */
struct __attribute__((packed)) urdma_ionic_lif_identity {
	uint64_t capabilities;                     ///< URDMA_IONIC_LIF_CAP_*
	uint8_t eth[384];                          ///< The Ethernet part, which urdma does not use
	struct urdma_ionic_lif_rdma_identity rdma; ///< The RDMA part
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
_Static_assert(sizeof(struct urdma_ionic_q_init_cmd) == 36, "q_init through cq_ring_base");
_Static_assert(offsetof(struct urdma_ionic_q_init_cmd, ring_base) == 20, "ring_base at 20");
_Static_assert(offsetof(struct urdma_ionic_q_init_status, hw_type) == 8, "hw_type at 8");
_Static_assert(offsetof(struct urdma_ionic_rdma_queue_cmd, dma_addr) == 16, "dma_addr at 16");
_Static_assert(sizeof(union urdma_ionic_admin_cmd) == 64, "admin_cmd is 64 bytes");
_Static_assert(sizeof(struct urdma_ionic_admin_comp) == 16, "admin_comp is 16 bytes");
_Static_assert(offsetof(struct urdma_ionic_lif_identity, rdma) == 392, "rdma at 392");
_Static_assert(offsetof(struct urdma_ionic_lif_rdma_identity, aq_qtype) == 32, "aq_qtype at 32");
_Static_assert(sizeof(struct urdma_ionic_lif_qtype) == 12, "lif_qtype is 12 bytes");
/// @endcond

#endif /* URDMA_IONIC_REGS_H */
