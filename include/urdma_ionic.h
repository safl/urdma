// SPDX-FileCopyrightText: Simon A. F. Lund <os@safl.dk>
//
// SPDX-License-Identifier: BSD-3-Clause

/**
 * urdma ionic: RDMA through an ionic NIC that the process drives itself
 * ======================================================================
 *
 * The NIC is bound to vfio-pci and driven from user space: its device
 * commands, its queues and its doorbells, with DMA memory mapped through the
 * IOMMU. No kernel driver of the NIC is involved. Built on uPCIe, which the
 * caller takes as a dependency along with urdma, and on Linux's iommufd and
 * vfio device cdevs.
 *
 * The device-specific parts are under urdma/ionic/. So far: opening the device,
 * DMA memory, device commands, initializing the LIF, the Ethernet admin queue,
 * the RDMA admin queue, and completion queues, memory regions and queue pairs.
 *
 * Include this header before any system header, as uPCIe needs _GNU_SOURCE.
 * C only: uPCIe's headers do not compile as C++.
 * Functions return 0 or a negative errno.
 *
 * @file urdma_ionic.h
 */
#ifndef URDMA_IONIC_H
#define URDMA_IONIC_H

#include <upcie/upcie.h>
#include <urdma.h>
#include <urdma/ionic/regs.h>
#include <urdma/ionic/rdma.h>
#include <urdma/ionic/dev.h>
#include <urdma/ionic/adminq.h>
#include <urdma/ionic/qp.h>

/**
 * Bring up an opened device to where it takes RDMA admin commands
 *
 * Initializes the LIF, see urdma_ionic_lif_init(), creates the Ethernet admin
 * queue, see urdma_ionic_adminq_init(), then resets the LIF's RDMA state and
 * creates the RDMA admin queue, see urdma_ionic_rdma_admin_init().
 *
 * @param dev An opened device, see urdma_ionic_dev_open()
 * @return 0 or a negative errno
 */
static inline int
urdma_ionic_dev_init(struct urdma_ionic_dev *dev)
{
	int err;

	err = urdma_ionic_lif_init(dev);
	if (err) {
		return err;
	}
	err = urdma_ionic_adminq_init(dev);
	if (err) {
		return err;
	}

	return urdma_ionic_rdma_admin_init(dev);
}

#endif /* URDMA_IONIC_H */
