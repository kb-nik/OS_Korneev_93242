#include <linux/cpumask.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/printk.h>
#include <linux/proc_fs.h>
#include <linux/string.h>
#include <linux/uaccess.h>

static struct proc_dir_entry *proc_file;

static ssize_t procfile_read(
    struct file *file, char __user *buffer,
    size_t buffer_length, loff_t *offset)
{
    char message[32];
    size_t length;

    if (*offset != 0)
        return 0;

    snprintf(message, sizeof(message), "%u\n", num_online_cpus());
    length = min(strlen(message), buffer_length);

    if (copy_to_user(buffer, message, length))
        return -EFAULT;

    *offset += length;
    return length;
}

static const struct proc_ops proc_file_ops = {
    .proc_read = procfile_read,
};

static int __init tsulab_init(void)
{
    proc_file = proc_create("tsulab", 0644, NULL, &proc_file_ops);
    if (!proc_file)
        return -ENOMEM;

    pr_info("Welcome to the Tomsk State University\n");
    return 0;
}

static void __exit tsulab_exit(void)
{
    proc_remove(proc_file);
    pr_info("Tomsk State University forever!\n");
}

module_init(tsulab_init);
module_exit(tsulab_exit);
MODULE_LICENSE("GPL");
