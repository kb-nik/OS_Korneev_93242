#include <linux/bio.h>
#include <linux/blk-mq.h>
#include <linux/blkdev.h>
#include <linux/err.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/string.h>

#define DEVICE_NAME "tsuzero"
#define CAPACITY_SECTORS (16 * 1024 * 1024 / SECTOR_SIZE)
#define QUEUE_DEPTH 16

static struct blk_mq_tag_set tags;
static struct gendisk *disk;

static blk_status_t tsuzero_queue_rq(struct blk_mq_hw_ctx *hctx,
				   const struct blk_mq_queue_data *data)
{
	struct request *request = data->rq;
	struct bio *bio;

	if (req_op(request) != REQ_OP_READ)
		return BLK_STS_NOTSUPP;

	blk_mq_start_request(request);
	__rq_for_each_bio(bio, request)
		zero_fill_bio(bio);
	blk_mq_end_request(request, BLK_STS_OK);

	return BLK_STS_OK;
}

static const struct blk_mq_ops tsuzero_mq_ops = {
	.queue_rq = tsuzero_queue_rq,
};

static const struct block_device_operations tsuzero_disk_ops = {
	.owner = THIS_MODULE,
};

static int __init tsuzero_init(void)
{
	int ret;

	ret = blk_mq_alloc_sq_tag_set(&tags, &tsuzero_mq_ops, QUEUE_DEPTH, 0);
	if (ret)
		return ret;

	disk = blk_mq_alloc_disk(&tags, NULL, NULL);
	if (IS_ERR(disk)) {
		ret = PTR_ERR(disk);
		goto free_tags;
	}

	disk->fops = &tsuzero_disk_ops;
	disk->flags |= GENHD_FL_NO_PART;
	strscpy(disk->disk_name, DEVICE_NAME, sizeof(disk->disk_name));
	set_capacity(disk, CAPACITY_SECTORS);
	set_disk_ro(disk, true);

	ret = add_disk(disk);
	if (ret)
		goto put_disk;

	return 0;

put_disk:
	put_disk(disk);
free_tags:
	blk_mq_free_tag_set(&tags);
	return ret;
}

static void __exit tsuzero_exit(void)
{
	del_gendisk(disk);
	put_disk(disk);
	blk_mq_free_tag_set(&tags);
}

module_init(tsuzero_init);
module_exit(tsuzero_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Read-only zero-filled block device");
