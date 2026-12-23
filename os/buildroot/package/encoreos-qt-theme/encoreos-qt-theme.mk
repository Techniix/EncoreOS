################################################################################
#
# encoreos-qt-theme: the Platinum look for Linux apps made with Qt
#
# A theme for Kvantum (https://github.com/tsujan/Kvantum), drawn by
# make-theme.py; kept as data for the Linux system like the GTK theme. The
# session copies it into the Linux user's ~/.config/Kvantum, and
# tools/encoreos/linuxsystem.py gets the engine for the apps that need it.
#
################################################################################

ENCOREOS_QT_THEME_VERSION = 1
ENCOREOS_QT_THEME_SITE = $(BR2_EXTERNAL_ENCOREOS_PATH)/package/encoreos-qt-theme
ENCOREOS_QT_THEME_SITE_METHOD = local
ENCOREOS_QT_THEME_LICENSE = GPL-3.0+
ENCOREOS_QT_THEME_DEPENDENCIES = host-python3

ENCOREOS_QT_THEME_DEST = $(TARGET_DIR)/usr/share/encoreos/qt-theme/EncoreOS-Platinum

define ENCOREOS_QT_THEME_INSTALL_TARGET_CMDS
	rm -rf $(ENCOREOS_QT_THEME_DEST)
	$(HOST_DIR)/bin/python3 $(@D)/make-theme.py $(ENCOREOS_QT_THEME_DEST)
endef

$(eval $(generic-package))
