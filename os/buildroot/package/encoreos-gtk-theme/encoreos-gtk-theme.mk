################################################################################
#
# encoreos-gtk-theme: the Platinum look for Linux apps (GTK 3 and 4)
#
# B00merang Project's Mac OS 9 theme at a fixed commit, kept as data for
# the Linux system (Debian with Flatpak, where Linux apps run): the Linux
# system copies it into the Linux user's ~/.themes and points GTK at it
# (tools/encoreos/linuxsystem.py, set_theme).
#
################################################################################

ENCOREOS_GTK_THEME_VERSION = ca8a5d2a3fb1976cf904133574a3d0022ac2cf71
ENCOREOS_GTK_THEME_SITE = $(call github,B00merang-Project,Mac-OS-9-Classic,$(ENCOREOS_GTK_THEME_VERSION))
ENCOREOS_GTK_THEME_LICENSE = GPL-3.0
ENCOREOS_GTK_THEME_LICENSE_FILES = LICENSE

ENCOREOS_GTK_THEME_DEST = $(TARGET_DIR)/usr/share/encoreos/gtk-theme/EncoreOS-Platinum

define ENCOREOS_GTK_THEME_INSTALL_TARGET_CMDS
	rm -rf $(ENCOREOS_GTK_THEME_DEST)
	mkdir -p $(ENCOREOS_GTK_THEME_DEST)
	cp -a $(@D)/gtk-3.0 $(@D)/gtk-4.0 $(@D)/LICENSE $(ENCOREOS_GTK_THEME_DEST)/
	for v in gtk-3.0 gtk-4.0; do \
		cat $(ENCOREOS_GTK_THEME_PKGDIR)/encoreos.css >> $(ENCOREOS_GTK_THEME_DEST)/$$v/gtk.css || exit 1; \
	done
	sed -e 's/^Name=.*/Name=EncoreOS-Platinum/' -e 's/^GtkTheme=.*/GtkTheme=EncoreOS-Platinum/' $(@D)/index.theme > $(ENCOREOS_GTK_THEME_DEST)/index.theme
	printf '%s\n' "EncoreOS-Platinum is B00merang Project's \"Mac OS 9\" GTK theme" \
		"(https://github.com/B00merang-Project/Mac-OS-9-Classic, commit $(ENCOREOS_GTK_THEME_VERSION)), GPL-3.0," \
		"with EncoreOS's additions (encoreos.css, appended to gtk.css): plain header bars, no title buttons." \
		> $(ENCOREOS_GTK_THEME_DEST)/README
endef

$(eval $(generic-package))
