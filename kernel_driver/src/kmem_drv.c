// ============================================================
//  kmem_drv.c — Kernel memory reader driver for Android ARM64
//  Compiled as a KernelSU module (.ko)
//
//  USAGE (from userspace):
//    int fd = open("/dev/kmem_drv", O_RDWR);
//    KmemReadReq req = { .pid = target_pid, .addr = addr, .buf = buf, .size = size };
//    ioctl(fd, KMEM_IOCTL_READ, &req);
//    close(fd);
//
//  Reads are done via access_process_vm() in kernel context.
//  This does NOT appear in /proc/[pid]/mem access patterns.
// ============================================================

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/mm.h>
#include <linux/sched.h>
#include <linux/sched/signal.h>
#include <linux/sched/mm.h>
#include <linux/pid.h>
#include <linux/dcache.h>
#include <linux/version.h>

// Shared with userspace (keep in sync with kmem_drv.h)
#define KMEM_DEVICE_NAME        "kmem_drv"
#define KMEM_MAGIC              'K'
#define KMEM_IOCTL_READ         _IOWR(KMEM_MAGIC, 1, struct KmemReadReq)
#define KMEM_IOCTL_WRITE        _IOWR(KMEM_MAGIC, 2, struct KmemWriteReq)
#define KMEM_IOCTL_FIND_PID     _IOWR(KMEM_MAGIC, 3, struct KmemFindPidReq)
#define KMEM_IOCTL_GET_MOD_BASE _IOWR(KMEM_MAGIC, 4, struct KmemModBaseReq)

#pragma pack(push, 1)
struct KmemReadReq {
    int      pid;        // target process PID
    uint64_t addr;       // virtual address to read from
    uint64_t buf;        // userspace buffer pointer (output)
    uint64_t size;       // bytes to read
    int      result;     // bytes actually read (output)
};

struct KmemWriteReq {
    int      pid;
    uint64_t addr;
    uint64_t buf;        // userspace buffer pointer (input)
    uint64_t size;
    int      result;
};

struct KmemFindPidReq {
    char     name[128];
    int      pid;
};

struct KmemModBaseReq {
    int      pid;
    char     name[128];
    uint64_t base;
    uint64_t size;
};
#pragma pack(pop)

// ── Module globals ────────────────────────────────────────────────────────
static dev_t       g_devNum;
static struct cdev g_cdev;
static struct class *g_class = NULL;

// ── Helpers ───────────────────────────────────────────────────────────────

// Get task_struct* for a pid
static struct task_struct *get_task_by_pid(pid_t pid) {
    struct task_struct *task;
    struct pid *pid_struct = find_get_pid(pid);
    if (!pid_struct)
        return NULL;
    task = get_pid_task(pid_struct, PIDTYPE_PID);
    put_pid(pid_struct);
    return task;
}

// Read `size` bytes from task's virtual address `addr` into kernel buffer `kbuf`
static ssize_t read_process_memory(struct task_struct *task, uint64_t addr,
                                   void *kbuf, size_t size) {
    struct mm_struct *mm;
    ssize_t ret;

    if (!task || !kbuf || size == 0 || size > (4 * 1024 * 1024))
        return -EINVAL;

    mm = get_task_mm(task);
    if (!mm)
        return -ESRCH;

    ret = access_process_vm(task, (unsigned long)addr, kbuf, size, FOLL_FORCE);
    mmput(mm);
    return ret;
}

// Write `size` bytes from kernel buffer `kbuf` to task's virtual address `addr`
static ssize_t write_process_memory(struct task_struct *task, uint64_t addr,
                                    void *kbuf, size_t size) {
    struct mm_struct *mm;
    ssize_t ret;

    if (!task || !kbuf || size == 0 || size > (4 * 1024 * 1024))
        return -EINVAL;

    mm = get_task_mm(task);
    if (!mm)
        return -ESRCH;

    ret = access_process_vm(task, (unsigned long)addr, kbuf, size,
                            FOLL_FORCE | FOLL_WRITE);
    mmput(mm);
    return ret;
}

// ── ioctl handler ─────────────────────────────────────────────────────────
static long kmem_ioctl(struct file *file, unsigned int cmd, unsigned long arg) {
    switch (cmd) {

    case KMEM_IOCTL_READ: {
        struct KmemReadReq req;
        struct task_struct *task;
        uint8_t stack_buf[256];
        void *kbuf;
        ssize_t bytes;

        if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
            return -EFAULT;

        if (req.size == 0 || req.size > (4 * 1024 * 1024) || req.buf == 0)
            return -EINVAL;

        task = get_task_by_pid((pid_t)req.pid);
        if (!task) {
            req.result = -1;
            copy_to_user((void __user *)arg, &req, sizeof(req));
            return -ESRCH;
        }

        if (req.size <= sizeof(stack_buf)) {
            kbuf = stack_buf;
        } else {
            kbuf = kmalloc(req.size, GFP_KERNEL);
            if (!kbuf) {
                put_task_struct(task);
                return -ENOMEM;
            }
        }

        bytes = read_process_memory(task, req.addr, kbuf, (size_t)req.size);
        put_task_struct(task);

        if (bytes > 0) {
            if (copy_to_user((void __user *)req.buf, kbuf, bytes)) {
                if (kbuf != stack_buf) kfree(kbuf);
                return -EFAULT;
            }
        }
        if (kbuf != stack_buf) kfree(kbuf);

        req.result = (int)bytes;
        if (copy_to_user((void __user *)arg, &req, sizeof(req)))
            return -EFAULT;
        return 0;
    }

    case KMEM_IOCTL_WRITE: {
        struct KmemWriteReq req;
        struct task_struct *task;
        void *kbuf;
        ssize_t bytes;

        if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
            return -EFAULT;

        if (req.size == 0 || req.size > (4 * 1024 * 1024) || req.buf == 0)
            return -EINVAL;

        kbuf = kmalloc(req.size, GFP_KERNEL);
        if (!kbuf)
            return -ENOMEM;

        if (copy_from_user(kbuf, (void __user *)req.buf, req.size)) {
            kfree(kbuf);
            return -EFAULT;
        }

        task = get_task_by_pid((pid_t)req.pid);
        if (!task) {
            kfree(kbuf);
            req.result = -1;
            copy_to_user((void __user *)arg, &req, sizeof(req));
            return -ESRCH;
        }

        bytes = write_process_memory(task, req.addr, kbuf, (size_t)req.size);
        put_task_struct(task);
        kfree(kbuf);

        req.result = (int)bytes;
        if (copy_to_user((void __user *)arg, &req, sizeof(req)))
            return -EFAULT;
        return 0;
    }

    case KMEM_IOCTL_FIND_PID: {
        struct KmemFindPidReq req;
        struct task_struct *p;
        int found_pid = -1;

        if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
            return -EFAULT;
        req.name[sizeof(req.name) - 1] = '\0';
        if (req.name[0] == '\0')
            return -EINVAL;

        rcu_read_lock();
        for_each_process(p) {
            if (p->tgid != p->pid)
                continue;
            if (strcmp(p->comm, req.name) == 0) {
                found_pid = p->tgid;
                break;
            }
            if (p->mm && p->mm->arg_start && p->mm->arg_end > p->mm->arg_start) {
                unsigned long arg_len = p->mm->arg_end - p->mm->arg_start;
                char cmdline[128];
                size_t to_read = arg_len < sizeof(cmdline) - 1 ? arg_len : sizeof(cmdline) - 1;
                if (to_read > 0) {
                    get_task_struct(p);
                    rcu_read_unlock();
                    {
                        struct mm_struct *mm = get_task_mm(p);
                        if (mm) {
                            ssize_t n = access_process_vm(p, p->mm->arg_start, cmdline, to_read, FOLL_FORCE);
                            mmput(mm);
                            if (n > 0) {
                                cmdline[n] = '\0';
                                if (strcmp(cmdline, req.name) == 0) {
                                    found_pid = p->tgid;
                                }
                            }
                        }
                    }
                    if (found_pid > 0) {
                        put_task_struct(p);
                        goto found_pid_done;
                    }
                    rcu_read_lock();
                    put_task_struct(p);
                }
            }
        }
        rcu_read_unlock();

found_pid_done:
        req.pid = found_pid;
        if (copy_to_user((void __user *)arg, &req, sizeof(req)))
            return -EFAULT;
        return 0;
    }

    case KMEM_IOCTL_GET_MOD_BASE: {
        struct KmemModBaseReq req;
        struct task_struct *task;
        struct mm_struct *mm;
        struct vm_area_struct *vma;
        uint64_t base = 0;
        uint64_t max_end = 0;
        char path_buf[512];

        if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
            return -EFAULT;
        req.name[sizeof(req.name) - 1] = '\0';
        if (req.name[0] == '\0' || req.pid <= 0)
            return -EINVAL;

        task = get_task_by_pid((pid_t)req.pid);
        if (!task)
            return -ESRCH;

        mm = get_task_mm(task);
        put_task_struct(task);
        if (!mm)
            return -ESRCH;

        down_read(&mm->mmap_lock);
        {
            VMA_ITERATOR(vmi, mm, 0);
            for_each_vma(vmi, vma) {
                char *p;
                if (!vma->vm_file)
                    continue;
                p = d_path(&vma->vm_file->f_path, path_buf, sizeof(path_buf));
                if (IS_ERR(p))
                    continue;
                if (strstr(p, req.name) != NULL) {
                    if (base == 0 || vma->vm_start < base)
                        base = vma->vm_start;
                    if (vma->vm_end > max_end)
                        max_end = vma->vm_end;
                }
            }
        }
        up_read(&mm->mmap_lock);
        mmput(mm);

        req.base = base;
        req.size = (base && max_end > base) ? (max_end - base) : 0;
        if (copy_to_user((void __user *)arg, &req, sizeof(req)))
            return -EFAULT;
        return 0;
    }

    default:
        return -ENOTTY;
    }
}

// ── File operations ───────────────────────────────────────────────────────
static int kmem_open(struct inode *inode, struct file *file) {
    return 0;
}

static int kmem_release(struct inode *inode, struct file *file) {
    return 0;
}

static const struct file_operations kmem_fops = {
    .owner          = THIS_MODULE,
    .open           = kmem_open,
    .release        = kmem_release,
    .unlocked_ioctl = kmem_ioctl,
    .compat_ioctl   = kmem_ioctl,
};

// ── Module init/exit ──────────────────────────────────────────────────────
static int __init kmem_drv_init(void) {
    int ret;
    struct device *dev;

    ret = alloc_chrdev_region(&g_devNum, 0, 1, KMEM_DEVICE_NAME);
    if (ret < 0) {
        pr_err("kmem_drv: alloc_chrdev_region failed: %d\n", ret);
        return ret;
    }

    cdev_init(&g_cdev, &kmem_fops);
    g_cdev.owner = THIS_MODULE;

    ret = cdev_add(&g_cdev, g_devNum, 1);
    if (ret < 0) {
        pr_err("kmem_drv: cdev_add failed: %d\n", ret);
        goto err_unreg;
    }

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    g_class = class_create(KMEM_DEVICE_NAME);
#else
    g_class = class_create(THIS_MODULE, KMEM_DEVICE_NAME);
#endif
    if (IS_ERR(g_class)) {
        ret = PTR_ERR(g_class);
        pr_err("kmem_drv: class_create failed: %d\n", ret);
        goto err_cdev;
    }

    dev = device_create(g_class, NULL, g_devNum, NULL, KMEM_DEVICE_NAME);
    if (IS_ERR(dev)) {
        ret = PTR_ERR(dev);
        pr_err("kmem_drv: device_create failed: %d\n", ret);
        goto err_class;
    }

    pr_info("kmem_drv: loaded — /dev/%s ready\n", KMEM_DEVICE_NAME);
    return 0;

err_class:
    class_destroy(g_class);
err_cdev:
    cdev_del(&g_cdev);
err_unreg:
    unregister_chrdev_region(g_devNum, 1);
    return ret;
}

static void __exit kmem_drv_exit(void) {
    device_destroy(g_class, g_devNum);
    class_destroy(g_class);
    cdev_del(&g_cdev);
    unregister_chrdev_region(g_devNum, 1);
    pr_info("kmem_drv: unloaded\n");
}

module_init(kmem_drv_init);
module_exit(kmem_drv_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("CodmESP");
MODULE_DESCRIPTION("Kernel memory reader — access_process_vm via ioctl");
MODULE_VERSION("1.0");
