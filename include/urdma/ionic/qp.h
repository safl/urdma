// SPDX-FileCopyrightText: Simon A. F. Lund <os@safl.dk>
//
// SPDX-License-Identifier: BSD-3-Clause

/**
 * urdma ionic: completion queues, memory regions and queue pairs
 * ==============================================================
 *
 * Created by commands on the RDMA admin queue, see urdma/ionic/adminq.h. The
 * device reads a ring or a memory region through a page table of 4 KiB pages,
 * unless it fits one page, which the command then names directly.
 *
 * Every queue is polled. A WQE is posted with its completion requested, and
 * the caller polls the completion queue for it.
 *
 * @file urdma/ionic/qp.h
 */
#ifndef URDMA_IONIC_QP_H
#define URDMA_IONIC_QP_H

#include <urdma/ionic/adminq.h>

/** log2 of the page size of the page tables urdma gives the device */
#define URDMA_IONIC_PG_SHIFT 12
/** log2 of the size of a send or receive queue WQE: the header, the RDMA body and one SGE */
#define URDMA_IONIC_WQE_STRIDE_LOG2 6

/**
 * The pages of DMA memory as the device reads them: one page by its address,
 * or more by a page table
 */
struct urdma_ionic_pgtbl {
	struct urdma_ionic_dma tbl; ///< The page table; unused for one page
	uint64_t dma_addr;          ///< The page, or the page table
	uint32_t map_count;         ///< The number of pages
};

/**
 * Describe DMA memory to the device in pages of 2^URDMA_IONIC_PG_SHIFT bytes
 *
 * The memory is contiguous in IOVA space, so entry i of the page table is
 * the memory's IOVA plus i pages. The page table takes one page, which
 * limits the memory to 512 pages.
 *
 * @return 0, -EOPNOTSUPP when the device does not take the page size, -E2BIG for memory
 * of more than 512 pages, or another negative errno
 */
static inline int
urdma_ionic_pgtbl_init(struct urdma_ionic_dev *dev, struct urdma_ionic_pgtbl *pgtbl,
		       const struct urdma_ionic_dma *mem)
{
	const size_t pgsz = (size_t)1 << URDMA_IONIC_PG_SHIFT;
	size_t npages = (mem->size + pgsz - 1) >> URDMA_IONIC_PG_SHIFT;
	uint64_t *entries;
	int err;

	memset(pgtbl, 0, sizeof(*pgtbl));
	if (!(dev->lif_ident.rdma.page_size_cap & pgsz)) {
		return -EOPNOTSUPP;
	}
	if (npages <= 1) {
		pgtbl->dma_addr = mem->iova;
		pgtbl->map_count = 1;
		return 0;
	}
	if (npages > pgsz / sizeof(*entries)) {
		return -E2BIG;
	}
	err = urdma_ionic_dma_alloc(dev, &pgtbl->tbl, pgsz);
	if (err) {
		return err;
	}
	entries = (uint64_t *)pgtbl->tbl.va;
	for (size_t i = 0; i < npages; ++i) {
		entries[i] = htole64(mem->iova + (i << URDMA_IONIC_PG_SHIFT));
	}
	pgtbl->dma_addr = pgtbl->tbl.iova;
	pgtbl->map_count = (uint32_t)npages;

	return 0;
}

/** Free what urdma_ionic_pgtbl_init() allocated; also takes a zeroed one */
static inline void
urdma_ionic_pgtbl_free(struct urdma_ionic_dev *dev, struct urdma_ionic_pgtbl *pgtbl)
{
	urdma_ionic_dma_free(dev, &pgtbl->tbl);
	memset(pgtbl, 0, sizeof(*pgtbl));
}

/** Run DESTROY_CQ, DESTROY_QP or DESTROY_MR, whose command is the object's id */
static inline int
urdma_ionic_destroy_cmd(struct urdma_ionic_dev *dev, uint8_t op, uint32_t id)
{
	struct urdma_ionic_cqe cqe;
	uint32_t cmd = htole32(id);

	return urdma_ionic_rdma_admin_run(dev, op, &cmd, sizeof(cmd), &cqe);
}

/** A completion queue */
struct urdma_ionic_cq {
	struct urdma_ionic_ring ring;   ///< The CQEs, written by the device
	struct urdma_ionic_pgtbl pgtbl; ///< The ring's pages
	int created;                    ///< CREATE_CQ succeeded
};

/**
 * Create a completion queue that reports to the device's event queue
 *
 * @param dev A device brought up by urdma_ionic_dev_init()
 * @param cq Filled on success; on failure, pass it to urdma_ionic_cq_destroy()
 * @param cqid The CQ's id, unused by other CQs of the LIF, which includes the RDMA admin CQ
 * @param depth_log2 log2 of the number of CQEs
 * @return 0 or a negative errno
 */
static inline int
urdma_ionic_cq_create(struct urdma_ionic_dev *dev, struct urdma_ionic_cq *cq, uint32_t cqid,
		      uint8_t depth_log2)
{
	struct urdma_ionic_create_cq_cmd cmd;
	struct urdma_ionic_cqe cqe;
	int err;

	memset(cq, 0, sizeof(*cq));
	err = urdma_ionic_ring_alloc(dev, &cq->ring, depth_log2, URDMA_IONIC_CQE_STRIDE_LOG2);
	if (err) {
		return err;
	}
	cq->ring.qtype = dev->lif_ident.rdma.cq_qtype.qtype;
	cq->ring.qid = cqid;
	err = urdma_ionic_pgtbl_init(dev, &cq->pgtbl, &cq->ring.dma);
	if (err) {
		return err;
	}

	memset(&cmd, 0, sizeof(cmd));
	cmd.eq_id = htole32(dev->eq.qid);
	cmd.depth_log2 = depth_log2;
	cmd.stride_log2 = URDMA_IONIC_CQE_STRIDE_LOG2;
	cmd.page_size_log2 = URDMA_IONIC_PG_SHIFT;
	cmd.id_ver = htole32(cqid);
	cmd.tbl_index = htole32(URDMA_IONIC_TBL_INDEX_NONE);
	cmd.map_count = htole32(cq->pgtbl.map_count);
	cmd.dma_addr = htole64(cq->pgtbl.dma_addr);
	err = urdma_ionic_rdma_admin_run(dev, URDMA_IONIC_ADMIN_CREATE_CQ, &cmd, sizeof(cmd),
					 &cqe);
	if (err) {
		return err;
	}
	cq->created = 1;

	return 0;
}

/**
 * Destroy a completion queue, also one that urdma_ionic_cq_create() failed to create
 *
 * @return 0, or the negative errno of DESTROY_CQ; the memory is freed either way
 */
static inline int
urdma_ionic_cq_destroy(struct urdma_ionic_dev *dev, struct urdma_ionic_cq *cq)
{
	int err = 0;

	if (cq->created) {
		err = urdma_ionic_destroy_cmd(dev, URDMA_IONIC_ADMIN_DESTROY_CQ, cq->ring.qid);
	}
	urdma_ionic_pgtbl_free(dev, &cq->pgtbl);
	urdma_ionic_ring_free(dev, &cq->ring);
	cq->created = 0;

	return err;
}

/**
 * Take the next CQE, if the device has written one
 *
 * Tells the device the CQE is consumed, by the CQ's doorbell.
 *
 * @return 1 with the CQE in cqe, or 0 when there is none
 */
static inline int
urdma_ionic_cq_poll(struct urdma_ionic_dev *dev, struct urdma_ionic_cq *cq,
		    struct urdma_ionic_cqe *cqe)
{
	struct urdma_ionic_ring *ring = &cq->ring;
	volatile struct urdma_ionic_cqe *slot;

	slot = (volatile struct urdma_ionic_cqe *)urdma_ionic_ring_at(ring, ring->idx);
	if (urdma_ionic_cqe_color(slot) != ring->color) {
		return 0;
	}
	dma_rmb();
	memcpy(cqe, (const void *)slot, sizeof(*cqe));
	urdma_ionic_ring_advance(ring);
	urdma_ionic_dbell_ring(dev, ring->qtype, URDMA_IONIC_DBELL_QID(ring->qid) | ring->idx);

	return 1;
}

/** A memory region */
struct urdma_ionic_mr {
	struct urdma_ionic_pgtbl pgtbl; ///< The region's pages
	uint32_t key;                   ///< The lkey and rkey
	uint64_t va;                    ///< The process's address of the region
	uint64_t length;                ///< Length of the region
	int created;                    ///< CREATE_MR succeeded
};

/**
 * Register DMA memory as a memory region, at the process's address of it
 *
 * @param dev A device brought up by urdma_ionic_dev_init()
 * @param mr Filled on success; on failure, pass it to urdma_ionic_mr_destroy()
 * @param index The MR's index, from 1, unused by other MRs of the LIF; 0 is reserved
 * @param mem The memory
 * @param flags URDMA_IONIC_MRF_*
 * @return 0 or a negative errno
 */
static inline int
urdma_ionic_mr_create(struct urdma_ionic_dev *dev, struct urdma_ionic_mr *mr, uint32_t index,
		      const struct urdma_ionic_dma *mem, uint16_t flags)
{
	struct urdma_ionic_create_mr_cmd cmd;
	struct urdma_ionic_cqe cqe;
	int err;

	memset(mr, 0, sizeof(*mr));
	if (!index || index >= dev->lif_ident.rdma.nmrs_per_lif) {
		return -EINVAL;
	}
	mr->key = index << 8;
	mr->va = (uint64_t)(uintptr_t)mem->va;
	mr->length = mem->size;
	err = urdma_ionic_pgtbl_init(dev, &mr->pgtbl, mem);
	if (err) {
		return err;
	}

	memset(&cmd, 0, sizeof(cmd));
	cmd.va = htole64(mr->va);
	cmd.length = htole64(mr->length);
	cmd.id_ver = htole32(mr->key);
	cmd.tbl_index = htole32(URDMA_IONIC_TBL_INDEX_NONE);
	cmd.map_count = htole32(mr->pgtbl.map_count);
	cmd.dma_addr = htole64(mr->pgtbl.dma_addr);
	cmd.dbid_flags = htole16(flags);
	cmd.page_size_log2 = URDMA_IONIC_PG_SHIFT;
	err = urdma_ionic_rdma_admin_run(dev, URDMA_IONIC_ADMIN_CREATE_MR, &cmd, sizeof(cmd),
					 &cqe);
	if (err) {
		return err;
	}
	mr->created = 1;

	return 0;
}

/**
 * Deregister a memory region, also one that urdma_ionic_mr_create() failed to create
 *
 * @return 0, or the negative errno of DESTROY_MR; the page table is freed either way
 */
static inline int
urdma_ionic_mr_destroy(struct urdma_ionic_dev *dev, struct urdma_ionic_mr *mr)
{
	int err = 0;

	if (mr->created) {
		err = urdma_ionic_destroy_cmd(dev, URDMA_IONIC_ADMIN_DESTROY_MR, mr->key);
	}
	urdma_ionic_pgtbl_free(dev, &mr->pgtbl);
	memset(mr, 0, sizeof(*mr));

	return err;
}

/** A reliable connected queue pair, whose send and receive queues complete on one CQ */
struct urdma_ionic_qp {
	uint32_t qpid;                     ///< The QP's id, which is its QP number
	struct urdma_ionic_ring sq;        ///< The send queue
	struct urdma_ionic_ring rq;        ///< The receive queue
	struct urdma_ionic_pgtbl sq_pgtbl; ///< The send queue's pages
	struct urdma_ionic_pgtbl rq_pgtbl; ///< The receive queue's pages
	uint16_t sq_cons; ///< The send queue index of the oldest WQE not completed
	uint8_t state;    ///< enum urdma_ionic_qp_state
	int created;      ///< CREATE_QP succeeded
};

/**
 * Create a reliable connected queue pair, in the RESET state
 *
 * @param dev A device brought up by urdma_ionic_dev_init()
 * @param qp Filled on success; on failure, pass it to urdma_ionic_qp_destroy()
 * @param qpid The QP's id, from 2, unused by other QPs of the LIF; 0 and 1 are reserved
 * @param cq The CQ its send and receive queues complete on
 * @param depth_log2 log2 of the depth of the send and the receive queue
 * @return 0 or a negative errno
 */
static inline int
urdma_ionic_qp_create(struct urdma_ionic_dev *dev, struct urdma_ionic_qp *qp, uint32_t qpid,
		      const struct urdma_ionic_cq *cq, uint8_t depth_log2)
{
	const struct urdma_ionic_lif_rdma_identity *rdma = &dev->lif_ident.rdma;
	struct urdma_ionic_create_qp_cmd cmd;
	struct urdma_ionic_cqe cqe;
	int err;

	memset(qp, 0, sizeof(*qp));
	if (qpid < 2 || qpid >= rdma->sq_qtype.qid_count) {
		return -EINVAL;
	}
	qp->qpid = qpid;
	err = urdma_ionic_ring_alloc(dev, &qp->sq, depth_log2, URDMA_IONIC_WQE_STRIDE_LOG2);
	if (err) {
		return err;
	}
	qp->sq.qtype = rdma->sq_qtype.qtype;
	qp->sq.qid = qpid;
	err = urdma_ionic_ring_alloc(dev, &qp->rq, depth_log2, URDMA_IONIC_WQE_STRIDE_LOG2);
	if (err) {
		return err;
	}
	qp->rq.qtype = rdma->rq_qtype.qtype;
	qp->rq.qid = qpid;
	err = urdma_ionic_pgtbl_init(dev, &qp->sq_pgtbl, &qp->sq.dma);
	if (err) {
		return err;
	}
	err = urdma_ionic_pgtbl_init(dev, &qp->rq_pgtbl, &qp->rq.dma);
	if (err) {
		return err;
	}

	memset(&cmd, 0, sizeof(cmd));
	cmd.sq_cq_id = htole32(cq->ring.qid);
	cmd.sq_depth_log2 = depth_log2;
	cmd.sq_stride_log2 = URDMA_IONIC_WQE_STRIDE_LOG2;
	cmd.sq_page_size_log2 = URDMA_IONIC_PG_SHIFT;
	cmd.sq_tbl_index = htole32(URDMA_IONIC_TBL_INDEX_NONE);
	cmd.sq_map_count = htole32(qp->sq_pgtbl.map_count);
	cmd.sq_dma_addr = htole64(qp->sq_pgtbl.dma_addr);
	cmd.rq_cq_id = htole32(cq->ring.qid);
	cmd.rq_depth_log2 = depth_log2;
	cmd.rq_stride_log2 = URDMA_IONIC_WQE_STRIDE_LOG2;
	cmd.rq_page_size_log2 = URDMA_IONIC_PG_SHIFT;
	cmd.rq_tbl_index_srq_id = htole32(URDMA_IONIC_TBL_INDEX_NONE);
	cmd.rq_map_count = htole32(qp->rq_pgtbl.map_count);
	cmd.rq_dma_addr = htole64(qp->rq_pgtbl.dma_addr);
	cmd.id_ver = htole32(qpid);
	cmd.type_state = URDMA_IONIC_QPT_RC;
	err = urdma_ionic_rdma_admin_run(dev, URDMA_IONIC_ADMIN_CREATE_QP, &cmd, sizeof(cmd),
					 &cqe);
	if (err) {
		return err;
	}
	qp->state = URDMA_IONIC_QPS_RESET;
	qp->created = 1;

	return 0;
}

/**
 * Destroy a queue pair, also one that urdma_ionic_qp_create() failed to create
 *
 * @return 0, or the negative errno of DESTROY_QP; the memory is freed either way
 */
static inline int
urdma_ionic_qp_destroy(struct urdma_ionic_dev *dev, struct urdma_ionic_qp *qp)
{
	int err = 0;

	if (qp->created) {
		err = urdma_ionic_destroy_cmd(dev, URDMA_IONIC_ADMIN_DESTROY_QP, qp->qpid);
	}
	urdma_ionic_pgtbl_free(dev, &qp->rq_pgtbl);
	urdma_ionic_pgtbl_free(dev, &qp->sq_pgtbl);
	urdma_ionic_ring_free(dev, &qp->rq);
	urdma_ionic_ring_free(dev, &qp->sq);
	memset(qp, 0, sizeof(*qp));

	return err;
}

/**
 * Move a queue pair to another state by MODIFY_QP
 *
 * @param dev A device brought up by urdma_ionic_dev_init()
 * @param qp The queue pair
 * @param cmd The attributes of the transition; its type_state and id_ver are filled in
 * @param state The new state, enum urdma_ionic_qp_state
 * @return 0 or a negative errno
 */
static inline int
urdma_ionic_qp_modify(struct urdma_ionic_dev *dev, struct urdma_ionic_qp *qp,
		      struct urdma_ionic_modify_qp_cmd *cmd, uint8_t state)
{
	struct urdma_ionic_cqe cqe;
	int err;

	cmd->type_state = (uint8_t)(state | (qp->state << 4));
	cmd->id_ver = htole32(qp->qpid);
	err = urdma_ionic_rdma_admin_run(dev, URDMA_IONIC_ADMIN_MODIFY_QP, cmd, sizeof(*cmd),
					 &cqe);
	if (err) {
		return err;
	}
	qp->state = state;

	return 0;
}

/**
 * Connect a queue pair in the RESET state to another QP of the same device, through RTS
 *
 * The transitions carry no address vector, so the device takes the
 * destination QP to be its own. rocm-ernic's loopback backend does; a device
 * that sends the WRITE on the wire needs the RoCE header that MODIFY_QP to
 * RTR can carry, which urdma does not build yet.
 *
 * The connection allows remote WRITEs and READs, with a 1024-byte path MTU
 * and the first PSNs 0.
 *
 * @param dev A device brought up by urdma_ionic_dev_init()
 * @param qp The queue pair
 * @param dest_qpid The id of the destination QP, which may be the QP's own
 * @return 0 or a negative errno
 */
static inline int
urdma_ionic_qp_connect_local(struct urdma_ionic_dev *dev, struct urdma_ionic_qp *qp,
			     uint32_t dest_qpid)
{
	struct urdma_ionic_modify_qp_cmd cmd;
	int err;

	memset(&cmd, 0, sizeof(cmd));
	cmd.attr_mask = htobe32(URDMA_IONIC_QP_ATTR_STATE | URDMA_IONIC_QP_ATTR_ACCESS_FLAGS |
				URDMA_IONIC_QP_ATTR_PKEY_INDEX | URDMA_IONIC_QP_ATTR_PORT);
	cmd.access_flags = htobe16(URDMA_IONIC_QPF_REMOTE_WRITE | URDMA_IONIC_QPF_REMOTE_READ);
	err = urdma_ionic_qp_modify(dev, qp, &cmd, URDMA_IONIC_QPS_INIT);
	if (err) {
		return err;
	}

	memset(&cmd, 0, sizeof(cmd));
	cmd.attr_mask = htobe32(URDMA_IONIC_QP_ATTR_STATE | URDMA_IONIC_QP_ATTR_PATH_MTU |
				URDMA_IONIC_QP_ATTR_DEST_QPN | URDMA_IONIC_QP_ATTR_RQ_PSN |
				URDMA_IONIC_QP_ATTR_MIN_RNR_TIMER);
	cmd.pmtu = 10;
	cmd.qkey_dest_qpn = htole32(dest_qpid);
	cmd.rnr_timer = 12;
	err = urdma_ionic_qp_modify(dev, qp, &cmd, URDMA_IONIC_QPS_RTR);
	if (err) {
		return err;
	}

	memset(&cmd, 0, sizeof(cmd));
	cmd.attr_mask = htobe32(URDMA_IONIC_QP_ATTR_STATE | URDMA_IONIC_QP_ATTR_TIMEOUT |
				URDMA_IONIC_QP_ATTR_RETRY_CNT | URDMA_IONIC_QP_ATTR_RNR_RETRY |
				URDMA_IONIC_QP_ATTR_SQ_PSN);
	cmd.retry_timeout = 14;
	cmd.retry = 7 | (7 << 4);

	return urdma_ionic_qp_modify(dev, qp, &cmd, URDMA_IONIC_QPS_RTS);
}

/**
 * Post an RDMA WRITE of len bytes from a local memory region to a remote one
 *
 * The WQE requests a completion. Pass the completion to
 * urdma_ionic_qp_sq_complete(), which frees the WQE's send queue entry.
 *
 * @param dev A device brought up by urdma_ionic_dev_init()
 * @param qp A queue pair in the RTS state
 * @param lmr The local memory region
 * @param laddr The process's address of the data, inside lmr
 * @param len Length of the data
 * @param raddr The address in the remote memory region
 * @param rkey The remote memory region's key
 * @return 0, -EINVAL when the data is not inside lmr, or -ENOSPC when the send queue is full
 */
static inline int
urdma_ionic_qp_post_write(struct urdma_ionic_dev *dev, struct urdma_ionic_qp *qp,
			  const struct urdma_ionic_mr *lmr, const void *laddr, uint32_t len,
			  uint64_t raddr, uint32_t rkey)
{
	struct urdma_ionic_ring *sq = &qp->sq;
	const uint64_t va = (uint64_t)(uintptr_t)laddr;
	const uint16_t mask = (uint16_t)((1u << sq->depth_log2) - 1);
	struct urdma_ionic_rdma_wqe *wqe;

	if (va < lmr->va || len > lmr->length || va - lmr->va > lmr->length - len) {
		return -EINVAL;
	}
	if (((sq->idx - qp->sq_cons) & mask) == mask) {
		return -ENOSPC;
	}

	wqe = (struct urdma_ionic_rdma_wqe *)urdma_ionic_ring_at(sq, sq->idx);
	memset(wqe, 0, (size_t)1 << sq->stride_log2);
	wqe->wqe_idx = sq->idx;
	wqe->op = URDMA_IONIC_OP_RDMA_WRITE;
	wqe->num_sge_key = 1;
	wqe->flags = htobe16(URDMA_IONIC_WQE_FLAG_SIG);
	wqe->remote_va_high = htobe32((uint32_t)(raddr >> 32));
	wqe->remote_va_low = htobe32((uint32_t)raddr);
	wqe->remote_rkey = htobe32(rkey);
	wqe->length = htobe32(len);
	wqe->sge[0].va = htobe64(va);
	wqe->sge[0].len = htobe32(len);
	wqe->sge[0].lkey = htobe32(lmr->key);
	urdma_ionic_ring_advance(sq);
	dma_wmb();
	urdma_ionic_dbell_ring(dev, sq->qtype, URDMA_IONIC_DBELL_QID(qp->qpid) | sq->idx);

	return 0;
}

/**
 * Account a send completion of the queue pair, which frees the oldest send queue entry
 *
 * Every WQE requests a completion, and they complete in order, so each send
 * completion is of the oldest posted WQE. A completion by WQE index is
 * checked to say so.
 *
 * @return 0, -EPROTO for a CQE that is not a send completion of the queue pair's oldest
 * WQE, or -EIO when the CQE reports an error, its status then in
 * urdma_ionic_cqe_status_length()
 */
static inline int
urdma_ionic_qp_sq_complete(struct urdma_ionic_qp *qp, const struct urdma_ionic_cqe *cqe)
{
	const uint16_t mask = (uint16_t)((1u << qp->sq.depth_log2) - 1);
	unsigned type = urdma_ionic_cqe_type(cqe);

	if (urdma_ionic_cqe_qid(cqe) != qp->qpid || qp->sq_cons == qp->sq.idx ||
	    (type != URDMA_IONIC_CQE_TYPE_SEND_NPG && type != URDMA_IONIC_CQE_TYPE_SEND_MSN)) {
		return -EPROTO;
	}
	if (type == URDMA_IONIC_CQE_TYPE_SEND_NPG &&
	    (urdma_ionic_cqe_send_npg_wqe_idx(cqe) & mask) != qp->sq_cons) {
		return -EPROTO;
	}
	qp->sq_cons = (uint16_t)((qp->sq_cons + 1) & mask);

	return urdma_ionic_cqe_error(cqe) ? -EIO : 0;
}

#endif /* URDMA_IONIC_QP_H */
