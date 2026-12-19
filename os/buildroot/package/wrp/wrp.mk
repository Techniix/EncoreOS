################################################################################
#
# wrp: the Web Rendering Proxy (EncoreOS "Full web")
#
################################################################################

# Pinned to the commit evaluated with Mac OS 9.2.2 (docs/PROJECT.md)
WRP_VERSION = 10c7498eb49430bbdaea3af01bd7ec58a978c7af
WRP_SITE = $(call github,tenox7,wrp,$(WRP_VERSION))
WRP_LICENSE = Apache-2.0
WRP_LICENSE_FILES = LICENSE
WRP_GOMOD = github.com/tenox7/wrp

$(eval $(golang-package))
