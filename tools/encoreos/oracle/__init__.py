# SPDX-License-Identifier: GPL-2.0-or-later
"""The oracle VM: real Mac OS 9 under QEMU ``mac99``, used as the reference
that EncoreOS's own runtime is tested against (milestone M2).

What was learned getting Mac OS 9.2.2 to boot here (see docs/PROJECT.md):

* OpenBIOS finds the 'tbxi' boot file only through an Apple Partition Map,
  so a bare HFS disc image (like the 9.2.2 eMac CD) must be wrapped.
* Once the Mac OS ROM is running, Mac OS itself needs a CD driver from a
  driver partition (Apple_Driver_ATAPI etc.) to mount the boot volume. A
  disc without driver partitions boots to the flashing "?" disk.
  ``boot.compose`` borrows the partition map and driver partitions from a
  second disc the user owns and puts the target volume behind them.
* The ESCC serial ports are no use as a results channel: port A carries
  OpenBIOS's console, and opening .AOut from Mac OS hangs on mac99.
* A small HFS volume attached as QEMU ``usb-storage`` is mounted by the
  disc's USB Device Extension with no driver partition. Guest programs
  write their results there and the host reads them with the EncoreOS
  HFS reader after shutdown.
"""
