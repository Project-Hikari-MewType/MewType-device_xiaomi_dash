// SPDX-License-Identifier: GPL-2.0
/*
 * Placeholder for the Xiaomi mi_sched module.
 *
 * See metis/metis.c: binary-only on stock, pending reverse engineering.
 */

#include <linux/module.h>
#include <linux/kernel.h>

static int __init mi_sched_init(void)
{
	pr_info("mi_sched: placeholder module\n");
	return 0;
}

static void __exit mi_sched_exit(void)
{
}

module_init(mi_sched_init);
module_exit(mi_sched_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Xiaomi mi_sched placeholder");
