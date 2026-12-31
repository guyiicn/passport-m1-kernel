/* SPDX-License-Identifier: GPL-2.0 */
/* Passport-M1 4.19 bring-up diagnostic: encode boot progress in the reset
 * time.  See drivers/misc/passport_probe.c. */
#ifndef _LINUX_PASSPORT_PROBE_H
#define _LINUX_PASSPORT_PROBE_H

#include <linux/compiler.h>

#ifdef CONFIG_PASSPORT_PANIC_PROBE
extern int passport_probe_idx;
extern void *passport_probe_fn;
static inline void passport_probe_mark(int idx, void *fn)
{
	WRITE_ONCE(passport_probe_fn, fn);
	WRITE_ONCE(passport_probe_idx, idx);
}
void passport_probe_early(void);
void passport_probe_stage(int k);
void passport_probe_panic(void);
#else
static inline void passport_probe_mark(int idx, void *fn) { }
static inline void passport_probe_early(void) { }
static inline void passport_probe_stage(int k) { }
static inline void passport_probe_panic(void) { }
#endif

#endif
