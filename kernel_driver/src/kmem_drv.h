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

typedef struct {
    char     name[128]; // process/package name (input)
    int      pid;       // found PID (output, <= 0 if not found)
} KmemFindPidReq;

typedef struct {
    int      pid;       // target PID (input)
    char     name[128]; // library substring e.g. "libunity.so" (input)
    uint64_t base;      // module base address (output)
    uint64_t size;      // total mapped span (output)
} KmemModBaseReq;
#pragma pack(pop)

#define KMEM_IOCTL_READ         _IOWR('K', 1, KmemReadReq)
#define KMEM_IOCTL_WRITE        _IOWR('K', 2, KmemWriteReq)
#define KMEM_IOCTL_FIND_PID     _IOWR('K', 3, KmemFindPidReq)
#define KMEM_IOCTL_GET_MOD_BASE _IOWR('K', 4, KmemModBaseReq)
