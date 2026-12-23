################################################################################
#
# python-tbxi: tbxi and macresources (MIT), pure Python, installed as modules
#
################################################################################

PYTHON_TBXI_VERSION = 0.13
PYTHON_TBXI_SOURCE = tbxi-$(PYTHON_TBXI_VERSION).tar.gz
PYTHON_TBXI_SITE = https://files.pythonhosted.org/packages/source/t/tbxi
PYTHON_TBXI_LICENSE = MIT
PYTHON_TBXI_LICENSE_FILES = LICENSE
PYTHON_TBXI_MACRESOURCES = macresources-1.2-py2.py3-none-any.whl
PYTHON_TBXI_EXTRA_DOWNLOADS = https://files.pythonhosted.org/packages/py2.py3/m/macresources/$(PYTHON_TBXI_MACRESOURCES)
PYTHON_TBXI_DEPENDENCIES = python3 host-python3

define PYTHON_TBXI_INSTALL_TARGET_CMDS
	mkdir -p $(TARGET_DIR)/usr/lib/encoreos/python
	rm -rf $(TARGET_DIR)/usr/lib/encoreos/python/tbxi $(TARGET_DIR)/usr/lib/encoreos/python/macresources
	cp -r $(@D)/tbxi $(TARGET_DIR)/usr/lib/encoreos/python/
	$(HOST_DIR)/bin/python3 -m zipfile -e $(PYTHON_TBXI_DL_DIR)/$(PYTHON_TBXI_MACRESOURCES) $(@D)/macresources-whl
	cp -r $(@D)/macresources-whl/macresources $(TARGET_DIR)/usr/lib/encoreos/python/
endef

$(eval $(generic-package))
