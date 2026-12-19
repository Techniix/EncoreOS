################################################################################
#
# chromium-headless-shell: Chromium's headless shell (Chrome for Testing
# build), for WRP
#
################################################################################

CHROMIUM_HEADLESS_SHELL_VERSION = 159.0.8154.112
CHROMIUM_HEADLESS_SHELL_SITE = https://storage.googleapis.com/chrome-for-testing-public/$(CHROMIUM_HEADLESS_SHELL_VERSION)/linux64
CHROMIUM_HEADLESS_SHELL_SOURCE = chrome-headless-shell-linux64.zip
CHROMIUM_HEADLESS_SHELL_LICENSE = BSD-3-Clause (Chromium), see LICENSE.headless_shell
CHROMIUM_HEADLESS_SHELL_LICENSE_FILES = LICENSE.headless_shell
CHROMIUM_HEADLESS_SHELL_DEPENDENCIES = libnss libglib2 dbus expat alsa-lib libxkbcommon at-spi2-core \
	libxcb xlib_libX11 xlib_libXcomposite xlib_libXdamage xlib_libXext xlib_libXfixes xlib_libXrandr

define CHROMIUM_HEADLESS_SHELL_EXTRACT_CMDS
	unzip -q -d $(@D)/zip $(CHROMIUM_HEADLESS_SHELL_DL_DIR)/$(CHROMIUM_HEADLESS_SHELL_SOURCE)
	cp -a $(@D)/zip/chrome-headless-shell-linux64/. $(@D)/
	rm -rf $(@D)/zip
endef

define CHROMIUM_HEADLESS_SHELL_INSTALL_TARGET_CMDS
	rm -rf $(TARGET_DIR)/usr/lib/chromium-headless-shell
	mkdir -p $(TARGET_DIR)/usr/lib/chromium-headless-shell
	cp -a $(@D)/. $(TARGET_DIR)/usr/lib/chromium-headless-shell/
	rm -f $(TARGET_DIR)/usr/lib/chromium-headless-shell/deb.deps \
		$(TARGET_DIR)/usr/lib/chromium-headless-shell/rpm.deps
	ln -sf ../lib/chromium-headless-shell/chrome-headless-shell \
		$(TARGET_DIR)/usr/bin/chromium-headless-shell
endef

$(eval $(generic-package))
