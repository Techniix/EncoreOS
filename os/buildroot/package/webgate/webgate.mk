################################################################################
#
# webgate: built from this repository (host/webgate); no crate
# dependencies, so nothing to vendor
#
################################################################################

WEBGATE_VERSION = local
WEBGATE_SITE = $(BR2_EXTERNAL_ENCOREOS_PATH)/../../host/webgate
WEBGATE_SITE_METHOD = local
WEBGATE_LICENSE = GPL-2.0-or-later

$(eval $(cargo-package))
