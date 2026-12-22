################################################################################
#
# encoreos-tools: the session's helpers, built from this repository
#
################################################################################

ENCOREOS_TOOLS_VERSION = local
ENCOREOS_TOOLS_SITE = $(BR2_EXTERNAL_ENCOREOS_PATH)/../session-tools
ENCOREOS_TOOLS_SITE_METHOD = local
ENCOREOS_TOOLS_LICENSE = GPL-2.0-or-later
ENCOREOS_TOOLS_DEPENDENCIES = libinput sdl2 libsmb2

# macdisc shares the Media Creator's disc check; both live outside the
# package's own directory, so they are compiled from the repository
ENCOREOS_TOOLS_REPO = $(BR2_EXTERNAL_ENCOREOS_PATH)/../..

define ENCOREOS_TOOLS_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu17 -Wall -o $(@D)/mkhfs $(@D)/mkhfs.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu17 -Wall -o $(@D)/qmpwatch $(@D)/qmpwatch.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu17 -Wall -o $(@D)/macdisc \
		$(ENCOREOS_TOOLS_REPO)/iso/macdisc/macdisc.c $(ENCOREOS_TOOLS_REPO)/os/mediacreator/core/disc.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu17 -Wall -I$(ENCOREOS_TOOLS_REPO)/guest/firmware \
		-o $(@D)/alert $(@D)/alert.c $(ENCOREOS_TOOLS_REPO)/iso/drmfb/drmfb.c \
		$(ENCOREOS_TOOLS_REPO)/guest/firmware/font_sys.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu17 -Wall -o $(@D)/encoreos-splash \
		$(ENCOREOS_TOOLS_REPO)/iso/splash/splash.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu17 -Wall -o $(@D)/touchpad $(@D)/touchpad.c -linput -lm
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu17 -Wall -o $(@D)/smbshares $(@D)/smbshares.c -lsmb2
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu17 -Wall -o $(@D)/zapkey $(@D)/zapkey.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu17 -Wall \
		-I$(ENCOREOS_TOOLS_REPO)/os/mediacreator/platinum \
		$$($(PKG_CONFIG_HOST_BINARY) --cflags sdl2) \
		-o $(@D)/encoreos-setup $(ENCOREOS_TOOLS_REPO)/os/setup/setup.c \
		$(ENCOREOS_TOOLS_REPO)/os/mediacreator/platinum/platinum.c \
		$(ENCOREOS_TOOLS_REPO)/guest/firmware/font_sys.c \
		$$($(PKG_CONFIG_HOST_BINARY) --libs sdl2)
endef

define ENCOREOS_TOOLS_INSTALL_TARGET_CMDS
	for p in mkhfs qmpwatch macdisc alert encoreos-splash touchpad encoreos-setup smbshares zapkey; do \
		$(INSTALL) -D -m 0755 $(@D)/$$p $(TARGET_DIR)/usr/bin/$$p || exit 1; \
	done
endef

$(eval $(generic-package))
