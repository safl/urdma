// SPDX-FileCopyrightText: Simon A. F. Lund <os@safl.dk>
//
// SPDX-License-Identifier: BSD-3-Clause

/**
 * urdma ionic: the device through vfio-pci, its DMA memory and its device commands
 * ================================================================================
 *
 * The device is opened through its vfio cdev and attached to an iommufd IOAS
 * of its own. DMA memory is anonymous memory mapped into that IOAS, so the
 * device is given IOVAs; the IOMMU pins the pages and makes the range
 * contiguous in IOVA space.
 *
 * Device commands run through the registers in BAR0, one at a time, polled
 * for completion. Nothing here uses interrupts.
 *
 * @file urdma/ionic/dev.h
 */
#ifndef URDMA_IONIC_DEV_H
#define URDMA_IONIC_DEV_H

#include <upcie/upcie.h>
#include <time.h>
#include <urdma/ionic/regs.h>
#include <urdma/ionic/rdma.h>

/** How long a device command may take, as the Linux driver's DEVCMD_TIMEOUT */
#define URDMA_IONIC_DEV_CMD_TIMEOUT_MS 5000

/** DMA memory: where the process reaches it and where the device does */
struct urdma_ionic_dma {
	void *va;      ///< Process virtual address
	uint64_t iova; ///< I/O virtual address, as the device is given it
	size_t size;   ///< Length in bytes, a multiple of the page size
};

/**
 * A ring of entries in DMA memory, which the process produces into or consumes from
 *
 * The index the process is at, prod or cons, wraps at the depth. A ring the
 * device produces into carries a colour, which the device flips each time it
 * wraps, so an entry whose colour matches the ring's is new.
 */
struct urdma_ionic_ring {
	struct urdma_ionic_dma dma; ///< The entries
	uint8_t depth_log2;         ///< log2 of the number of entries
	uint8_t stride_log2;        ///< log2 of the size of an entry
	uint8_t qtype;              ///< The queue type its doorbells are rung at
	uint8_t color; ///< The colour of the next new entry, for a ring the device writes
	uint32_t qid;  ///< The queue id its doorbells carry
	uint16_t idx;  ///< The process's index into the ring
};

/** An ionic device opened through vfio-pci */
struct urdma_ionic_dev {
	struct iommufd iommufd; ///< The iommufd and the device's IOAS
	struct vfio_cdev cdev;  ///< The device's vfio cdev
	int attached;           ///< The cdev is attached to the IOAS
	uint8_t *bar0;          ///< The register window of BAR0, URDMA_IONIC_BAR0_SIZE bytes
	uint8_t *dbpage;        ///< The LIF's doorbell page, mapped from the doorbell BAR
	struct urdma_ionic_dev_identity ident;     ///< From IDENTIFY
	struct urdma_ionic_lif_identity lif_ident; ///< From LIF_IDENTIFY
	struct urdma_ionic_dma lif_info;           ///< The LIF's struct urdma_ionic_lif_info
	uint16_t lif_hw_index;                     ///< From LIF_INIT
	struct urdma_ionic_ring adminq;            ///< The Ethernet admin queue
	struct urdma_ionic_ring admincq;           ///< Its completion ring
	struct urdma_ionic_ring eq;  ///< The RDMA event queue, which the admin CQ reports to
	struct urdma_ionic_ring acq; ///< The RDMA admin completion queue
	struct urdma_ionic_ring aq;  ///< The RDMA admin queue
};

/** Unmap and free what urdma_ionic_dma_alloc() allocated; also takes a zeroed one */
static inline void
urdma_ionic_dma_free(struct urdma_ionic_dev *dev, struct urdma_ionic_dma *dma)
{
	if (dma->va) {
		iommufd_ioas_unmap(&dev->iommufd, dma->iova, dma->size);
		munmap(dma->va, dma->size);
	}
	memset(dma, 0, sizeof(*dma));
}

/**
 * Allocate zeroed DMA memory and map it for the device
 *
 * @param dev The device to map the memory for
 * @param dma Filled on success
 * @param size Rounded up to a multiple of the page size
 * @return 0 or a negative errno
 */
static inline int
urdma_ionic_dma_alloc(struct urdma_ionic_dev *dev, struct urdma_ionic_dma *dma, size_t size)
{
	size_t pgsz = (size_t)sysconf(_SC_PAGESIZE);
	uint64_t iova = 0;
	void *va;
	int err;

	memset(dma, 0, sizeof(*dma));
	size = (size + pgsz - 1) & ~(pgsz - 1);

	va = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (va == MAP_FAILED) {
		return -errno;
	}
	err = iommufd_ioas_map(&dev->iommufd, (uint64_t)(uintptr_t)va, size,
			       IOMMU_IOAS_MAP_READABLE | IOMMU_IOAS_MAP_WRITEABLE, &iova);
	if (err) {
		munmap(va, size);
		return err;
	}
	dma->va = va;
	dma->iova = iova;
	dma->size = size;

	return 0;
}

/**
 * Allocate a ring of 2^depth_log2 zeroed entries of 2^stride_log2 bytes
 *
 * @param dev The device to map the ring for
 * @param ring Filled on success; its index starts at 0 and its colour at 1
 * @param depth_log2 log2 of the number of entries
 * @param stride_log2 log2 of the size of an entry
 * @return 0 or a negative errno
 */
static inline int
urdma_ionic_ring_alloc(struct urdma_ionic_dev *dev, struct urdma_ionic_ring *ring,
		       uint8_t depth_log2, uint8_t stride_log2)
{
	memset(ring, 0, sizeof(*ring));
	ring->depth_log2 = depth_log2;
	ring->stride_log2 = stride_log2;
	ring->color = 1;

	return urdma_ionic_dma_alloc(dev, &ring->dma, (size_t)1 << (depth_log2 + stride_log2));
}

/** Free what urdma_ionic_ring_alloc() allocated; also takes a zeroed ring */
static inline void
urdma_ionic_ring_free(struct urdma_ionic_dev *dev, struct urdma_ionic_ring *ring)
{
	urdma_ionic_dma_free(dev, &ring->dma);
	memset(ring, 0, sizeof(*ring));
}

/** The entry at index idx, which wraps at the ring's depth */
static inline void *
urdma_ionic_ring_at(const struct urdma_ionic_ring *ring, uint32_t idx)
{
	idx &= (1u << ring->depth_log2) - 1;
	return (uint8_t *)ring->dma.va + ((size_t)idx << ring->stride_log2);
}

/** Advance the ring's index by one; at the wrap the colour flips */
static inline void
urdma_ionic_ring_advance(struct urdma_ionic_ring *ring)
{
	ring->idx = (uint16_t)((ring->idx + 1) & ((1u << ring->depth_log2) - 1));
	if (!ring->idx) {
		ring->color ^= 1;
	}
}

/**
 * Ring the doorbell of a queue type in the LIF's doorbell page
 *
 * One 64-bit store, as the queue id field spans both halves; the device
 * takes the doorbell as one write.
 */
static inline void
urdma_ionic_dbell_ring(struct urdma_ionic_dev *dev, uint8_t qtype, uint64_t val)
{
	*(volatile uint64_t *)(dev->dbpage + (size_t)qtype * 8) = htole64(val);
}

/**
 * Map the LIF's doorbell page, page hw_index * ndbpgs_per_lif of the doorbell BAR
 *
 * The doorbell BAR is the second memory BAR, as the Linux driver counts them,
 * so the first after BAR0 that has a size; a 64-bit BAR0 takes BAR1's slot.
 */
static inline int
urdma_ionic_dbpage_map(struct urdma_ionic_dev *dev)
{
	struct vfio_region_info bar = {0};
	uint64_t ofs =
		(uint64_t)dev->lif_hw_index * dev->ident.ndbpgs_per_lif * URDMA_IONIC_DBPAGE_SIZE;
	void *map;

	for (uint32_t i = VFIO_PCI_BAR1_REGION_INDEX; i <= VFIO_PCI_BAR5_REGION_INDEX; ++i) {
		bar.index = i;
		if (vfio_device_get_region_info(dev->cdev.fd, &bar)) {
			return -errno;
		}
		if (bar.size) {
			break;
		}
	}
	if (!bar.size || !(bar.flags & VFIO_REGION_INFO_FLAG_MMAP)) {
		return -ENXIO;
	}
	if (ofs + URDMA_IONIC_DBPAGE_SIZE > bar.size) {
		return -ERANGE;
	}
	map = vfio_map_region(dev->cdev.fd, URDMA_IONIC_DBPAGE_SIZE, (off_t)(bar.offset + ofs));
	if (map == MAP_FAILED) {
		return -errno;
	}
	dev->dbpage = (uint8_t *)map;

	return 0;
}

/** Set Bus Master Enable in the command register, so the device can DMA */
static inline int
urdma_ionic_bus_master_enable(int device_fd)
{
	struct vfio_region_info config = {0};
	uint16_t cmd;

	config.index = VFIO_PCI_CONFIG_REGION_INDEX;
	if (vfio_device_get_region_info(device_fd, &config)) {
		return -errno;
	}
	if (pread(device_fd, &cmd, sizeof(cmd), (off_t)config.offset + PCI_COMMAND) !=
	    (ssize_t)sizeof(cmd)) {
		return -EIO;
	}
	if (cmd & PCI_COMMAND_MASTER) {
		return 0;
	}
	cmd |= PCI_COMMAND_MASTER;
	if (pwrite(device_fd, &cmd, sizeof(cmd), (off_t)config.offset + PCI_COMMAND) !=
	    (ssize_t)sizeof(cmd)) {
		return -EIO;
	}

	return 0;
}

/** Close what urdma_ionic_dev_open() opened; also takes a partly opened device */
static inline void
urdma_ionic_dev_close(struct urdma_ionic_dev *dev)
{
	urdma_ionic_ring_free(dev, &dev->aq);
	urdma_ionic_ring_free(dev, &dev->acq);
	urdma_ionic_ring_free(dev, &dev->eq);
	urdma_ionic_ring_free(dev, &dev->admincq);
	urdma_ionic_ring_free(dev, &dev->adminq);
	urdma_ionic_dma_free(dev, &dev->lif_info);
	if (dev->dbpage) {
		munmap(dev->dbpage, URDMA_IONIC_DBPAGE_SIZE);
	}
	if (dev->bar0) {
		munmap(dev->bar0, URDMA_IONIC_BAR0_SIZE);
	}
	if (dev->attached) {
		iommufd_detach(&dev->cdev);
	}
	if (dev->cdev.fd >= 0) {
		vfio_cdev_close(&dev->cdev);
	}
	if (dev->iommufd.ioas_id) {
		iommufd_destroy(&dev->iommufd, dev->iommufd.ioas_id);
	}
	if (dev->iommufd.fd >= 0) {
		iommufd_close(&dev->iommufd);
	}
	memset(dev, 0, sizeof(*dev));
	dev->cdev.fd = -1;
	dev->iommufd.fd = -1;
}

/**
 * Open the ionic device at a PCI address, which must be bound to vfio-pci
 *
 * Binds the device's vfio cdev to a new iommufd, attaches it to an IOAS of its
 * own, enables bus mastering, maps the register window of BAR0, and checks the
 * device info signature and that the firmware runs.
 *
 * @param dev Filled on success
 * @param bdf The PCI address, such as "0000:01:00.0"
 * @return 0, -ENODEV when the address has no device bound to vfio-pci, or another negative errno
 */
static inline int
urdma_ionic_dev_open(struct urdma_ionic_dev *dev, const char *bdf)
{
	char path[256];
	struct dirent *entry;
	struct vfio_region_info bar0 = {0};
	DIR *dir;
	void *map;
	int err;

	memset(dev, 0, sizeof(*dev));
	dev->cdev.fd = -1;
	dev->iommufd.fd = -1;

	// The cdev of a device bound to vfio-pci is named in sysfs, as vfio-dev/vfioN
	snprintf(path, sizeof(path), "/sys/bus/pci/devices/%.64s/vfio-dev", bdf);
	dir = opendir(path);
	if (!dir) {
		return -ENODEV;
	}
	path[0] = '\0';
	while ((entry = readdir(dir))) {
		if (!strncmp(entry->d_name, "vfio", 4)) {
			snprintf(path, sizeof(path), "/dev/vfio/devices/%.64s", entry->d_name);
			break;
		}
	}
	closedir(dir);
	if (!path[0]) {
		return -ENODEV;
	}

	err = iommufd_open(&dev->iommufd);
	if (err) {
		goto fail;
	}
	err = iommufd_ioas_alloc(&dev->iommufd);
	if (err) {
		goto fail;
	}
	err = vfio_cdev_open(path, &dev->cdev);
	if (err) {
		goto fail;
	}
	err = iommufd_bind(&dev->iommufd, &dev->cdev);
	if (err) {
		goto fail;
	}
	err = iommufd_attach(&dev->iommufd, &dev->cdev);
	if (err) {
		goto fail;
	}
	dev->attached = 1;

	err = urdma_ionic_bus_master_enable(dev->cdev.fd);
	if (err) {
		goto fail;
	}

	bar0.index = VFIO_PCI_BAR0_REGION_INDEX;
	if (vfio_device_get_region_info(dev->cdev.fd, &bar0)) {
		err = -errno;
		goto fail;
	}
	if (bar0.size < URDMA_IONIC_BAR0_SIZE || !(bar0.flags & VFIO_REGION_INFO_FLAG_MMAP)) {
		err = -ENXIO;
		goto fail;
	}
	// Only the register window, so the MSI-X table that may follow it is not mapped
	map = vfio_map_region(dev->cdev.fd, URDMA_IONIC_BAR0_SIZE, (off_t)bar0.offset);
	if (map == MAP_FAILED) {
		err = -errno;
		goto fail;
	}
	dev->bar0 = (uint8_t *)map;

	if (mmio_read32(dev->bar0, URDMA_IONIC_DEV_INFO_SIGNATURE_OFS) !=
	    URDMA_IONIC_DEV_INFO_SIGNATURE) {
		err = -ENODEV;
		goto fail;
	}
	if (!((mmio_read32(dev->bar0, URDMA_IONIC_DEV_INFO_STATUS_WORD_OFS) >> 24) & 1)) {
		err = -EHOSTDOWN;
		goto fail;
	}

	return 0;

fail:
	urdma_ionic_dev_close(dev);
	return err;
}

/**
 * Run a device command and wait for it to complete
 *
 * As the Linux driver's ionic_dev_cmd_go(): the command, then done cleared,
 * then the doorbell. The device asks for a retry with IONIC_RC_EAGAIN, upon
 * which the doorbell is rung again, until the timeout.
 *
 * @param dev The device
 * @param cmd The command
 * @param comp Filled with the completion, also when the command failed
 * @return 0, -ETIMEDOUT, or -EIO when the completion's status is not success
 */
static inline int
urdma_ionic_dev_cmd_run(struct urdma_ionic_dev *dev, const union urdma_ionic_dev_cmd *cmd,
			union urdma_ionic_dev_cmd_comp *comp)
{
	struct timespec start, now;
	long elapsed_ms;

	for (int i = 0; i < 16; ++i) {
		mmio_write32(dev->bar0, URDMA_IONIC_DEV_CMD_CMD_OFS + 4 * i, cmd->words[i]);
	}
	clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		mmio_write32(dev->bar0, URDMA_IONIC_DEV_CMD_DONE_OFS, 0);
		mmio_write32(dev->bar0, URDMA_IONIC_DEV_CMD_DOORBELL_OFS, 1);

		do {
			clock_gettime(CLOCK_MONOTONIC, &now);
			elapsed_ms = (now.tv_sec - start.tv_sec) * 1000 +
				     (now.tv_nsec - start.tv_nsec) / 1000000;
			if (mmio_read32(dev->bar0, URDMA_IONIC_DEV_CMD_DONE_OFS) & 1) {
				break;
			}
			if (elapsed_ms > URDMA_IONIC_DEV_CMD_TIMEOUT_MS) {
				return -ETIMEDOUT;
			}
		} while (1);

		for (int i = 0; i < 4; ++i) {
			comp->words[i] =
				mmio_read32(dev->bar0, URDMA_IONIC_DEV_CMD_COMP_OFS + 4 * i);
		}
		if (comp->comp.status != URDMA_IONIC_RC_EAGAIN) {
			break;
		}
		if (elapsed_ms > URDMA_IONIC_DEV_CMD_TIMEOUT_MS) {
			return -ETIMEDOUT;
		}
	}

	return comp->comp.status == URDMA_IONIC_RC_SUCCESS ? 0 : -EIO;
}

/** Copy nbytes from the device command data window, after a command that fills it */
static inline void
urdma_ionic_dev_cmd_data_read(struct urdma_ionic_dev *dev, void *buf, size_t nbytes)
{
	uint8_t *dst = (uint8_t *)buf;

	for (size_t ofs = 0; ofs < nbytes; ofs += 4) {
		uint32_t word =
			mmio_read32(dev->bar0, URDMA_IONIC_DEV_CMD_DATA_OFS + (uint32_t)ofs);

		memcpy(dst + ofs, &word, nbytes - ofs < 4 ? nbytes - ofs : 4);
	}
}

/**
 * Reset the device, read its identities, initialize its LIF and map its doorbells
 *
 * RESET, IDENTIFY, LIF_IDENTIFY, then LIF_INIT of LIF 0 with the LIF info in
 * DMA memory, which the device writes the LIF's status into. Then maps the
 * LIF's doorbell page.
 *
 * @param dev An opened device
 * @return 0, -EOPNOTSUPP when the LIF does not do RDMA, or another negative errno
 */
static inline int
urdma_ionic_lif_init(struct urdma_ionic_dev *dev)
{
	union urdma_ionic_dev_cmd cmd;
	union urdma_ionic_dev_cmd_comp comp;
	int err;

	memset(&cmd, 0, sizeof(cmd));
	cmd.opcode = URDMA_IONIC_CMD_RESET;
	err = urdma_ionic_dev_cmd_run(dev, &cmd, &comp);
	if (err) {
		return err;
	}

	memset(&cmd, 0, sizeof(cmd));
	cmd.identify.opcode = URDMA_IONIC_CMD_IDENTIFY;
	cmd.identify.ver = URDMA_IONIC_IDENTITY_VERSION_1;
	err = urdma_ionic_dev_cmd_run(dev, &cmd, &comp);
	if (err) {
		return err;
	}
	urdma_ionic_dev_cmd_data_read(dev, &dev->ident, sizeof(dev->ident));

	memset(&cmd, 0, sizeof(cmd));
	cmd.lif_identify.opcode = URDMA_IONIC_CMD_LIF_IDENTIFY;
	cmd.lif_identify.ver = URDMA_IONIC_IDENTITY_VERSION_1;
	err = urdma_ionic_dev_cmd_run(dev, &cmd, &comp);
	if (err) {
		return err;
	}
	urdma_ionic_dev_cmd_data_read(dev, &dev->lif_ident, sizeof(dev->lif_ident));
	if (!(dev->lif_ident.capabilities & URDMA_IONIC_LIF_CAP_RDMA)) {
		return -EOPNOTSUPP;
	}

	if (!dev->lif_info.va) {
		err = urdma_ionic_dma_alloc(dev, &dev->lif_info,
					    sizeof(struct urdma_ionic_lif_info));
		if (err) {
			return err;
		}
	}
	memset(&cmd, 0, sizeof(cmd));
	cmd.lif_init.opcode = URDMA_IONIC_CMD_LIF_INIT;
	cmd.lif_init.index = 0;
	cmd.lif_init.info_pa = dev->lif_info.iova;
	err = urdma_ionic_dev_cmd_run(dev, &cmd, &comp);
	if (err) {
		return err;
	}
	dev->lif_hw_index = comp.comp.hw_index;

	return urdma_ionic_dbpage_map(dev);
}

/** Copy out the LIF status the device wrote by DMA, after urdma_ionic_lif_init() */
static inline void
urdma_ionic_lif_status_get(const struct urdma_ionic_dev *dev,
			   struct urdma_ionic_lif_status *status)
{
	dma_rmb();
	memcpy(status, &((const struct urdma_ionic_lif_info *)dev->lif_info.va)->status,
	       sizeof(*status));
}

#endif /* URDMA_IONIC_DEV_H */
