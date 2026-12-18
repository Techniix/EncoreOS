# macrt is Buildroot's QEMU package built from the EncoreOS tree: the
# pinned upstream QEMU with macrt/patches applied (prepare it with
# os/buildroot/prepare-macrt.sh, which sets MACRT_SRC).
ifneq ($(MACRT_SRC),)
QEMU_OVERRIDE_SRCDIR = $(MACRT_SRC)
endif

