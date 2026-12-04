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
 * DMA memory, device commands, and initializing the LIF.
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
#include <urdma/ionic/dev.h>

#endif /* URDMA_IONIC_H */
