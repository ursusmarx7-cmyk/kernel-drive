#pragma once
// ============================================================
//  KernelMemReader.h — Checked client for /dev/kmem_drv.
//  Backend selection is performed by ProcessManager.
//  The packed request layouts must match the loaded module.
//  No detection or invisibility guarantees have been established.
// ============================================================

#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/ioctl.h>

// IOCTL interface (must match kernel module)
#pragma pack(push, 1)
struct KmemReadReq {
    int      pid;
    uint64_t addr;
    uint64_t buf;
    uint64_t size;
    int      result;
};

struct KmemWriteReq {
    int pid;
    uint64_t addr;
    uint64_t buf;
    uint64_t size;
    int result;
};

struct KmemFindPidReq {
    char name[128];
    int  pid;
};

struct KmemModBaseReq {
    int      pid;
    char     name[128];
    uint64_t base;
    uint64_t size;
};
#pragma pack(pop)
static_assert(sizeof(KmemReadReq) == 32 && sizeof(KmemWriteReq) == 32);

#define KMEM_MAGIC              'K'
#define KMEM_IOCTL_READ         _IOWR(KMEM_MAGIC, 1, KmemReadReq)
#define KMEM_IOCTL_WRITE        _IOWR(KMEM_MAGIC, 2, KmemWriteReq)
#define KMEM_IOCTL_FIND_PID     _IOWR(KMEM_MAGIC, 3, KmemFindPidReq)
#define KMEM_IOCTL_GET_MOD_BASE _IOWR(KMEM_MAGIC, 4, KmemModBaseReq)

class KernelMemReader {
public:
    KernelMemReader() : m_pid(-1), m_fd(-1) { Open(); }
    explicit KernelMemReader(int targetPid)
        : m_pid(targetPid), m_fd(-1) {
        Open();
    }

    ~KernelMemReader() {
        Close();
    }

    // Non-copyable
    KernelMemReader(const KernelMemReader&) = delete;
    KernelMemReader& operator=(const KernelMemReader&) = delete;

    bool IsValid() const { return m_fd >= 0 && m_pid > 0; }
    bool IsDeviceOpen() const { return m_fd >= 0; }

    int FindPid(const char* name) {
        if (m_fd < 0 || !name || !name[0])
            return -1;
        KmemFindPidReq req{};
        std::strncpy(req.name, name, sizeof(req.name) - 1);
        req.pid = -1;
        if (ioctl(m_fd, KMEM_IOCTL_FIND_PID, &req) < 0)
            return -1;
        return req.pid;
    }

    bool GetModuleBase(const char* name, uintptr_t& outBase, size_t& outSize) {
        outBase = 0;
        outSize = 0;
        if (m_fd < 0 || m_pid <= 0 || !name || !name[0])
            return false;
        KmemModBaseReq req{};
        req.pid = m_pid;
        std::strncpy(req.name, name, sizeof(req.name) - 1);
        if (ioctl(m_fd, KMEM_IOCTL_GET_MOD_BASE, &req) < 0 || req.base == 0)
            return false;
        outBase = static_cast<uintptr_t>(req.base);
        outSize = static_cast<size_t>(req.size);
        return true;
    }

    // Read `size` bytes from target process at `address` into `outBuf`
    // Returns number of bytes read, or 0 on failure.
    size_t ReadMem(uint64_t address, void* outBuf, size_t size) {
        if (!IsValid() || !outBuf || size == 0 || address == 0)
            return 0;

        KmemReadReq req{};
        req.pid    = m_pid;
        req.addr   = address;
        req.buf    = reinterpret_cast<uint64_t>(outBuf);
        req.size   = static_cast<uint64_t>(size);
        req.result = 0;

        int ret = ioctl(m_fd, KMEM_IOCTL_READ, &req);
        if (ret < 0 || req.result <= 0)
            return 0;

        return static_cast<size_t>(req.result);
    }

    // Typed read helper
    template<typename T>
    T Read(uint64_t address) {
        T val{};
        ReadMem(address, &val, sizeof(T));
        return val;
    }

    size_t WriteMem(uint64_t address, const void* input, size_t size) {
        if (!IsValid() || !input || !address || !size || size > 4*1024*1024) return 0;
        KmemWriteReq req{};
        req.pid=m_pid; req.addr=address;
        req.buf=reinterpret_cast<uint64_t>(input); req.size=size;
        if (ioctl(m_fd,KMEM_IOCTL_WRITE,&req)<0 || req.result<=0 || static_cast<size_t>(req.result)>size) return 0;
        return static_cast<size_t>(req.result);
    }

    // Re-open device (call if device wasn't ready yet)
    void Open() {
        if (m_fd >= 0) return;
        m_fd = open("/dev/kmem_drv", O_RDWR);
        // Device may not be available yet — caller should retry
    }

    void Close() {
        if (m_fd >= 0) {
            close(m_fd);
            m_fd = -1;
        }
    }

    void SetPid(int pid) { m_pid = pid; }
    int  GetPid()  const { return m_pid; }

private:
    int m_pid;
    int m_fd;
};
