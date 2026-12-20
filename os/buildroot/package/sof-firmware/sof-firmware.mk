################################################################################
#
# sof-firmware: Sound Open Firmware (laptop audio DSPs) for /lib/firmware/intel
#
################################################################################

SOF_FIRMWARE_VERSION = v2026.09.2
SOF_FIRMWARE_SITE = $(call github,thesofproject,sof-bin,$(SOF_FIRMWARE_VERSION))
SOF_FIRMWARE_LICENSE = BSD-3-Clause, Intel firmware redistribution licence
SOF_FIRMWARE_LICENSE_FILES = LICENCE.Intel

# Every kind of file (IPC3 firmware and topologies for older platforms,
# IPC4 for newer ones): the release folders newest first, each adding only
# what is not there yet, so the newest file of each name wins and older
# releases fill in platforms the newer ones dropped (as distributions do).
# Where a name is a link in one release and a folder in another, the
# newer one is kept and the older one skipped.
define SOF_FIRMWARE_INSTALL_TARGET_CMDS
	mkdir -p $(TARGET_DIR)/lib/firmware/intel
	cd $(@D) && for kind in sof sof-tplg sof-ipc4 sof-ipc4-tplg sof-ace-tplg sof-ipc4-lib; do \
		for d in $$(ls -d v*/$$kind-v* 2>/dev/null | sort -rV); do \
			mkdir -p $(TARGET_DIR)/lib/firmware/intel/$$kind; \
			cp -an $$d/. $(TARGET_DIR)/lib/firmware/intel/$$kind/ 2>/dev/null || true; \
		done; \
	done
	test -n "$$(ls $(TARGET_DIR)/lib/firmware/intel/sof-ipc4)"
endef

$(eval $(generic-package))
