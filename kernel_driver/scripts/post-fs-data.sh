#!/system/bin/sh
# KernelSU post-fs-data.sh — runs at boot before /data is fully mounted
# Loads kmem_drv.ko and sets permissions

MODDIR="${0%/*}"
MODULE_KO="${MODDIR}/kmem_drv.ko"

# Load the module
if [ -f "${MODULE_KO}" ]; then
    insmod "${MODULE_KO}"
    sleep 0.5
    # Allow all users to access (CodmESP runs as root anyway)
    chmod 600 /dev/kmem_drv
    echo "[kmem_drv] Loaded successfully" > /dev/kmsg
else
    echo "[kmem_drv] ERROR: ${MODULE_KO} not found" > /dev/kmsg
fi
