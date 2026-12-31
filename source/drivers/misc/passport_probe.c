// SPDX-License-Identifier: GPL-2.0
/*
 * Passport-M1 4.19 bring-up diagnostic: make the reset time say how far the
 * kernel got, measured on the host from USB preloader enumeration
 * timestamps (~1 ms precision).  No log needs to survive the reset and the
 * display is not needed.
 *
 * All times are kernel-relative: t = 0 at passport_probe_early() (right
 * after setup_arch), read from the arch counter.  Every reset is done by the
 * toprgu hardware watchdog itself (the mechanism that already resets this
 * kernel), so nothing depends on a working restart handler.
 *
 * Channel 1, stages: at stage k (0..17, see init/main.c hooks) the WDT is
 * (re)armed, forced enabled in plain reset mode, to fire at
 * T = 3 s + 1.5 s * k (3..28.5 s), so the reset time names the last stage
 * reached (kept clear of LK's own 30 s WDT).  Needs C calibrated (+/-0.6 s).
 * Channel 2, panic: reset at T = 40 s + 0.25 s * (idx + 1).
 * Channel 3, hang:  if initcalls are unfinished at jiffies 15 s, reset at
 *                   T = 310 s + 0.25 s * (idx + 1).
 * idx = entry index in __initcall_start[] being run (-1 before the first).
 * Host cycle = C + T, C = USB enumeration -> t = 0 (calibrate on 4.14).
 *
 * Diagnostic only; default n.
 */
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/nmi.h>
#include <linux/timer.h>
#include <linux/jiffies.h>
#include <linux/atomic.h>
#include <linux/cpumask.h>
#include <linux/passport_probe.h>
#include <asm/fixmap.h>
#include <asm/sysreg.h>

#define PP_TOPRGU_BASE	0x10007000
#define PP_WDT_MODE	0x00
#define PP_WDT_LENGTH	0x04
#define PP_WDT_RST	0x08
#define PP_MODE_EN	BIT(0)
#define PP_MODE_IRQ	BIT(3)
#define PP_MODE_DUAL	BIT(6)
#define PP_MODE_KEY	0x22000000
#define PP_LENGTH_KEY	0x8
#define PP_RST_RELOAD	0x1971
#define PP_HANG_S	15

int passport_probe_idx = -1;
void *passport_probe_fn;
int passport_probe_stage_nr = -1;
static void __iomem *pp_rgu;
static u64 pp_t0, pp_freq;
static atomic_t pp_fired = ATOMIC_INIT(0);
static struct timer_list pp_timer, pp_timer2;

static u64 pp_now_ms(void)
{
	u64 c = read_sysreg(cntvct_el0);

	return (c - pp_t0) * 1000 / pp_freq;
}

/* arm the WDT so it resets at kernel time T (ms); 1..31 s from now */
static void pp_wdt_fire_at(u64 t_ms)
{
	s64 l = (s64)t_ms - (s64)pp_now_ms();
	u32 n, mode;

	if (l < 1000)
		l = 1000;
	if (l > 31000)
		l = 31000;
	n = (u32)(l * 64 / 1000);		/* 1/64 s units, 11 bits */
	writel((n << 5) | PP_LENGTH_KEY, pp_rgu + PP_WDT_LENGTH);
	mode = readl(pp_rgu + PP_WDT_MODE);
	mode &= ~(PP_MODE_IRQ | PP_MODE_DUAL);	/* plain reset on timeout */
	mode |= PP_MODE_EN;
	writel(mode | PP_MODE_KEY, pp_rgu + PP_WDT_MODE);
	writel(PP_RST_RELOAD, pp_rgu + PP_WDT_RST);
}

/* never returns: WDT resets the SoC at kernel time T (ms) */
static void __noreturn pp_reset_at(u64 t_ms)
{
	for (;;) {
		u64 now = pp_now_ms();

		if (t_ms <= now + 30000) {
			pp_wdt_fire_at(t_ms);
			break;
		}
		pp_wdt_fire_at(now + 31000);	/* keep alive */
		touch_nmi_watchdog();
		mdelay(1000);
	}
	for (;;) {
		touch_nmi_watchdog();
		cpu_relax();
	}
}

void passport_probe_stage(int k)
{
	if (!pp_rgu)
		return;
	WRITE_ONCE(passport_probe_stage_nr, k);
	pp_wdt_fire_at(3000 + 1500 * (u64)k);
}

void __init passport_probe_early(void)
{
	__set_fixmap(FIX_EARLYCON_MEM_BASE, PP_TOPRGU_BASE, FIXMAP_PAGE_IO);
	pp_rgu = (void __iomem *)fix_to_virt(FIX_EARLYCON_MEM_BASE);
	pp_freq = read_sysreg(cntfrq_el0);
	pp_t0 = read_sysreg(cntvct_el0);
	passport_probe_stage(0);
}

extern initcall_entry_t __initcall_start[], __initcall_end[];

static void pp_hang_check(struct timer_list *t)
{
	int idx = READ_ONCE(passport_probe_idx);
	int total = __initcall_end - __initcall_start;
	u64 target = 310000 + 250 * (u64)(idx + 1);

	if (idx >= total)
		return;		/* initcalls finished: not a hang */
	if (atomic_xchg(&pp_fired, 1))
		return;
	local_irq_disable();
	pr_emerg("PASSPORT_PROBE hang stage=%d idx=%d fn=%ps reset at %llu ms\n",
		 READ_ONCE(passport_probe_stage_nr), idx,
		 READ_ONCE(passport_probe_fn), target);
	pp_reset_at(target);
}

static int __init pp_init(void)
{
	timer_setup(&pp_timer, pp_hang_check, 0);
	pp_timer.expires = INITIAL_JIFFIES + PP_HANG_S * HZ;
	add_timer(&pp_timer);
	pr_info("passport_probe: armed, rgu %p freq %llu\n", pp_rgu, pp_freq);
	return 0;
}
early_initcall(pp_init);

/* secondary CPUs are up by now: a second timer on the last online CPU
 * still fires if CPU0 hangs with interrupts disabled */
static int __init pp_init2(void)
{
	unsigned int cpu, last = 0;

	for_each_online_cpu(cpu)
		last = cpu;
	timer_setup(&pp_timer2, pp_hang_check, TIMER_PINNED);
	pp_timer2.expires = INITIAL_JIFFIES + PP_HANG_S * HZ;
	add_timer_on(&pp_timer2, last);
	pr_info("passport_probe: hang timer 2 on cpu%u\n", last);
	return 0;
}
core_initcall(pp_init2);

void passport_probe_panic(void)
{
	int idx = READ_ONCE(passport_probe_idx);
	u64 target = 40000 + 250 * (u64)(idx + 1);

	if (!pp_rgu || atomic_xchg(&pp_fired, 1))
		return;
	pr_emerg("PASSPORT_PROBE panic stage=%d idx=%d fn=%ps reset at %llu ms\n",
		 READ_ONCE(passport_probe_stage_nr), idx,
		 READ_ONCE(passport_probe_fn), target);
	pp_reset_at(target);
}
