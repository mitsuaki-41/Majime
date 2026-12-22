# Run "make" after extracting relink.tar.xz. Keep original object order.
.DEFAULT_GOAL := relink
include relink-inputs.mk
TARGET = Majime
BUILD_PRX = 1
PSP_LARGE_MEMORY = 0
PSP_EBOOT_ICON = ICON0.PNG
PTHREAD = pthread-embedded/platform/psp
LIBDIR = $(PTHREAD) lib
LDFLAGS = -Wl,-Map=Majime.map
PSPSDK := $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

.PHONY: relink
relink:
	$(MAKE) -B -C $(PTHREAD) libpthread.a
	$(MAKE) -W main.o EBOOT.PBP
	grep -Fq '$(PTHREAD)/libpthread.a(' Majime.map
