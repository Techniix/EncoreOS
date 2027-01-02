include $(sort $(wildcard $(BR2_EXTERNAL_ENCOREOS_PATH)/package/*/*.mk))

# macrt (Buildroot's QEMU package built from the EncoreOS source, see
# board/encoreos/local.mk). Buildroot's configure line turns off audio
# drivers, 9P and plugins; macrt needs PipeWire sound for virtio-sound,
# 9P for shared folders (M5) and TCG plugins for the profiler. These come
# after Buildroot's own options, so they win. External .mk files are read
# after Buildroot's packages, and QEMU_OPTS is expanded when the configure
# step runs.
ifeq ($(BR2_PACKAGE_PIPEWIRE),y)
QEMU_OPTS += --audio-drv-list=pipewire
endif
QEMU_OPTS += --enable-virtfs --enable-plugins
QEMU_DEPENDENCIES += libcap-ng attr
# USB devices given to Mac OS (Real Hardware control panel)
QEMU_OPTS += --enable-libusb
QEMU_DEPENDENCIES += libusb

# SDL's own drivers for game controllers (HIDAPI, over hidraw). Buildroot
# turns them off; with them a DualSense or Switch Pro shows its player
# light and rumbles with its own motors' strength, and pads the kernel has
# no driver for work. The libusb way stays off: hidraw reaches the same
# pads without taking them from the kernel.
SDL2_CONF_OPTS += --enable-hidapi-joystick

# PostScript printers: PDF becomes PostScript with Ghostscript, not with
# poppler's pdftops, which Buildroot sets and the image does not have
CUPS_FILTERS_CONF_OPTS += --with-pdftops=gs

# Who may use a scanner's USB or SCSI device (the group scanner)
define ENCOREOS_SANE_UDEV_RULES
	mkdir -p $(TARGET_DIR)/usr/lib/udev/rules.d
	sh $(BR2_EXTERNAL_ENCOREOS_PATH)/board/encoreos/sane-rules.sh $(@D) \
		> $(TARGET_DIR)/usr/lib/udev/rules.d/60-libsane.rules
endef
SANE_BACKENDS_POST_INSTALL_TARGET_HOOKS += ENCOREOS_SANE_UDEV_RULES
