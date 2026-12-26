/* kmem_drv.h — shared between kernel module and userspace
 * Include this in both kmem_drv.c and KernelMemReader.h
 */
#pragma once
#include <stdint.h>

#define KMEM_DEVICE_PATH "/dev/kmem_drv"
#define KMEM_MAGIC       'K'

#pragma pack(push, 1)
typedef struct {
    int      pid;
    uint64_t addr;
    uint64_t buf;    // userspace ptr (output buffer)
    uint64_t size;
    int      result; // bytes read (output)
} KmemReadReq;

typedef struct {
    int      pid;
    uint64_t addr;
    uint64_t buf;    // userspace ptr (input buffer)
    uint64_t size;
    int      result;
} KmemWriteReq;
#pragma pack(pop)

#define KMEM_IOCTL_READ  _IOWR('K', 1, KmemReadReq)
#define KMEM_IOCTL_WRITE _IOWR('K', 2, KmemWriteReq)
