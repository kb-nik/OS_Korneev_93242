#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/printk.h>
#include <linux/random.h>
#include <linux/workqueue.h>

struct lab_work {
    struct work_struct work;
    unsigned int id;
    unsigned int stages;
    unsigned int completed;
};

static struct lab_work items[5];
static struct workqueue_struct *queue;

static void lab_work_handler(struct work_struct *work)
{
    struct lab_work *item;
    unsigned int stage;

    item = container_of(work, struct lab_work, work);
    for (stage = 0; stage < item->stages; ++stage) {
        pr_info("work %u: stage %u/%u\n",
                item->id, stage + 1, item->stages);
        msleep(1000);
        item->completed = stage + 1;
    }

    pr_info("work %u finished: %u/%u stages\n",
            item->id, item->completed, item->stages);
}

static int __init tsulab_init(void)
{
    unsigned int i;

    queue = alloc_ordered_workqueue("tsulab_queue", 0);
    if (!queue)
        return -ENOMEM;

    for (i = 0; i < ARRAY_SIZE(items); ++i) {
        items[i].id = i + 1;
        items[i].stages = get_random_u32_inclusive(2, 4);
        INIT_WORK(&items[i].work, lab_work_handler);
        queue_work(queue, &items[i].work);
    }

    return 0;
}

static void __exit tsulab_exit(void)
{
    flush_workqueue(queue);
    destroy_workqueue(queue);
    pr_info("tsulab: all works completed\n");
}

module_init(tsulab_init);
module_exit(tsulab_exit);
MODULE_LICENSE("GPL");
