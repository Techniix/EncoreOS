################################################################################
#
# encoreos-native: native modules for macrt's hypercall (host/native)
#
################################################################################

ENCOREOS_NATIVE_VERSION = local
ENCOREOS_NATIVE_SITE = $(BR2_EXTERNAL_ENCOREOS_PATH)/../../host/native
ENCOREOS_NATIVE_SITE_METHOD = local
ENCOREOS_NATIVE_LICENSE = GPL-2.0-or-later (modules), MIT (encore_native.h)

define ENCOREOS_NATIVE_BUILD_CMDS
	CC="$(TARGET_CC)" $(@D)/build.sh $(@D)/out
endef

define ENCOREOS_NATIVE_INSTALL_TARGET_CMDS
	mkdir -p $(TARGET_DIR)/usr/lib/encoreos/native
	$(INSTALL) -m 0644 $(@D)/out/*.so $(TARGET_DIR)/usr/lib/encoreos/native/
endef

$(eval $(generic-package))
