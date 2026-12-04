// SPDX-FileCopyrightText: Simon A. F. Lund <os@safl.dk>
//
// SPDX-License-Identifier: BSD-3-Clause

// RDMA WRITEs through a queue pair connected to itself, on the ionic NIC at
// the PCI address URDMA_TEST_IONIC_BDF names, bound to vfio-pci. Skipped,
// with meson's exit code 77, when no address is named.
//
// Each WRITE copies a different pattern from a source region to an offset
// of a destination region, both of 16 pages, so the device reads them through
// page tables; the offsets cross page boundaries. There are more WRITEs than
// the send queue and the CQ hold, so both rings wrap. The destination is
// checked after each completion, including the bytes around the copy.
#include <urdma_ionic.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REGION_SIZE (16 * 4096)
#define WRITE_LEN 5000
#define QUEUE_DEPTH_LOG2 4
#define WRITES ((1 << QUEUE_DEPTH_LOG2) * 2 + 1)
#define QPID 2
#define POLL_TIMEOUT_MS 5000

static int
wait_cqe(struct urdma_ionic_dev *dev, struct urdma_ionic_cq *cq, struct urdma_ionic_cqe *cqe)
{
	struct timespec start;

	clock_gettime(CLOCK_MONOTONIC, &start);
	while (!urdma_ionic_cq_poll(dev, cq, cqe)) {
		if (urdma_ionic_elapsed_ms(&start) > POLL_TIMEOUT_MS) {
			return -ETIMEDOUT;
		}
	}
	return 0;
}

static int
check_dst(const uint8_t *dst, const uint8_t *src, size_t ofs, int i)
{
	for (size_t j = 0; j < REGION_SIZE; ++j) {
		uint8_t want = (j >= ofs && j < ofs + WRITE_LEN) ? src[j - ofs] : 0;

		if (dst[j] != want) {
			printf("WRITE %d to offset %zu: byte %zu is 0x%02x, not 0x%02x\n", i, ofs,
			       j, dst[j], want);
			return -1;
		}
	}
	return 0;
}

int
main(void)
{
	const char *bdf = getenv("URDMA_TEST_IONIC_BDF");
	struct urdma_ionic_dev dev;
	struct urdma_ionic_dma src = {0}, dst = {0};
	struct urdma_ionic_cq cq = {0};
	struct urdma_ionic_mr src_mr = {0}, dst_mr = {0};
	struct urdma_ionic_qp qp = {0};
	struct urdma_ionic_cqe cqe;
	int err, ret = 1;

	if (!bdf || !*bdf) {
		printf("URDMA_TEST_IONIC_BDF names no ionic NIC bound to vfio-pci\n");
		return 77;
	}
	err = urdma_ionic_dev_open(&dev, bdf);
	if (err) {
		printf("urdma_ionic_dev_open(%s): %s\n", bdf, strerror(-err));
		return 1;
	}
	err = urdma_ionic_dev_init(&dev);
	if (err) {
		printf("urdma_ionic_dev_init(): %s\n", strerror(-err));
		goto out;
	}

	err = urdma_ionic_cq_create(&dev, &cq, dev.acq.qid + 1, QUEUE_DEPTH_LOG2);
	if (err) {
		printf("urdma_ionic_cq_create(): %s\n", strerror(-err));
		goto out;
	}
	err = urdma_ionic_dma_alloc(&dev, &src, REGION_SIZE);
	if (!err) {
		err = urdma_ionic_dma_alloc(&dev, &dst, REGION_SIZE);
	}
	if (err) {
		printf("urdma_ionic_dma_alloc(): %s\n", strerror(-err));
		goto out;
	}
	err = urdma_ionic_mr_create(&dev, &src_mr, 1, &src, URDMA_IONIC_MRF_LOCAL_WRITE);
	if (!err) {
		err = urdma_ionic_mr_create(&dev, &dst_mr, 2, &dst,
					    URDMA_IONIC_MRF_LOCAL_WRITE |
						    URDMA_IONIC_MRF_REMOTE_WRITE);
	}
	if (err) {
		printf("urdma_ionic_mr_create(): %s\n", strerror(-err));
		goto out;
	}
	err = urdma_ionic_qp_create(&dev, &qp, QPID, &cq, QUEUE_DEPTH_LOG2);
	if (err) {
		printf("urdma_ionic_qp_create(): %s\n", strerror(-err));
		goto out;
	}
	err = urdma_ionic_qp_connect_local(&dev, &qp, QPID);
	if (err) {
		printf("urdma_ionic_qp_connect_local(): %s\n", strerror(-err));
		goto out;
	}
	printf("cq %u, mr keys 0x%x 0x%x with %u and %u pages, qp %u in RTS\n",
	       (unsigned)cq.ring.qid, (unsigned)src_mr.key, (unsigned)dst_mr.key,
	       (unsigned)src_mr.pgtbl.map_count, (unsigned)dst_mr.pgtbl.map_count,
	       (unsigned)qp.qpid);

	for (int i = 0; i < WRITES; ++i) {
		size_t ofs = ((size_t)i * 4099) % (REGION_SIZE - WRITE_LEN);
		uint8_t *s = (uint8_t *)src.va;

		for (size_t j = 0; j < WRITE_LEN; ++j) {
			s[j] = (uint8_t)(j * 7 + i * 13 + 1) | 1;
		}
		memset(dst.va, 0, REGION_SIZE);

		err = urdma_ionic_qp_post_write(&dev, &qp, &src_mr, s, WRITE_LEN, dst_mr.va + ofs,
						dst_mr.key);
		if (err) {
			printf("WRITE %d: urdma_ionic_qp_post_write(): %s\n", i, strerror(-err));
			goto out;
		}
		err = wait_cqe(&dev, &cq, &cqe);
		if (!err) {
			err = urdma_ionic_qp_sq_complete(&qp, &cqe);
		}
		if (err) {
			printf("WRITE %d: %s, cqe type %u qid %u status_length %u\n", i,
			       strerror(-err), urdma_ionic_cqe_type(&cqe),
			       (unsigned)urdma_ionic_cqe_qid(&cqe),
			       (unsigned)urdma_ionic_cqe_status_length(&cqe));
			goto out;
		}
		if (check_dst((const uint8_t *)dst.va, s, ofs, i)) {
			goto out;
		}
	}
	printf("%d WRITEs of %d bytes completed and landed\n", WRITES, WRITE_LEN);
	ret = 0;

out:
	{
		int errs[] = {
			urdma_ionic_qp_destroy(&dev, &qp),
			urdma_ionic_mr_destroy(&dev, &dst_mr),
			urdma_ionic_mr_destroy(&dev, &src_mr),
			urdma_ionic_cq_destroy(&dev, &cq),
		};

		for (size_t i = 0; i < sizeof(errs) / sizeof(errs[0]); ++i) {
			if (errs[i]) {
				printf("destroy %zu of the QP, MRs and CQ: %s\n", i,
				       strerror(-errs[i]));
				ret = 1;
			}
		}
	}
	urdma_ionic_dma_free(&dev, &dst);
	urdma_ionic_dma_free(&dev, &src);
	urdma_ionic_dev_close(&dev);
	return ret;
}
