################################################################################
#
# encore-ws: the window server for Linux apps, built from this repository
#
################################################################################

ENCORE_WS_VERSION = local
ENCORE_WS_SITE = $(BR2_EXTERNAL_ENCOREOS_PATH)/../../host/windowserver
ENCORE_WS_SITE_METHOD = local
ENCORE_WS_LICENSE = MIT
ENCORE_WS_DEPENDENCIES = host-wayland wlroots libxkbcommon pixman libdrm wayland
ENCORE_WS_CONF_OPTS = -Dserver=enabled

$(eval $(meson-package))
