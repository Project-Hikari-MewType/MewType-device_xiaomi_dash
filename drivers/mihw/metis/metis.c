// SPDX-License-Identifier: GPL-2.0
/*
 * Placeholder for the Xiaomi metis module.
 *
 * The 6.12 vendor tree ships only a dangling symlink to
 * vendor/xiaomi/proprietary/mihw; the stock 6.6 metis.ko is binary-only.
 * This stub unblocks the Bazel graph until the stock module has been
 * reverse engineered and reimplemented (tracked in /tmp/k612_state.md).
 *
 * Exports oem_should_update_freq so cpufreq_sugov_ext (and other modules)
 * can resolve the symbol at modpost time.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/cpufreq.h>

static int __init metis_init(void)
{
	pr_info("metis: placeholder module\n");
	return 0;
}

static void __exit metis_exit(void)
{
}

bool oem_should_update_freq(struct cpufreq_policy *policy)
{
	return false;
}
EXPORT_SYMBOL_GPL(oem_should_update_freq);

module_init(metis_init);
module_exit(metis_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Xiaomi metis placeholder");
