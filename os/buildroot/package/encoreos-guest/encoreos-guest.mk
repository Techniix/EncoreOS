################################################################################
#
# encoreos-guest: firmware and Mac OS drivers for macrt (prebuilt payload)
#
################################################################################

ENCOREOS_GUEST_VERSION = local
ENCOREOS_GUEST_SITE = $(call qstrip,$(BR2_PACKAGE_ENCOREOS_GUEST_PAYLOAD))
ENCOREOS_GUEST_SITE_METHOD = local
ENCOREOS_GUEST_LICENSE = GPL-2.0-or-later, MIT
ENCOREOS_GUEST_DEPENDENCIES = qemu

# encoreos-fw.elf is required; the drivers are optional until the
# classicvirtio universal build is in every CI run (the session then
# falls back to the firmware's built-in display).
define ENCOREOS_GUEST_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0644 $(@D)/encoreos-fw.elf $(TARGET_DIR)/usr/share/qemu/encoreos-fw.elf
	for f in ndrvloader qemu_vga.ndrv; do \
		if [ -f $(@D)/$$f ]; then \
			$(INSTALL) -D -m 0644 $(@D)/$$f $(TARGET_DIR)/usr/share/encoreos/$$f || exit 1; \
		fi; \
	done
endef

$(eval $(generic-package))
