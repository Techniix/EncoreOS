################################################################################
#
# encored: built from this repository (board/encoreos/local.mk points
# ENCORED_OVERRIDE_SRCDIR at host/encored)
#
################################################################################

ENCORED_VERSION = local
ENCORED_SITE = $(BR2_EXTERNAL_ENCOREOS_PATH)/../../host/encored
ENCORED_SITE_METHOD = local
ENCORED_LICENSE = GPL-2.0-or-later

# A local source skips Buildroot's download step, where Cargo packages are
# normally vendored, and the build runs cargo --offline. Vendor the
# dependencies (pinned by Cargo.lock) before configuring (host-rustc is built by then).
define ENCORED_VENDOR_CRATES
	cd $(@D) && $(HOST_DIR)/bin/cargo vendor --locked VENDOR > $(@D)/.cargo-vendor.toml
	mkdir -p $(@D)/.cargo
	sed 's#VENDOR#$(@D)/VENDOR#' $(@D)/.cargo-vendor.toml > $(@D)/.cargo/config.toml
endef
ENCORED_PRE_CONFIGURE_HOOKS += ENCORED_VENDOR_CRATES

$(eval $(cargo-package))
