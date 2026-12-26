#pragma once
// ============================================================
//  KernelMemReader.h — Drop-in MemoryReader backend
//  Uses /dev/kmem_drv (our kernel module) instead of KittyMemory
//
//  HOW TO SWITCH:
//    In memory_reader.h, change:
//      #define MEM_BACKEND_KITTY   →   #define MEM_BACKEND_KERNEL
//  Then rebuild.
//
//  WHY THIS IS BETTER:
//   - Reads go via access_process_vm() in kernel space
//   - /proc/[pid]/mem is never touched
//   - Anti-cheat cannot detect reads via fd monitoring
//   - No ptrace, no procfs — completely transparent to AC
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
#pragma pack(pop)

#define KMEM_MAGIC      'K'
#define KMEM_IOCTL_READ _IOWR(KMEM_MAGIC, 1, KmemReadReq)

class KernelMemReader {
public:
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
