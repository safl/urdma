// SPDX-FileCopyrightText: Simon A. F. Lund <os@safl.dk>
//
// SPDX-License-Identifier: BSD-3-Clause

/**
 * urdma ionic: the Ethernet admin queue and the RDMA admin queue
 * ==============================================================
 *
 * The Ethernet admin queue is created by a device command, Q_INIT, and
 * carries the commands that create the RDMA event queue, the RDMA admin
 * completion queue and the RDMA admin queue. The RDMA admin queue carries
 * the commands that create completion queues, queue pairs and memory
 * regions, see urdma/ionic/qp.h.
 *
 * Both are polled: a command is posted, its doorbell rung, and its completion
 * waited for, one command at a time. The event queue is created because an
 * admin CQ needs one to report to; nothing reads it.
 *
 * @file urdma/ionic/adminq.h
 */
#ifndef URDMA_IONIC_ADMINQ_H
#define URDMA_IONIC_ADMINQ_H

#include <urdma/ionic/dev.h>

/** log2 of the depth of the admin queues and their completion rings */
#define URDMA_IONIC_ADMINQ_DEPTH_LOG2 4
/** log2 of the size of an Ethernet admin queue command */
#define URDMA_IONIC_ADMINQ_STRIDE_LOG2 6
/** log2 of the size of an Ethernet admin queue completion */
#define URDMA_IONIC_ADMINCQ_STRIDE_LOG2 4
/** How long an admin command may take */
#define URDMA_IONIC_ADMIN_TIMEOUT_MS 5000

/** Milliseconds since start */
static inline long
urdma_ionic_elapsed_ms(const struct timespec *start)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return (now.tv_sec - start->tv_sec) * 1000 + (now.tv_nsec - start->tv_nsec) / 1000000;
}

/**
 * Create the Ethernet admin queue, polled, with Q_INIT
 *
 * @param dev A device whose LIF is initialized, see urdma_ionic_lif_init()
 * @return 0 or a negative errno
 */
static inline int
urdma_ionic_adminq_init(struct urdma_ionic_dev *dev)
{
	union urdma_ionic_dev_cmd cmd;
	union urdma_ionic_dev_cmd_comp comp;
	int err;

	err = urdma_ionic_ring_alloc(dev, &dev->adminq, URDMA_IONIC_ADMINQ_DEPTH_LOG2,
				     URDMA_IONIC_ADMINQ_STRIDE_LOG2);
	if (err) {
		return err;
	}
	err = urdma_ionic_ring_alloc(dev, &dev->admincq, URDMA_IONIC_ADMINQ_DEPTH_LOG2,
				     URDMA_IONIC_ADMINCQ_STRIDE_LOG2);
	if (err) {
		return err;
	}

	memset(&cmd, 0, sizeof(cmd));
	cmd.q_init.opcode = URDMA_IONIC_CMD_Q_INIT;
	cmd.q_init.lif_index = 0;
	cmd.q_init.type = URDMA_IONIC_QTYPE_ADMINQ;
	cmd.q_init.index = 0;
	cmd.q_init.intr_index = URDMA_IONIC_INTR_NONE;
	cmd.q_init.flags = URDMA_IONIC_QINIT_F_ENA;
	cmd.q_init.ring_size = URDMA_IONIC_ADMINQ_DEPTH_LOG2;
	cmd.q_init.ring_base = dev->adminq.dma.iova;
	cmd.q_init.cq_ring_base = dev->admincq.dma.iova;
	err = urdma_ionic_dev_cmd_run(dev, &cmd, &comp);
	if (err) {
		return err;
	}
	dev->adminq.qid = comp.q_init.hw_index;
	dev->adminq.qtype = comp.q_init.hw_type;

	return 0;
}

/**
 * Run a command on the Ethernet admin queue and wait for its completion
 *
 * @param dev A device with its Ethernet admin queue, see urdma_ionic_adminq_init()
 * @param cmd The command
 * @param comp Filled with the completion, also when the command failed
 * @return 0, -ETIMEDOUT, or -EIO when the completion's status is not success
 */
static inline int
urdma_ionic_adminq_run(struct urdma_ionic_dev *dev, const union urdma_ionic_admin_cmd *cmd,
		       struct urdma_ionic_admin_comp *comp)
{
	struct urdma_ionic_ring *q = &dev->adminq, *cq = &dev->admincq;
	volatile struct urdma_ionic_admin_comp *slot;
	struct timespec start;

	memcpy(urdma_ionic_ring_at(q, q->idx), cmd, sizeof(*cmd));
	urdma_ionic_ring_advance(q);
	dma_wmb();
	urdma_ionic_dbell_ring(dev, q->qtype, URDMA_IONIC_DBELL_QID(q->qid) | q->idx);

	slot = (volatile struct urdma_ionic_admin_comp *)urdma_ionic_ring_at(cq, cq->idx);
	clock_gettime(CLOCK_MONOTONIC, &start);
	while (((slot->color >> 7) & 1) != cq->color) {
		if (urdma_ionic_elapsed_ms(&start) > URDMA_IONIC_ADMIN_TIMEOUT_MS) {
			return -ETIMEDOUT;
		}
	}
	dma_rmb();
	memcpy(comp, (const void *)slot, sizeof(*comp));
	urdma_ionic_ring_advance(cq);

	return comp->status == URDMA_IONIC_RC_SUCCESS ? 0 : -EIO;
}

/** Run one of the RDMA_CREATE_* commands for a ring on the Ethernet admin queue */
static inline int
urdma_ionic_rdma_queue_create(struct urdma_ionic_dev *dev, uint8_t opcode,
			      const struct urdma_ionic_ring *ring, uint32_t cid)
{
	union urdma_ionic_admin_cmd cmd;
	struct urdma_ionic_admin_comp comp;

	memset(&cmd, 0, sizeof(cmd));
	cmd.rdma_queue.opcode = opcode;
	cmd.rdma_queue.lif_index = 0;
	cmd.rdma_queue.qid_ver = ring->qid;
	cmd.rdma_queue.cid = cid;
	cmd.rdma_queue.dbid = 0;
	cmd.rdma_queue.depth_log2 = ring->depth_log2;
	cmd.rdma_queue.stride_log2 = ring->stride_log2;
	cmd.rdma_queue.dma_addr = ring->dma.iova;

	return urdma_ionic_adminq_run(dev, &cmd, &comp);
}

/**
 * Reset the LIF's RDMA state and create its event queue, admin CQ and admin queue
 *
 * The queues take the first id of their type in the LIF identity, as the
 * Linux RDMA driver's first ones do. The event queue reports to interrupt 0,
 * which stays masked.
 *
 * @param dev A device with its Ethernet admin queue, see urdma_ionic_adminq_init()
 * @return 0 or a negative errno
 */
static inline int
urdma_ionic_rdma_admin_init(struct urdma_ionic_dev *dev)
{
	const struct urdma_ionic_lif_rdma_identity *rdma = &dev->lif_ident.rdma;
	union urdma_ionic_admin_cmd cmd;
	struct urdma_ionic_admin_comp comp;
	int err;

	memset(&cmd, 0, sizeof(cmd));
	cmd.rdma_reset.opcode = URDMA_IONIC_CMD_RDMA_RESET_LIF;
	err = urdma_ionic_adminq_run(dev, &cmd, &comp);
	if (err) {
		return err;
	}

	err = urdma_ionic_ring_alloc(dev, &dev->eq, URDMA_IONIC_ADMINQ_DEPTH_LOG2,
				     URDMA_IONIC_EQE_STRIDE_LOG2);
	if (err) {
		return err;
	}
	dev->eq.qtype = rdma->eq_qtype.qtype;
	dev->eq.qid = rdma->eq_qtype.qid_base;
	err = urdma_ionic_rdma_queue_create(dev, URDMA_IONIC_CMD_RDMA_CREATE_EQ, &dev->eq, 0);
	if (err) {
		return err;
	}

	err = urdma_ionic_ring_alloc(dev, &dev->acq, URDMA_IONIC_ADMINQ_DEPTH_LOG2,
				     URDMA_IONIC_CQE_STRIDE_LOG2);
	if (err) {
		return err;
	}
	dev->acq.qtype = rdma->cq_qtype.qtype;
	dev->acq.qid = rdma->cq_qtype.qid_base;
	err = urdma_ionic_rdma_queue_create(dev, URDMA_IONIC_CMD_RDMA_CREATE_CQ, &dev->acq,
					    dev->eq.qid);
	if (err) {
		return err;
	}

	err = urdma_ionic_ring_alloc(dev, &dev->aq, URDMA_IONIC_ADMINQ_DEPTH_LOG2,
				     URDMA_IONIC_ADMIN_WQE_STRIDE_LOG2);
	if (err) {
		return err;
	}
	dev->aq.qtype = rdma->aq_qtype.qtype;
	dev->aq.qid = rdma->aq_qtype.qid_base;

	return urdma_ionic_rdma_queue_create(dev, URDMA_IONIC_CMD_RDMA_CREATE_ADMINQ, &dev->aq,
					     dev->acq.qid);
}

/**
 * Run a command on the RDMA admin queue and wait for its completion
 *
 * A command longer than the 60 bytes the first entry holds continues into
 * the entries after it. The completion is checked to be an admin completion
 * of this admin queue, for the command's first entry.
 *
 * @param dev A device with its RDMA admin queue, see urdma_ionic_rdma_admin_init()
 * @param op enum urdma_ionic_admin_op
 * @param body The command, len bytes
 * @param len Length of the command
 * @param cqe Filled with the completion, also when the command failed
 * @return 0, -EINVAL for a command longer than the queue, -ETIMEDOUT, -EPROTO for a
 * completion of another entry, or -EIO when the device reports an error
 */
static inline int
urdma_ionic_rdma_admin_run(struct urdma_ionic_dev *dev, uint8_t op, const void *body, uint16_t len,
			   struct urdma_ionic_cqe *cqe)
{
	struct urdma_ionic_ring *aq = &dev->aq, *acq = &dev->acq;
	const size_t stride = (size_t)1 << aq->stride_log2;
	const uint8_t *src = (const uint8_t *)body;
	struct urdma_ionic_admin_wqe *wqe;
	volatile struct urdma_ionic_cqe *slot;
	struct timespec start;
	uint16_t idx = aq->idx;
	size_t ofs, n;

	if (((size_t)len + offsetof(struct urdma_ionic_admin_wqe, cmd) + stride - 1) / stride >=
	    (1u << aq->depth_log2)) {
		return -EINVAL;
	}
	wqe = (struct urdma_ionic_admin_wqe *)urdma_ionic_ring_at(aq, aq->idx);
	memset(wqe, 0, stride);
	wqe->op = op;
	wqe->len = htole16(len);
	n = len < sizeof(wqe->cmd) ? len : sizeof(wqe->cmd);
	if (n) {
		memcpy(wqe->cmd, src, n);
	}
	urdma_ionic_ring_advance(aq);
	for (ofs = n; ofs < len; ofs += n) {
		uint8_t *entry = (uint8_t *)urdma_ionic_ring_at(aq, aq->idx);

		n = len - ofs < stride ? len - ofs : stride;
		memset(entry, 0, stride);
		memcpy(entry, src + ofs, n);
		urdma_ionic_ring_advance(aq);
	}
	dma_wmb();
	urdma_ionic_dbell_ring(dev, aq->qtype, URDMA_IONIC_DBELL_QID(aq->qid) | aq->idx);

	slot = (volatile struct urdma_ionic_cqe *)urdma_ionic_ring_at(acq, acq->idx);
	clock_gettime(CLOCK_MONOTONIC, &start);
	while (urdma_ionic_cqe_color(slot) != acq->color) {
		if (urdma_ionic_elapsed_ms(&start) > URDMA_IONIC_ADMIN_TIMEOUT_MS) {
			return -ETIMEDOUT;
		}
	}
	dma_rmb();
	memcpy(cqe, (const void *)slot, sizeof(*cqe));
	urdma_ionic_ring_advance(acq);
	urdma_ionic_dbell_ring(dev, acq->qtype, URDMA_IONIC_DBELL_QID(acq->qid) | acq->idx);

	if (urdma_ionic_cqe_type(cqe) != URDMA_IONIC_CQE_TYPE_ADMIN ||
	    urdma_ionic_cqe_qid(cqe) != aq->qid || urdma_ionic_cqe_admin_cmd_idx(cqe) != idx) {
		return -EPROTO;
	}

	return urdma_ionic_cqe_error(cqe) ? -EIO : 0;
}

#endif /* URDMA_IONIC_ADMINQ_H */
