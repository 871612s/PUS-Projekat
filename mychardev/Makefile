obj-m += mychardev.o

KDIR := $(HOME)/embedded/buildroot/output/build/linux-6.18.7

CROSS_COMPILE := $(HOME)/embedded/buildroot/output/host/bin/aarch64-buildroot-linux-gnu-

ARCH := arm64

.PHONY: all clean

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean
