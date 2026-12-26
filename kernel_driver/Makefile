# ============================================================
#  Makefile — Build kmem_drv.ko for Android ARM64
#
#  REQUIREMENTS:
#    1. Kernel source or prebuilt headers matching your device's
#       running kernel. Get it from:
#         adb shell uname -r          → kernel version
#         adb shell cat /proc/config.gz | gunzip > kernel.config
#    2. Android NDK (for the cross-compiler)
#
#  QUICK START:
#    1. Set KDIR below to your kernel source/headers path
#    2. Set NDK_TOOLCHAIN to your NDK toolchain bin/
#    3. Run: make
#    4. Push: adb push kmem_drv.ko /data/local/tmp/
#    5. Load: adb shell "su -c 'insmod /data/local/tmp/kmem_drv.ko'"
#    6. Check: adb shell "su -c 'dmesg | grep kmem_drv'"
#    7. Verify: adb shell "ls -la /dev/kmem_drv"
#
#  KERNELSU MODULE (persist across reboots):
#    - Create /data/adb/modules/kmem_drv/
#    - Copy kmem_drv.ko there
#    - Add post-fs-data.sh: insmod /data/adb/modules/kmem_drv/kmem_drv.ko
# ============================================================

# ── CONFIGURE THESE ──────────────────────────────────────────
# Path to kernel source/headers for your device kernel
# e.g. from: https://github.com/MiCode/Xiaomi_Kernel_OpenSource
KDIR ?= $(HOME)/kernel_source

# Android NDK cross-compiler for ARM64
# e.g. from Android NDK r25+
NDK_TOOLCHAIN ?= C:/Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin

CROSS_COMPILE  := $(NDK_TOOLCHAIN)/aarch64-linux-android-
CLANG          := $(NDK_TOOLCHAIN)/clang
ARCH           := arm64
# ─────────────────────────────────────────────────────────────

obj-m := kmem_drv.o

all:
	$(MAKE) -C $(KDIR) M=$(PWD)/src \
		ARCH=$(ARCH) \
		CROSS_COMPILE=$(CROSS_COMPILE) \
		CC=$(CLANG) \
		modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD)/src clean

# Push and load on connected device
deploy: all
	adb push src/kmem_drv.ko /data/local/tmp/kmem_drv.ko
	adb shell "su -c 'rmmod kmem_drv 2>/dev/null; insmod /data/local/tmp/kmem_drv.ko'"
	adb shell "su -c 'chmod 666 /dev/kmem_drv'"
	adb shell "su -c 'dmesg | tail -5'"

# Install as KernelSU persistent module
install_ksu: all
	adb push src/kmem_drv.ko /data/local/tmp/kmem_drv.ko
	adb shell "su -c 'mkdir -p /data/adb/modules/kmem_drv'"
	adb shell "su -c 'cp /data/local/tmp/kmem_drv.ko /data/adb/modules/kmem_drv/'"
	adb push scripts/post-fs-data.sh /data/local/tmp/post-fs-data.sh
	adb shell "su -c 'cp /data/local/tmp/post-fs-data.sh /data/adb/modules/kmem_drv/'"
	adb shell "su -c 'chmod +x /data/adb/modules/kmem_drv/post-fs-data.sh'"
	@echo "KernelSU module installed. Reboot to persist."

.PHONY: all clean deploy install_ksu
