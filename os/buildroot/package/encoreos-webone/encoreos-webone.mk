################################################################################
#
# encoreos-webone: WebOne, the HTTPS gateway (prebuilt self-contained
# .NET single-file publish; see Config.in)
#
################################################################################

ENCOREOS_WEBONE_VERSION = local
ENCOREOS_WEBONE_SITE = $(call qstrip,$(BR2_PACKAGE_ENCOREOS_WEBONE_PAYLOAD))
ENCOREOS_WEBONE_SITE_METHOD = local
ENCOREOS_WEBONE_LICENSE = BSD-3-Clause
ENCOREOS_WEBONE_LICENSE_FILES = LICENSE.txt
ENCOREOS_WEBONE_DEPENDENCIES = openssl ca-certificates

define ENCOREOS_WEBONE_INSTALL_TARGET_CMDS
	rm -rf $(TARGET_DIR)/usr/lib/encoreos/webone
	mkdir -p $(TARGET_DIR)/usr/lib/encoreos
	cp -R $(@D) $(TARGET_DIR)/usr/lib/encoreos/webone
	chmod 0755 $(TARGET_DIR)/usr/lib/encoreos/webone/webone
endef

$(eval $(generic-package))
