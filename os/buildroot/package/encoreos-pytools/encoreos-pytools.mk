################################################################################
#
# encoreos-pytools: EncoreOS's installer driver for the first start
# (tools/encoreos: the package root, oracle/ and disk/), and the classic
# icons of Linux apps (icons/)
#
################################################################################

ENCOREOS_PYTOOLS_VERSION = local
ENCOREOS_PYTOOLS_SITE = $(BR2_EXTERNAL_ENCOREOS_PATH)/../../tools/encoreos
ENCOREOS_PYTOOLS_SITE_METHOD = local
ENCOREOS_PYTOOLS_LICENSE = GPL-2.0-or-later
ENCOREOS_PYTOOLS_DEPENDENCIES = python3 python-pillow python-tbxi tesseract-ocr

define ENCOREOS_PYTOOLS_INSTALL_TARGET_CMDS
	rm -rf $(TARGET_DIR)/usr/lib/encoreos/python/encoreos
	mkdir -p $(TARGET_DIR)/usr/lib/encoreos/python/encoreos
	$(INSTALL) -m 0644 $(@D)/__init__.py $(@D)/infinitehd.py $(@D)/linuxsystem.py $(@D)/setup.py $(@D)/library.py $(@D)/update.py $(@D)/maclocale.py $(@D)/macfonts.py $(@D)/restore.py $(@D)/backup.py $(TARGET_DIR)/usr/lib/encoreos/python/encoreos/
	# the Happy Mac from the person's own ROM file (needs python-tbxi), and fonts
	mkdir -p $(TARGET_DIR)/usr/lib/encoreos/python/encoreos/pipeline $(TARGET_DIR)/usr/lib/encoreos/python/encoreos/mac
	$(INSTALL) -m 0644 $(@D)/pipeline/__init__.py $(@D)/pipeline/splash_art.py $(TARGET_DIR)/usr/lib/encoreos/python/encoreos/pipeline/
	$(INSTALL) -m 0644 $(@D)/mac/__init__.py $(@D)/mac/cicn.py $(@D)/mac/rsrc.py $(TARGET_DIR)/usr/lib/encoreos/python/encoreos/mac/
	for d in oracle disk icons; do \
		mkdir -p $(TARGET_DIR)/usr/lib/encoreos/python/encoreos/$$d && \
		$(INSTALL) -m 0644 $(@D)/$$d/*.py $(TARGET_DIR)/usr/lib/encoreos/python/encoreos/$$d/ || exit 1; \
	done
endef

$(eval $(generic-package))
