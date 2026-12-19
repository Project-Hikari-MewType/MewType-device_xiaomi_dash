/*
 * block2mtd.c - create an mtd from a block device
 *
 * Copyright (C) 2001,2002	Simon Evans <spse@secret.org.uk>
 * Copyright (C) 2004-2006	Joern Engel <joern@wh.fh-wedel.de>
 *
 * Licence: GPL
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#define BLOCK2MTD_RETRY_ATTEMPTS	5
#define BLOCK2MTD_RETRY_DELAY_MS	2000

#include <linux/module.h>
#include <linux/fs.h>
#include <linux/blkdev.h>
#include <linux/backing-dev.h>
#include <linux/bio.h>
#include <linux/pagemap.h>
#include <linux/list.h>
#include <linux/init.h>
#include <linux/mtd/mtd.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/major.h>
#include <linux/workqueue.h>

/* Maximum number of comma-separated items in the 'block2mtd=' parameter */
#define BLOCK2MTD_PARAM_MAX_COUNT 3

/* Info for the block device */
struct block2mtd_dev {
	struct list_head list;
	struct block_device *bdev;
	struct mtd_info mtd;
	struct mutex write_mutex;
};

/* Static info about the MTD, used in cleanup_module */
static LIST_HEAD(blkmtd_device_list);

struct block2mtd_retry_info {
	char *devname;
	int erase_size;
	size_t boot_mode;
	unsigned int attempt;
};

static DEFINE_MUTEX(block2mtd_retry_lock);
static struct block2mtd_retry_info *block2mtd_retry_info;
static bool block2mtd_retry_stopping;
static void block2mtd_retry_workfn(struct work_struct *work);
static DECLARE_DELAYED_WORK(block2mtd_retry_work,
			    block2mtd_retry_workfn);

static struct page *page_read(struct address_space *mapping, pgoff_t index)
{
	return read_mapping_page(mapping, index, NULL);
}

/* erase a specified part of the device */
static int _block2mtd_erase(struct block2mtd_dev *dev, loff_t to, size_t len)
{
	struct address_space *mapping = dev->bdev->bd_inode->i_mapping;
	struct page *page;
	pgoff_t index = to >> PAGE_SHIFT;	// page index
	int pages = len >> PAGE_SHIFT;
	u_long *p;
	u_long *max;

	while (pages) {
		page = page_read(mapping, index);
		if (IS_ERR(page))
			return PTR_ERR(page);

		max = page_address(page) + PAGE_SIZE;
		for (p=page_address(page); p<max; p++)
			if (*p != -1UL) {
				lock_page(page);
				memset(page_address(page), 0xff, PAGE_SIZE);
				set_page_dirty(page);
				unlock_page(page);
				balance_dirty_pages_ratelimited(mapping);
				break;
			}

		put_page(page);
		pages--;
		index++;
	}
	return 0;
}
static int block2mtd_erase(struct mtd_info *mtd, struct erase_info *instr)
{
	struct block2mtd_dev *dev = mtd->priv;
	size_t from = instr->addr;
	size_t len = instr->len;
	int err;

	mutex_lock(&dev->write_mutex);
	err = _block2mtd_erase(dev, from, len);
	mutex_unlock(&dev->write_mutex);
	if (err)
		pr_err("erase failed err = %d\n", err);

	return err;
}

static int block2mtd_read(struct mtd_info *mtd, loff_t from, size_t len,
		size_t *retlen, u_char *buf)
{
	struct block2mtd_dev *dev = mtd->priv;
	struct address_space *mapping = dev->bdev->bd_inode->i_mapping;
	struct page *page;
	pgoff_t index = from >> PAGE_SHIFT;
	int offset = from & (PAGE_SIZE-1);
	int cpylen;

	while (len) {
		if ((offset + len) > PAGE_SIZE)
			cpylen = PAGE_SIZE - offset;	// multiple pages
		else
			cpylen = len;	// this page
		len = len - cpylen;

		page = page_read(mapping, index);
		if (IS_ERR(page))
			return PTR_ERR(page);

		memcpy(buf, page_address(page) + offset, cpylen);
		put_page(page);

		if (retlen)
			*retlen += cpylen;
		buf += cpylen;
		offset = 0;
		index++;
	}
	return 0;
}

/* write data to the underlying device */
static int _block2mtd_write(struct block2mtd_dev *dev, const u_char *buf,
		loff_t to, size_t len, size_t *retlen)
{
	struct page *page;
	struct address_space *mapping = dev->bdev->bd_inode->i_mapping;
	pgoff_t index = to >> PAGE_SHIFT;	// page index
	int offset = to & ~PAGE_MASK;	// page offset
	int cpylen;

	while (len) {
		if ((offset+len) > PAGE_SIZE)
			cpylen = PAGE_SIZE - offset;	// multiple pages
		else
			cpylen = len;			// this page
		len = len - cpylen;

		page = page_read(mapping, index);
		if (IS_ERR(page))
			return PTR_ERR(page);

		if (memcmp(page_address(page)+offset, buf, cpylen)) {
			lock_page(page);
			memcpy(page_address(page) + offset, buf, cpylen);
			set_page_dirty(page);
			unlock_page(page);
			balance_dirty_pages_ratelimited(mapping);
		}
		put_page(page);

		if (retlen)
			*retlen += cpylen;

		buf += cpylen;
		offset = 0;
		index++;
	}
	return 0;
}

static int block2mtd_write(struct mtd_info *mtd, loff_t to, size_t len,
		size_t *retlen, const u_char *buf)
{
	struct block2mtd_dev *dev = mtd->priv;
	int err;

	mutex_lock(&dev->write_mutex);
	err = _block2mtd_write(dev, buf, to, len, retlen);
	mutex_unlock(&dev->write_mutex);
	if (err > 0)
		err = 0;
	return err;
}

/* sync the device - wait until the write queue is empty */
static void block2mtd_sync(struct mtd_info *mtd)
{
	struct block2mtd_dev *dev = mtd->priv;
	sync_blockdev(dev->bdev);
	return;
}

static void block2mtd_free_device(struct block2mtd_dev *dev)
{
	if (!dev)
		return;

	kfree(dev->mtd.name);

	if (dev->bdev) {
		invalidate_mapping_pages(dev->bdev->bd_inode->i_mapping, 0, -1);
		blkdev_put(dev->bdev, dev);
	}

	kfree(dev);
}

static struct block2mtd_dev *add_device(const char *devname, int erase_size)
{
	const blk_mode_t mode = BLK_OPEN_READ | BLK_OPEN_WRITE;
	struct block_device *bdev;
	struct block2mtd_dev *dev;
	loff_t size;
	char *name;

	if (!devname)
		return NULL;

	dev = kzalloc(sizeof(struct block2mtd_dev), GFP_KERNEL);
	if (!dev)
		return NULL;

	/* Use the GKI block-device API with the same holder for get and put. */
	bdev = blkdev_get_by_path(devname, mode, dev, NULL);
	if (IS_ERR(bdev)) {
		pr_err("cannot open %s: %pe\n", devname, bdev);
		goto err_free_block2mtd;
	}
	dev->bdev = bdev;

	if (MAJOR(bdev->bd_dev) == MTD_BLOCK_MAJOR) {
		pr_err("attempting to use an MTD device as a block device\n");
		goto err_free_block2mtd;
	}

	size = bdev_nr_bytes(bdev);
	if (!erase_size || (long)size % erase_size) {
		pr_err("erasesize must be a divisor of device size\n");
		goto err_free_block2mtd;
	}

	mutex_init(&dev->write_mutex);

	name = kasprintf(GFP_KERNEL, "block2mtd: %s", devname);
	if (!name)
		goto err_destroy_mutex;

	dev->mtd.name = name;

	dev->mtd.size = size & PAGE_MASK;
	dev->mtd.erasesize = erase_size;
	dev->mtd.writesize = 1;
	dev->mtd.writebufsize = PAGE_SIZE;
	dev->mtd.type = MTD_RAM;
	dev->mtd.flags = MTD_CAP_RAM;
	dev->mtd._erase = block2mtd_erase;
	dev->mtd._write = block2mtd_write;
	dev->mtd._sync = block2mtd_sync;
	dev->mtd._read = block2mtd_read;
	dev->mtd.priv = dev;
	dev->mtd.owner = THIS_MODULE;

	if (mtd_device_register(&dev->mtd, NULL, 0)) {
		/* Device didn't get added, so free the entry */
		goto err_destroy_mutex;
	}

	list_add(&dev->list, &blkmtd_device_list);
	pr_info("mtd%d: [%s] erase_size = %dKiB [%d]\n",
		dev->mtd.index,
		devname,
		dev->mtd.erasesize >> 10, dev->mtd.erasesize);
	return dev;

err_destroy_mutex:
	mutex_destroy(&dev->write_mutex);
err_free_block2mtd:
	block2mtd_free_device(dev);
	return NULL;
}

static void block2mtd_retry_workfn(struct work_struct *work)
{
	struct block2mtd_retry_info *info;
	struct block2mtd_dev *dev;

	(void)work;
	mutex_lock(&block2mtd_retry_lock);
	info = block2mtd_retry_info;
	if (!info || block2mtd_retry_stopping) {
		mutex_unlock(&block2mtd_retry_lock);
		return;
	}

	wait_for_device_probe();
	pr_info("i %u, devname is %s\n", info->attempt, info->devname);
	dev = add_device(info->devname, info->erase_size);
	if (dev) {
		pr_info("devname is %s, erase_size is %d, label is %zu, timeout is %d\n",
			info->devname, info->erase_size, info->boot_mode,
			BLOCK2MTD_RETRY_ATTEMPTS);
		kfree(info->devname);
		kfree(info);
		block2mtd_retry_info = NULL;
		mutex_unlock(&block2mtd_retry_lock);
		return;
	}

	if (info->attempt++ < BLOCK2MTD_RETRY_ATTEMPTS) {
		pr_info("sleep retry_count is %u\n",
			BLOCK2MTD_RETRY_ATTEMPTS - info->attempt + 1);
		queue_delayed_work(system_unbound_wq, &block2mtd_retry_work,
				   msecs_to_jiffies(BLOCK2MTD_RETRY_DELAY_MS));
	} else {
		pr_err("retry timed out for %s\n", info->devname);
		kfree(info->devname);
		kfree(info);
		block2mtd_retry_info = NULL;
	}
	mutex_unlock(&block2mtd_retry_lock);
}

static void block2mtd_schedule_retry(const char *devname, int erase_size,
				     size_t boot_mode)
{
	struct block2mtd_retry_info *info;

	info = kzalloc(sizeof(*info), GFP_KERNEL);
	if (!info)
		return;

	info->devname = kstrdup(devname, GFP_KERNEL);
	if (!info->devname) {
		kfree(info);
		return;
	}
	info->erase_size = erase_size;
	info->boot_mode = boot_mode;

	mutex_lock(&block2mtd_retry_lock);
	if (block2mtd_retry_info || block2mtd_retry_stopping) {
		mutex_unlock(&block2mtd_retry_lock);
		kfree(info->devname);
		kfree(info);
		return;
	}

	block2mtd_retry_info = info;
	pr_info("devname is %s, erase_size is %d, label is %zu, timeout is %d\n",
		info->devname, info->erase_size, info->boot_mode,
		BLOCK2MTD_RETRY_ATTEMPTS);
	queue_delayed_work(system_unbound_wq, &block2mtd_retry_work, 0);
	mutex_unlock(&block2mtd_retry_lock);
}

static void block2mtd_cancel_retry(void)
{
	mutex_lock(&block2mtd_retry_lock);
	block2mtd_retry_stopping = true;
	mutex_unlock(&block2mtd_retry_lock);

	cancel_delayed_work_sync(&block2mtd_retry_work);

	mutex_lock(&block2mtd_retry_lock);
	if (block2mtd_retry_info) {
		kfree(block2mtd_retry_info->devname);
		kfree(block2mtd_retry_info);
		block2mtd_retry_info = NULL;
	}
	mutex_unlock(&block2mtd_retry_lock);
}

/* This function works similar to reguler strtoul.  In addition, it
 * allows some suffixes for a more human-readable number format:
 * ki, Ki, kiB, KiB	- multiply result with 1024
 * Mi, MiB		- multiply result with 1024^2
 * Gi, GiB		- multiply result with 1024^3
 */
static int ustrtoul(const char *cp, char **endp, unsigned int base)
{
	unsigned long result = simple_strtoul(cp, endp, base);
	switch (**endp) {
	case 'G' :
		result *= 1024;
		fallthrough;
	case 'M':
		result *= 1024;
		fallthrough;
	case 'K':
	case 'k':
		result *= 1024;
	/* By dwmw2 editorial decree, "ki", "Mi" or "Gi" are to be used. */
		if ((*endp)[1] == 'i') {
			if ((*endp)[2] == 'B')
				(*endp) += 3;
			else
				(*endp) += 2;
		}
	}
	return result;
}

static int parse_num(size_t *num, const char *token)
{
	char *endp;
	size_t n;

	n = (size_t) ustrtoul(token, &endp, 0);
	if (*endp)
		return -EINVAL;

	*num = n;
	return 0;
}

static inline void kill_final_newline(char *str)
{
	char *newline = strrchr(str, '\n');
	if (newline && !newline[1])
		*newline = 0;
}

static int block2mtd_setup(const char *val, const struct kernel_param *kp)
{
	char buf[180];
	char *str = buf;
	char *token[BLOCK2MTD_PARAM_MAX_COUNT];
	char *name;
	size_t boot_mode = 0;
	size_t erase_size = PAGE_SIZE;
	int i, ret;

	if (strnlen(val, sizeof(buf)) >= sizeof(buf)) {
		pr_err("parameter too long\n");
		return 0;
	}

	strcpy(str, val);
	kill_final_newline(str);

	for (i = 0; i < BLOCK2MTD_PARAM_MAX_COUNT; i++)
		token[i] = strsep(&str, ",");

	if (str) {
		pr_err("too many arguments\n");
		return 0;
	}

	if (!token[0]) {
		pr_err("no argument\n");
		return 0;
	}

	name = token[0];
	if (strlen(name) + 1 > 80) {
		pr_err("device name too long\n");
		return 0;
	}

	/* Optional erase size. */
	if (token[1] && strlen(token[1])) {
		ret = parse_num(&erase_size, token[1]);
		if (ret) {
			pr_err("illegal erase size\n");
			return 0;
		}
	}

	/* The third field is the boot mode, not an MTD label. */
	if (token[2] && *token[2] && parse_num(&boot_mode, token[2])) {
		pr_err("illegal boot mode\n");
		return 0;
	}

	if (!add_device(name, erase_size))
		block2mtd_schedule_retry(name, erase_size, boot_mode);

	return 0;
}

module_param_call(block2mtd, block2mtd_setup, NULL, NULL, 0200);
MODULE_PARM_DESC(block2mtd, "Device to use. \"block2mtd=<dev>[,[<erasesize>][,<boot_mode>]]\"");

static void __exit block2mtd_exit(void)
{
	struct list_head *pos, *next;

	block2mtd_cancel_retry();

	/* Remove the MTD devices */
	list_for_each_safe(pos, next, &blkmtd_device_list) {
		struct block2mtd_dev *dev = list_entry(pos, typeof(*dev), list);
		block2mtd_sync(&dev->mtd);
		mtd_device_unregister(&dev->mtd);
		mutex_destroy(&dev->write_mutex);
		pr_info("mtd%d: [%s] removed\n",
			dev->mtd.index,
			dev->mtd.name + strlen("block2mtd: "));
		list_del(&dev->list);
		block2mtd_free_device(dev);
	}
}

module_exit(block2mtd_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Joern Engel <joern@lazybastard.org>");
MODULE_DESCRIPTION("Emulate an MTD using a block device");
