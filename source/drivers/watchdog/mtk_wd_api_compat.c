// SPDX-License-Identifier: GPL-2.0
/*
 * Minimal legacy get_wd_api() provider for MediaTek kernels that use the
 * upstream mtk_wdt driver (CONFIG_MEDIATEK_WATCHDOG) instead of the 4.14
 * drivers/watchdog/mediatek/{wdk,wdt} stack.
 *
 * Only wd_thermal_direct_mode_config() is implemented. Its register
 * sequence is copied from 4.14 OEM
 *   drivers/watchdog/mediatek/wdk/wd_api.c: thermal_direct_mode_config()
 *   drivers/watchdog/mediatek/wdt/common/wdt_v2/mtk_wdt_v2.c:
 *     mtk_wdt_request_en_set(MTK_WDT_REQ_THERMAL_MARK, ...)
 *     mtk_wdt_request_mode_set(MTK_WDT_REQ_THERMAL_MARK, ...)
 * i.e. read-modify-write of TOPRGU REQ_MODE (+0x30, key 0x33000000) and
 * REQ_IRQ_EN (+0x34, key 0x44000000), bit 18 only, followed by dsb(sy).
 *
 * This file never touches WDT_MODE / LENGTH / RESTART / SWRST / SWSYSRST,
 * so it cannot start, stop, feed or fire the watchdog timer.
 */

#define pr_fmt(fmt) "mtk_wd_api_compat: " fmt

#include <linux/errno.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/moduleparam.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <asm/barrier.h>

#include <mt-plat/mtk_wd_api.h>

/* MT6877 TOPRGU (DT: toprgu@10007000, compatible "mediatek,toprgu") */
#define WDC_TOPRGU_PHYS		0x10007000UL

/* Offsets / keys / bits: identical to 4.14 wdt_v2/mtk_wdt.h */
#define WDC_REQ_MODE		0x0030
#define WDC_REQ_IRQ_EN		0x0034
#define WDC_REQ_MODE_KEY	0x33000000U
#define WDC_REQ_IRQ_KEY		0x44000000U
#define WDC_REQ_MODE_THERMAL	(1U << 18)	/* MTK_WDT_REQ_MODE_THERMAL */
#define WDC_REQ_IRQ_THERMAL_EN	(1U << 18)	/* MTK_WDT_REQ_IRQ_THERMAL_EN */

static void __iomem *wdc_base;
static DEFINE_SPINLOCK(wdc_lock);	/* 4.14: rgu_reg_operation_spinlock */
static bool wdc_doe_blocked;		/* DT toprgu "apwdt_en" = 0 */

static bool wdc_write = IS_ENABLED(CONFIG_MTK_WD_API_COMPAT_WRITE);
module_param_named(write, wdc_write, bool, 0444);
MODULE_PARM_DESC(write, "Allow TOPRGU REQ_MODE/REQ_IRQ_EN writes (0 = dry-run)");

/* Mirrors 4.14 mtk_wdt_request_en_set(MTK_WDT_REQ_THERMAL_MARK, en) */
static int wdc_thermal_req_en_set(enum wk_req_en en)
{
	unsigned long flags;
	u32 old, tmp, now;

	spin_lock_irqsave(&wdc_lock, flags);
	old = __raw_readl(wdc_base + WDC_REQ_MODE);
	tmp = old | WDC_REQ_MODE_KEY;
	if (en == WD_REQ_EN)
		tmp |= WDC_REQ_MODE_THERMAL;
	if (en == WD_REQ_DIS)
		tmp &= ~WDC_REQ_MODE_THERMAL;
	if (wdc_write) {
		__raw_writel(tmp, wdc_base + WDC_REQ_MODE);
		mb();	/* == mt_reg_sync_writel(): dsb(sy) */
	}
	now = __raw_readl(wdc_base + WDC_REQ_MODE);
	spin_unlock_irqrestore(&wdc_lock, flags);

	pr_info("%s REQ_MODE en=%d: 0x%08x -> wr 0x%08x -> 0x%08x (THERMAL=%d)\n",
		wdc_write ? "WRITE" : "DRYRUN", en, old, tmp, now,
		!!(now & WDC_REQ_MODE_THERMAL));
	return 0;
}

/* Mirrors 4.14 mtk_wdt_request_mode_set(MTK_WDT_REQ_THERMAL_MARK, mode) */
static int wdc_thermal_req_mode_set(enum wk_req_mode mode)
{
	unsigned long flags;
	u32 old, tmp, now;

	spin_lock_irqsave(&wdc_lock, flags);
	old = __raw_readl(wdc_base + WDC_REQ_IRQ_EN);
	tmp = old | WDC_REQ_IRQ_KEY;
	if (mode == WD_REQ_IRQ_MODE)
		tmp |= WDC_REQ_IRQ_THERMAL_EN;
	if (mode == WD_REQ_RST_MODE)
		tmp &= ~WDC_REQ_IRQ_THERMAL_EN;
	if (wdc_write) {
		__raw_writel(tmp, wdc_base + WDC_REQ_IRQ_EN);
		mb();
	}
	now = __raw_readl(wdc_base + WDC_REQ_IRQ_EN);
	spin_unlock_irqrestore(&wdc_lock, flags);

	pr_info("%s REQ_IRQ_EN mode=%d: 0x%08x -> wr 0x%08x -> 0x%08x (THERMAL_IRQ=%d)\n",
		wdc_write ? "WRITE" : "DRYRUN", mode, old, tmp, now,
		!!(now & WDC_REQ_IRQ_THERMAL_EN));
	return 0;
}

/* Same control flow / return codes as 4.14 thermal_direct_mode_config() */
static int wdc_thermal_direct_mode_config(enum wk_req_en en,
					  enum wk_req_mode mode)
{
	int res = 0;

	if (!wdc_base)
		return -ENODEV;
	if (wdc_doe_blocked) {
		pr_warn_once("apwdt_en=0 in DT, refusing REQ writes\n");
		return -EPERM;
	}

	if (en == WD_REQ_EN || en == WD_REQ_DIS)
		res = wdc_thermal_req_en_set(en);
	else
		res = -2;

	if (mode == WD_REQ_IRQ_MODE || mode == WD_REQ_RST_MODE)
		res = wdc_thermal_req_mode_set(mode);
	else
		res = -3;

	return res;
}

/* ---- safe stubs: nothing in the fb8 build calls these ---- */
#define WDC_STUB(name) pr_warn_once("%s: not implemented\n", name)

static int wdc_restart(enum wd_restart_type type)
{ WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_hp_on(int cpu) { WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_hp_off(int cpu) { WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_sw_reset(int type) { WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_config(enum ext_wdt_mode mode, int timeout_val)
{ WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_disable_ext(void) { WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_disable_local(void) { WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_disable_all(void) { WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_set_mode(enum ext_wdt_mode mode)
{ WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_confirm_hwreboot(void) { WDC_STUB(__func__); return -EOPNOTSUPP; }
static void wdc_suspend_notify(void) { WDC_STUB(__func__); }
static void wdc_resume_notify(void) { WDC_STUB(__func__); }
static unsigned int wdc_get_check_bit(void) { WDC_STUB(__func__); return 0; }
static unsigned int wdc_get_kick_bit(void) { WDC_STUB(__func__); return 0; }
static int wdc_spmwdt_mode_config(enum wk_req_en en, enum wk_req_mode mode)
{ WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_thermal_mode_config(enum wk_req_en en, enum wk_req_mode mode)
{ WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_dram_reserved_mode(bool enabled)
{ WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_mcu_cache_preserve(bool enabled)
{ WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_debug_key_eint_config(enum wk_req_en en, enum wk_req_mode mode)
{ WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_debug_key_sysrst_config(enum wk_req_en en,
				       enum wk_req_mode mode)
{ WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_dfd_count_en(int value) { WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_dfd_thermal1_dis(int value)
{ WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_dfd_thermal2_dis(int value)
{ WDC_STUB(__func__); return -EOPNOTSUPP; }
static int wdc_dfd_timeout(int value) { WDC_STUB(__func__); return -EOPNOTSUPP; }

static struct wd_api wdc_api_obj = {
	.ready = 0,	/* set to 1 only after toprgu is mapped and verified */
	.wd_restart = wdc_restart,
	.wd_cpu_hot_plug_on_notify = wdc_hp_on,
	.wd_cpu_hot_plug_off_notify = wdc_hp_off,
	.wd_sw_reset = wdc_sw_reset,
	.wd_config = wdc_config,
	.wd_disable_ext = wdc_disable_ext,
	.wd_disable_local = wdc_disable_local,
	.wd_disable_all = wdc_disable_all,
	.wd_set_mode = wdc_set_mode,
	.wd_aee_confirm_hwreboot = wdc_confirm_hwreboot,
	.wd_suspend_notify = wdc_suspend_notify,
	.wd_resume_notify = wdc_resume_notify,
	.wd_get_check_bit = wdc_get_check_bit,
	.wd_get_kick_bit = wdc_get_kick_bit,
	.wd_spmwdt_mode_config = wdc_spmwdt_mode_config,
	.wd_thermal_mode_config = wdc_thermal_mode_config,
	.wd_dram_reserved_mode = wdc_dram_reserved_mode,
	.wd_mcu_cache_preserve = wdc_mcu_cache_preserve,
	.wd_thermal_direct_mode_config = wdc_thermal_direct_mode_config,
	.wd_debug_key_eint_config = wdc_debug_key_eint_config,
	.wd_debug_key_sysrst_config = wdc_debug_key_sysrst_config,
	.wd_dfd_count_en = wdc_dfd_count_en,
	.wd_dfd_thermal1_dis = wdc_dfd_thermal1_dis,
	.wd_dfd_thermal2_dis = wdc_dfd_thermal2_dis,
	.wd_dfd_timeout = wdc_dfd_timeout,
};

/* Strong definition; overrides the __weak stubs in thermal/mt6877/src/. */
int get_wd_api(struct wd_api **obj)
{
	if (!obj)
		return -1;
	*obj = &wdc_api_obj;
	if (!READ_ONCE(wdc_api_obj.ready))
		return -2;
	return 0;
}

static int __init mtk_wd_api_compat_init(void)
{
	struct device_node *np;
	struct resource res = { 0 };
	void __iomem *base;
	u32 doe = 1, rm, ri;

	np = of_find_compatible_node(NULL, NULL, "mediatek,toprgu");
	if (!np) {
		pr_err("FAIL no mediatek,toprgu node; get_wd_api stays unavailable\n");
		return 0;
	}
	if (of_address_to_resource(np, 0, &res) ||
	    res.start != WDC_TOPRGU_PHYS || resource_size(&res) < 0x100) {
		pr_err("FAIL unexpected toprgu reg %pR; refusing\n", &res);
		of_node_put(np);
		return 0;
	}
	if (!of_property_read_u32(np, "apwdt_en", &doe) && doe == 0)
		wdc_doe_blocked = true;

	base = of_iomap(np, 0);	/* no request_mem_region: mtk_wdt owns it */
	of_node_put(np);
	if (!base) {
		pr_err("FAIL of_iomap toprgu\n");
		return 0;
	}

	rm = __raw_readl(base + WDC_REQ_MODE);
	ri = __raw_readl(base + WDC_REQ_IRQ_EN);
	wdc_base = base;
	smp_wmb();
	WRITE_ONCE(wdc_api_obj.ready, 1);

	pr_info("ready base=%pa write=%d doe_blocked=%d boot REQ_MODE=0x%08x REQ_IRQ_EN=0x%08x thermal_direct=%s\n",
		&res.start, wdc_write, wdc_doe_blocked, rm, ri,
		!(rm & WDC_REQ_MODE_THERMAL) ? "disabled" :
		(ri & WDC_REQ_IRQ_THERMAL_EN) ? "enabled-IRQ-mode" :
						"enabled-RESET-mode");
	return 0;
}
arch_initcall(mtk_wd_api_compat_init);
