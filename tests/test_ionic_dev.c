// SPDX-FileCopyrightText: Simon A. F. Lund <os@safl.dk>
//
// SPDX-License-Identifier: BSD-3-Clause

// Open the ionic NIC at the PCI address URDMA_TEST_IONIC_BDF names, bound to
// vfio-pci, and bring it up to where it takes RDMA admin commands. Skipped,
// with meson's exit code 77, when no address is named.
//
// The LIF's status is the device's first write into the process's memory, by
// DMA to an IOVA, so a link that reads as up shows the IOMMU translates the
// device's DMA. Then NOOPs on the RDMA admin queue, more than its depth, so
// the Ethernet admin queue has run the RDMA bootstrap and both completion
// rings of the RDMA admin queue have wrapped.
#include <urdma_ionic.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NOOPS ((1 << URDMA_IONIC_ADMINQ_DEPTH_LOG2) * 2 + 1)

int
main(void)
{
	const char *bdf = getenv("URDMA_TEST_IONIC_BDF");
	struct urdma_ionic_dev dev;
	struct urdma_ionic_lif_status status;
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
	urdma_ionic_lif_status_get(&dev, &status);
	printf("%s: nports %u nlifs %u nintrs %u ndbpgs_per_lif %u eq_count %u\n", bdf,
	       (unsigned)dev.ident.nports, (unsigned)dev.ident.nlifs, (unsigned)dev.ident.nintrs,
	       (unsigned)dev.ident.ndbpgs_per_lif, (unsigned)dev.ident.eq_count);
	printf("lif capabilities 0x%" PRIx64 " hw_index %u info iova 0x%" PRIx64
	       " link_status %u link_speed %u\n",
	       dev.lif_ident.capabilities, (unsigned)dev.lif_hw_index, dev.lif_info.iova,
	       (unsigned)status.link_status, (unsigned)status.link_speed);
	printf("adminq qtype %u qid %u; rdma version %u eq %u/%u acq %u/%u aq %u/%u (qtype/qid)\n",
	       (unsigned)dev.adminq.qtype, (unsigned)dev.adminq.qid,
	       (unsigned)dev.lif_ident.rdma.version, (unsigned)dev.eq.qtype, (unsigned)dev.eq.qid,
	       (unsigned)dev.acq.qtype, (unsigned)dev.acq.qid, (unsigned)dev.aq.qtype,
	       (unsigned)dev.aq.qid);
	if (err) {
		printf("urdma_ionic_dev_init(): %s\n", strerror(-err));
		goto out;
	}
	if (status.link_status != URDMA_IONIC_PORT_OPER_STATUS_UP) {
		printf("the device wrote no link status that is up into the LIF info\n");
		goto out;
	}

	for (int i = 0; i < NOOPS; ++i) {
		err = urdma_ionic_rdma_admin_run(&dev, URDMA_IONIC_ADMIN_NOOP, NULL, 0, &cqe);
		if (err) {
			printf("NOOP %d: %s, status_length %u\n", i, strerror(-err),
			       (unsigned)urdma_ionic_cqe_status_length(&cqe));
			goto out;
		}
	}
	printf("%d NOOPs completed on the RDMA admin queue\n", NOOPS);
	ret = 0;

out:
	urdma_ionic_dev_close(&dev);
	return ret;
}
