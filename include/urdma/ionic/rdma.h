// SPDX-FileCopyrightText: Simon A. F. Lund <os@safl.dk>
//
// SPDX-License-Identifier: BSD-3-Clause

/**
 * urdma ionic: the formats of the RDMA queues
 * ===========================================
 *
 * The entries of the RDMA admin queue, of completion queues and of event
 * queues, version 1, as the device reads and writes them. The Linux RDMA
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

/** RDMA admin opcodes */
enum urdma_ionic_admin_op {
	URDMA_IONIC_ADMIN_NOOP = 0,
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

/// @cond
_Static_assert(sizeof(struct urdma_ionic_admin_wqe) == 64, "admin_wqe is 64 bytes");
_Static_assert(sizeof(struct urdma_ionic_cqe) == 32, "cqe is 32 bytes");
_Static_assert(offsetof(struct urdma_ionic_cqe, qid_type_flags) == 28, "qtf at 28");
/// @endcond

#endif /* URDMA_IONIC_RDMA_H */
