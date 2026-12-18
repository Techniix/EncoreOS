################################################################################
#
# encoreos-tools: the session's helpers, built from this repository
#
################################################################################

ENCOREOS_TOOLS_VERSION = local
ENCOREOS_TOOLS_SITE = $(BR2_EXTERNAL_ENCOREOS_PATH)/../session-tools
ENCOREOS_TOOLS_SITE_METHOD = local
ENCOREOS_TOOLS_LICENSE = GPL-2.0-or-later

# macdisc shares the Media Creator's disc check; both live outside the
# package's own directory, so they are compiled from the repository
ENCOREOS_TOOLS_REPO = $(BR2_EXTERNAL_ENCOREOS_PATH)/../..

define ENCOREOS_TOOLS_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu17 -Wall -o $(@D)/mkhfs $(@D)/mkhfs.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu17 -Wall -o $(@D)/qmpwatch $(@D)/qmpwatch.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu17 -Wall -o $(@D)/macdisc \
		$(ENCOREOS_TOOLS_REPO)/iso/macdisc/macdisc.c $(ENCOREOS_TOOLS_REPO)/os/mediacreator/core/disc.c
endef

define ENCOREOS_TOOLS_INSTALL_TARGET_CMDS
	for p in mkhfs qmpwatch macdisc; do \
		$(INSTALL) -D -m 0755 $(@D)/$$p $(TARGET_DIR)/usr/bin/$$p || exit 1; \
	done
endef

$(eval $(generic-package))
