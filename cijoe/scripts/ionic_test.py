#!/usr/bin/env python3
# SPDX-FileCopyrightText: Simon A. F. Lund <os@safl.dk>
#
# SPDX-License-Identifier: BSD-3-Clause
"""
Run urdma's tests of the ionic NIC through vfio-pci
===================================================

Binds the target's first ionic physical function, PCI ID 1dd8:1002, to
vfio-pci and runs the meson tests named by 'tests', with URDMA_TEST_IONIC_BDF
set to its address, in the build at 'build'. Then binds the function back to
the ionic driver, also when a test failed, and checks that the RDMA device
the ionic driver creates for it returns.

Retargetable: true
------------------
"""

import errno
import logging as log
from argparse import ArgumentParser

VENDOR, DEVICE = "0x1dd8", "0x1002"


def add_args(parser: ArgumentParser):
    parser.add_argument("--tests", type=str, default="ionic-dev", help="meson test names, space-separated")
    parser.add_argument("--build", type=str, default="/tmp/urdma/build")
    parser.add_argument("--timeout", type=int, default=30, help="seconds the RDMA device has to return")


def ionic_bdf(cijoe):
    """Return the address of the first ionic physical function, else None"""

    err, state = cijoe.run(
        "for d in /sys/bus/pci/devices/*; do "
        f'[ "$(cat $d/vendor)" = {VENDOR} ] && [ "$(cat $d/device)" = {DEVICE} ] && basename $d; '
        "done | head -n1"
    )
    return (state.output().strip() or None) if not err else None


def bind(cijoe, bdf, driver):
    """Bind the function at 'bdf' to 'driver' through driver_override; return an errno or 0"""

    dev = f"/sys/bus/pci/devices/{bdf}"
    override = driver if driver == "vfio-pci" else ""
    for cmd in [
        f"echo '{override}' > {dev}/driver_override",
        f"if [ -e {dev}/driver ]; then echo {bdf} > {dev}/driver/unbind; fi",
        f"echo {bdf} > /sys/bus/pci/drivers_probe",
        f"basename $(readlink {dev}/driver) | grep -qx {driver}",
    ]:
        err, _ = cijoe.run(cmd)
        if err:
            log.error(f"binding {bdf} to {driver} failed")
            return err
    return 0


def main(args, cijoe):
    """Bind the NIC to vfio-pci, run the tests, bind it back to ionic"""

    for cmd in ["modprobe vfio-pci", "test -c /dev/iommu", 'test -n "$(ls /sys/kernel/iommu_groups)"']:
        err, _ = cijoe.run(cmd)
        if err:
            log.error("the target has no vfio-pci, iommufd or IOMMU")
            return err

    bdf = ionic_bdf(cijoe)
    if not bdf:
        log.error(f"the target has no PCI function {VENDOR}:{DEVICE}")
        return errno.ENODEV

    err = bind(cijoe, bdf, "vfio-pci")
    if not err:
        err, _ = cijoe.run(f"URDMA_TEST_IONIC_BDF={bdf} meson test -C {args.build} --verbose {args.tests}")

    rebind_err = bind(cijoe, bdf, "ionic")
    if not rebind_err:
        rebind_err, _ = cijoe.run(
            f'for i in $(seq {args.timeout}); do test -n "$(ls /sys/class/infiniband)" && break; sleep 1; done; '
            'rdma link show; test -n "$(ls /sys/class/infiniband)"'
        )
        if rebind_err:
            log.error("the ionic driver created no RDMA device after the rebind")

    return err or rebind_err
