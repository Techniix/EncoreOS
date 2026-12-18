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
