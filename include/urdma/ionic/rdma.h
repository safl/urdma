// SPDX-FileCopyrightText: Simon A. F. Lund <os@safl.dk>
//
// SPDX-License-Identifier: BSD-3-Clause

/**
 * urdma ionic: the formats of the RDMA queues
 * ===========================================
 *
 * The entries of the RDMA admin queue, the RDMA admin commands, the entries
 * of send queues, completion queues and event queues, version 1, as the
 * device reads and writes them. The Linux RDMA
 * driver defines them in drivers/infiniband/hw/ionic/ionic_fw.h; they are
 * described here from that layout, for the part urdma uses.
 *
 * Unlike the device commands, most of these fields are big-endian. The
 * accessors below convert them.
 *
 * @file urdma/ionic/rdma.h
 */
#ifndef URDMA_IONIC_RDMA_H
#define URDMA_IONIC_RDMA_H

#include <endian.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/** log2 of the size of an RDMA admin queue entry; a command may span several */
#define URDMA_IONIC_ADMIN_WQE_STRIDE_LOG2 6
/** log2 of the size of a completion queue entry */
#define URDMA_IONIC_CQE_STRIDE_LOG2 5
/** log2 of the size of an event queue entry */
#define URDMA_IONIC_EQE_STRIDE_LOG2 2

/** RDMA admin opcodes, the part urdma uses */
enum urdma_ionic_admin_op {
	URDMA_IONIC_ADMIN_NOOP = 0,
	URDMA_IONIC_ADMIN_CREATE_CQ = 1,
	URDMA_IONIC_ADMIN_CREATE_QP = 2,
	URDMA_IONIC_ADMIN_CREATE_MR = 3,
	URDMA_IONIC_ADMIN_DESTROY_MR = 6,
	URDMA_IONIC_ADMIN_DESTROY_CQ = 8,
	URDMA_IONIC_ADMIN_MODIFY_QP = 9,
	URDMA_IONIC_ADMIN_DESTROY_QP = 11,
};

/** A table index that names no table, for the tbl_index fields */
#define URDMA_IONIC_TBL_INDEX_NONE 0xffffffffu

/** CREATE_CQ, 34 bytes; little-endian */
struct __attribute__((packed)) urdma_ionic_create_cq_cmd {
	uint32_t eq_id; ///< The event queue the CQ reports to
	uint8_t depth_log2;
	uint8_t stride_log2;
	uint8_t dir_size_log2;
	uint8_t page_size_log2; ///< log2 of the page size of the ring's pages
	uint32_t cq_flags;
	uint32_t id_ver; ///< The CQ's id
	uint32_t tbl_index;
	uint32_t map_count; ///< Pages: 1 when dma_addr is the ring, else entries of a page table
	uint64_t dma_addr;  ///< The ring, or its page table
	uint16_t dbid_flags;
};

/** CREATE_MR, 45 bytes; little-endian */
struct __attribute__((packed)) urdma_ionic_create_mr_cmd {
	uint64_t va;     ///< The address the region is accessed at
	uint64_t length; ///< Length of the region
	uint32_t pd_id;
	uint32_t id_ver;    ///< The MR's id, which is its lkey and rkey
	uint32_t tbl_index; ///< URDMA_IONIC_TBL_INDEX_NONE
	uint32_t map_count; ///< Pages: 1 when dma_addr is the region, else entries of a page table
	uint64_t dma_addr;  ///< The region, or its page table
	uint16_t dbid_flags; ///< URDMA_IONIC_MRF_*
	uint8_t pt_type;
	uint8_t dir_size_log2;
	uint8_t page_size_log2; ///< log2 of the page size of the region's pages
};

/** CREATE_QP, 64 bytes; little-endian except priv_flags */
struct __attribute__((packed)) urdma_ionic_create_qp_cmd {
	uint32_t pd_id;
	uint32_t priv_flags; ///< Big-endian
	uint32_t sq_cq_id;
	uint8_t sq_depth_log2;
	uint8_t sq_stride_log2;
	uint8_t sq_dir_size_log2;
	uint8_t sq_page_size_log2;
	uint32_t sq_tbl_index; ///< URDMA_IONIC_TBL_INDEX_NONE
	uint32_t sq_map_count;
	uint64_t sq_dma_addr;
	uint32_t rq_cq_id;
	uint8_t rq_depth_log2;
	uint8_t rq_stride_log2;
	uint8_t rq_dir_size_log2;
	uint8_t rq_page_size_log2;
	uint32_t rq_tbl_index_srq_id; ///< URDMA_IONIC_TBL_INDEX_NONE for a QP of its own RQ
	uint32_t rq_map_count;
	uint64_t rq_dma_addr;
	uint32_t id_ver; ///< The QP's id
	uint16_t dbid_flags;
	uint8_t type_state; ///< URDMA_IONIC_QPT_*
	uint8_t rsvd;
};

/** MODIFY_QP, 60 bytes; little-endian except where noted */
struct __attribute__((packed)) urdma_ionic_modify_qp_cmd {
	uint32_t attr_mask; ///< Big-endian, URDMA_IONIC_QP_ATTR_*: the fields that apply
	uint8_t dcqcn_profile;
	uint8_t tfp_csum_profile;
	uint16_t access_flags; ///< Big-endian, URDMA_IONIC_QPF_*
	uint32_t rq_psn;
	uint32_t sq_psn;
	uint32_t qkey_dest_qpn; ///< For RC, the destination QP's id
	uint32_t rate_limit_kbps;
	uint8_t pmtu;          ///< log2 of the path MTU
	uint8_t retry;         ///< Retry count, and the RNR retry count << 4
	uint8_t rnr_timer;     ///< The IB encoding of the minimum RNR NAK timer
	uint8_t retry_timeout; ///< The IB encoding of the local ACK timeout
	uint8_t rsq_depth;
	uint8_t rrq_depth;
	uint16_t pkey_id;
	uint32_t ah_id_len; ///< The length of the RoCE header at dma_addr << 24
	uint8_t en_pcp;
	uint8_t ip_dscp;
	uint8_t rsvd2;
	uint8_t type_state; ///< The new URDMA_IONIC_QPS_*, and the current one << 4
	uint32_t rrq_index;
	uint32_t rsq_index;
	uint64_t dma_addr; ///< The RoCE header
	uint32_t id_ver;   ///< The QP's id
};

/** Memory region flags of CREATE_MR */
enum urdma_ionic_mr_flags {
	URDMA_IONIC_MRF_LOCAL_WRITE = 1 << 0,
	URDMA_IONIC_MRF_REMOTE_WRITE = 1 << 1,
	URDMA_IONIC_MRF_REMOTE_READ = 1 << 2,
};

/** Queue pair access flags of MODIFY_QP */
enum urdma_ionic_qp_flags {
	URDMA_IONIC_QPF_REMOTE_WRITE = 1 << 0,
	URDMA_IONIC_QPF_REMOTE_READ = 1 << 1,
};

/** Queue pair types */
enum urdma_ionic_qp_type {
	URDMA_IONIC_QPT_RC = 0,
};

/** Queue pair states */
enum urdma_ionic_qp_state {
	URDMA_IONIC_QPS_RESET = 0,
	URDMA_IONIC_QPS_INIT = 1,
	URDMA_IONIC_QPS_RTR = 2,
	URDMA_IONIC_QPS_RTS = 3,
};

/** The attribute mask of MODIFY_QP, which takes the values of enum ibv_qp_attr_mask */
enum urdma_ionic_qp_attr {
	URDMA_IONIC_QP_ATTR_STATE = 1 << 0,
	URDMA_IONIC_QP_ATTR_ACCESS_FLAGS = 1 << 3,
	URDMA_IONIC_QP_ATTR_PKEY_INDEX = 1 << 4,
	URDMA_IONIC_QP_ATTR_PORT = 1 << 5,
	URDMA_IONIC_QP_ATTR_PATH_MTU = 1 << 8,
	URDMA_IONIC_QP_ATTR_TIMEOUT = 1 << 9,
	URDMA_IONIC_QP_ATTR_RETRY_CNT = 1 << 10,
	URDMA_IONIC_QP_ATTR_RNR_RETRY = 1 << 11,
	URDMA_IONIC_QP_ATTR_RQ_PSN = 1 << 12,
	URDMA_IONIC_QP_ATTR_MAX_QP_RD_ATOMIC = 1 << 13,
	URDMA_IONIC_QP_ATTR_MIN_RNR_TIMER = 1 << 15,
	URDMA_IONIC_QP_ATTR_SQ_PSN = 1 << 16,
	URDMA_IONIC_QP_ATTR_MAX_DEST_RD_ATOMIC = 1 << 17,
	URDMA_IONIC_QP_ATTR_DEST_QPN = 1 << 20,
};

/** Send queue opcodes */
enum urdma_ionic_wqe_op {
	URDMA_IONIC_OP_RDMA_WRITE = 4,
};

/** Send queue WQE flags */
enum urdma_ionic_wqe_flags {
	URDMA_IONIC_WQE_FLAG_SIG = 1 << 3, ///< Write a completion for the WQE
};

/** A scatter-gather element of a WQE; big-endian */
struct urdma_ionic_sge {
	uint64_t va;
	uint32_t len;
	uint32_t lkey;
};

/** A send queue WQE for an RDMA WRITE or READ, with its first SGE; big-endian except wqe_idx */
struct urdma_ionic_rdma_wqe {
	uint64_t wqe_idx;    ///< Returned in the completion, as the process's own byte order
	uint8_t op;          ///< enum urdma_ionic_wqe_op
	uint8_t num_sge_key; ///< Number of SGEs
	uint16_t flags;      ///< URDMA_IONIC_WQE_FLAG_*
	uint32_t imm_data_key;
	uint32_t remote_va_high;
	uint32_t remote_va_low;
	uint32_t remote_rkey;
	uint32_t length; ///< Total length of the SGEs
	struct urdma_ionic_sge sge[1];
};

/** An entry of the RDMA admin queue: a 4-byte header, then the command */
struct urdma_ionic_admin_wqe {
	uint8_t op; ///< enum urdma_ionic_admin_op
	uint8_t rsvd;
	uint16_t len;    ///< Length of the command, little-endian
	uint8_t cmd[60]; ///< The command, which may continue into the next entries
};

/** Completion type of an RDMA admin command */
#define URDMA_IONIC_CQE_TYPE_ADMIN 0
/** Completion type of a receive */
#define URDMA_IONIC_CQE_TYPE_RECV 1
/** Completion type of a send queue WQE, by message sequence number */
#define URDMA_IONIC_CQE_TYPE_SEND_MSN 2
/** Completion type of a send queue WQE, by WQE index */
#define URDMA_IONIC_CQE_TYPE_SEND_NPG 3

/** A completion queue entry, 32 bytes; the last word is written last */
struct urdma_ionic_cqe {
	uint8_t body[24];        ///< Depends on the type; an admin CQE starts with its cmd_idx
	uint32_t status_length;  ///< Big-endian: on error the status, else the length
	uint32_t qid_type_flags; ///< Big-endian: qid << 8, type << 5, error << 1, colour
};

/** The colour of a CQE, which flips each time the device wraps the ring */
static inline unsigned
urdma_ionic_cqe_color(const volatile struct urdma_ionic_cqe *cqe)
{
	return be32toh(cqe->qid_type_flags) & 1;
}

/** Whether the CQE reports an error, its status then in urdma_ionic_cqe_status_length() */
static inline unsigned
urdma_ionic_cqe_error(const struct urdma_ionic_cqe *cqe)
{
	return (be32toh(cqe->qid_type_flags) >> 1) & 1;
}

/** The type of the CQE, URDMA_IONIC_CQE_TYPE_* */
static inline unsigned
urdma_ionic_cqe_type(const struct urdma_ionic_cqe *cqe)
{
	return (be32toh(cqe->qid_type_flags) >> 5) & 0x7;
}

/** The queue the CQE completes an entry of */
static inline uint32_t
urdma_ionic_cqe_qid(const struct urdma_ionic_cqe *cqe)
{
	return be32toh(cqe->qid_type_flags) >> 8;
}

/** On error the status, else the length */
static inline uint32_t
urdma_ionic_cqe_status_length(const struct urdma_ionic_cqe *cqe)
{
	return be32toh(cqe->status_length);
}

/** An admin CQE: the index of the admin queue entry it completes */
static inline uint16_t
urdma_ionic_cqe_admin_cmd_idx(const struct urdma_ionic_cqe *cqe)
{
	uint16_t idx;

	memcpy(&idx, cqe->body, sizeof(idx));
	return be16toh(idx);
}

/** A send completion by WQE index: the wqe_idx of the WQE it completes */
static inline uint64_t
urdma_ionic_cqe_send_npg_wqe_idx(const struct urdma_ionic_cqe *cqe)
{
	uint64_t idx;

	memcpy(&idx, cqe->body + 16, sizeof(idx));
	return idx;
}

/// @cond
_Static_assert(sizeof(struct urdma_ionic_create_cq_cmd) == 34, "create_cq is 34 bytes");
_Static_assert(offsetof(struct urdma_ionic_create_cq_cmd, dma_addr) == 24, "dma_addr at 24");
_Static_assert(sizeof(struct urdma_ionic_create_mr_cmd) == 45, "create_mr is 45 bytes");
_Static_assert(offsetof(struct urdma_ionic_create_mr_cmd, dbid_flags) == 40, "dbid_flags at 40");
_Static_assert(sizeof(struct urdma_ionic_create_qp_cmd) == 64, "create_qp is 64 bytes");
_Static_assert(offsetof(struct urdma_ionic_create_qp_cmd, id_ver) == 56, "id_ver at 56");
_Static_assert(sizeof(struct urdma_ionic_modify_qp_cmd) == 60, "modify_qp is 60 bytes");
_Static_assert(offsetof(struct urdma_ionic_modify_qp_cmd, type_state) == 39, "type_state at 39");
_Static_assert(offsetof(struct urdma_ionic_modify_qp_cmd, dma_addr) == 48, "dma_addr at 48");
_Static_assert(offsetof(struct urdma_ionic_rdma_wqe, sge) == 32, "sge at 32");
_Static_assert(sizeof(struct urdma_ionic_rdma_wqe) == 48, "rdma_wqe is 48 bytes");
_Static_assert(sizeof(struct urdma_ionic_admin_wqe) == 64, "admin_wqe is 64 bytes");
_Static_assert(sizeof(struct urdma_ionic_cqe) == 32, "cqe is 32 bytes");
_Static_assert(offsetof(struct urdma_ionic_cqe, qid_type_flags) == 28, "qtf at 28");
/// @endcond

#endif /* URDMA_IONIC_RDMA_H */
