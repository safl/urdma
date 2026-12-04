// SPDX-FileCopyrightText: Simon A. F. Lund <os@safl.dk>
//
// SPDX-License-Identifier: BSD-3-Clause

// Open the ionic NIC at the PCI address URDMA_TEST_IONIC_BDF names, bound to
// vfio-pci, and initialize its LIF. The LIF's status is the device's first
// write into the process's memory, by DMA to an IOVA, so a link that reads as
// up shows the IOMMU carries the device's DMA. Skipped, with meson's exit code
// 77, when no address is named.
#include <urdma_ionic.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int
main(void)
{
	const char *bdf = getenv("URDMA_TEST_IONIC_BDF");
	struct urdma_ionic_dev dev;
	struct urdma_ionic_lif_status status;
	int err;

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
		urdma_ionic_dev_close(&dev);
		return 1;
	}
	urdma_ionic_lif_status_get(&dev, &status);
	printf("%s: nports %u nlifs %u nintrs %u ndbpgs_per_lif %u eq_count %u\n", bdf,
	       (unsigned)dev.ident.nports, (unsigned)dev.ident.nlifs, (unsigned)dev.ident.nintrs,
	       (unsigned)dev.ident.ndbpgs_per_lif, (unsigned)dev.ident.eq_count);
	printf("lif capabilities 0x%" PRIx64 " hw_index %u info iova 0x%" PRIx64
	       " link_status %u link_speed %u\n",
	       dev.lif_ident.capabilities, (unsigned)dev.lif_hw_index, dev.lif_info.iova,
	       (unsigned)status.link_status, (unsigned)status.link_speed);
	urdma_ionic_dev_close(&dev);

	if (status.link_status != URDMA_IONIC_PORT_OPER_STATUS_UP) {
		printf("the device wrote no link status that is up into the LIF info\n");
		return 1;
	}

	return 0;
}
