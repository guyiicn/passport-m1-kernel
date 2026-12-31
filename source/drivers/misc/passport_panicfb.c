// SPDX-License-Identifier: GPL-2.0
/*
 * Passport-M1 4.19 bring-up diagnostic: draw the kernel log tail into the
 * framebuffer LK left on screen when the kernel oopses/panics.
 *
 * Rationale: the 4.19 crash reset does not use DDR reserve mode, so pstore
 * contents are lost; but the LK logo stays visible during panic=30, so the
 * display keeps scanning out LK's buffer.  Writing there survives no reboot,
 * it only needs to be photographed.
 *
 * Framebuffer facts come from /chosen "atag,videolfb" (written by LK).
 * Geometry is the Passport panel: 1440 x 1441, 32 bpp, stride 5760,
 * 3 pages of ALIGN(1441, 32) = 1472 lines inside vram.  All pages are
 * drawn because which page LK scans out is not known.
 *
 * Diagnostic only; default n.
 */
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/kmsg_dump.h>
#include <linux/font.h>
#include <linux/of.h>
#include <linux/string.h>
#include <linux/passport_probe.h>
#include <asm/cacheflush.h>

#define PFB_W		1440
#define PFB_H		1441
#define PFB_STRIDE	(PFB_W * 4)
#define PFB_PAGE_LINES	1472
#define PFB_PAGES	3
#define PFB_SCALE	2
#define PFB_FG		0xffffffffu
#define PFB_BG		0x00000000u
#define PFB_MARK	0xffff0000u	/* banner bar, visible in any 32bpp order */

struct pfb_tag {		/* matches struct tag_videolfb */
	u64 fb_base;
	u32 islcmfound;
	u32 fps;
	u32 vram;
	char lcmname[1];
};

static u8 *pfb_va;
static size_t pfb_size;
static phys_addr_t pfb_pa;
static const struct font_desc *pfb_font;
static char pfb_log[64 * 1024];
static char pfb_lines[256][PFB_W / (8 * PFB_SCALE) + 1];

static int pfb_cols(void) { return PFB_W / (pfb_font->width * PFB_SCALE); }
static int pfb_rows(void) { return PFB_H / (pfb_font->height * PFB_SCALE); }

static void pfb_put_px(int x, int y, u32 c)
{
	int p;

	for (p = 0; p < PFB_PAGES; p++) {
		size_t off = ((size_t)p * PFB_PAGE_LINES + y) * PFB_STRIDE + x * 4;

		if (off + 4 <= pfb_size)
			*(u32 *)(pfb_va + off) = c;
	}
}

static void pfb_fill(int x0, int y0, int w, int h, u32 c)
{
	int x, y;

	for (y = y0; y < y0 + h && y < PFB_H; y++)
		for (x = x0; x < x0 + w && x < PFB_W; x++)
			pfb_put_px(x, y, c);
}

static void pfb_glyph(int col, int row, unsigned char ch)
{
	int fw = pfb_font->width, fh = pfb_font->height;
	const u8 *g = (const u8 *)pfb_font->data + ch * fh;	/* width 8 */
	int gx, gy, sx, sy;
	int x0 = col * fw * PFB_SCALE, y0 = row * fh * PFB_SCALE;

	for (gy = 0; gy < fh; gy++)
		for (gx = 0; gx < fw; gx++) {
			u32 c = (g[gy] & (0x80 >> gx)) ? PFB_FG : PFB_BG;

			for (sy = 0; sy < PFB_SCALE; sy++)
				for (sx = 0; sx < PFB_SCALE; sx++)
					pfb_put_px(x0 + gx * PFB_SCALE + sx,
						   y0 + gy * PFB_SCALE + sy, c);
		}
}

static void pfb_text(int row, const char *s)
{
	int col;

	for (col = 0; col < pfb_cols(); col++) {
		unsigned char ch = *s ? (unsigned char)*s++ : ' ';

		pfb_glyph(col, row, (ch < 0x20 || ch > 0x7e) ? ' ' : ch);
	}
}

static void pfb_flush(void)
{
	__flush_dcache_area(pfb_va, pfb_size);
}

/* drop the "[    3.123456] " timestamp?  no: timing matters, keep it. */
static bool pfb_skip(const char *l)
{
	const char *m = strchr(l, ']');

	m = m ? m + 1 : l;
	while (*m == ' ')
		m++;
	/* arm64 __show_regs "x29: ... x28: ..." lines, keep pc/lr/sp */
	if (m[0] == 'x' && m[1] >= '0' && m[1] <= '9')
		return true;
	return false;
}

static bool pfb_is_oops_start(const char *l)
{
	return strstr(l, "Unable to handle") || strstr(l, "Internal error") ||
	       strstr(l, "BUG:") || strstr(l, "kernel BUG") ||
	       strstr(l, "Bad mode") || strstr(l, "SError");
}

static void pfb_dump(struct kmsg_dumper *d, enum kmsg_dump_reason reason)
{
	size_t len = 0;
	char *p, *start, *nl;
	int n = 0, rows, cols, i, first;
	bool found = false;

	if (!pfb_va)
		return;
	if (!kmsg_dump_get_buffer(d, false, pfb_log, sizeof(pfb_log) - 1, &len))
		return;
	pfb_log[len] = 0;

	/* start a few lines before the first oops marker in the tail */
	start = pfb_log;
	for (p = pfb_log; *p; p = nl + 1) {
		bool hit;

		nl = strchrnul(p, '\n');
		/* match within this line only */
		{
			char save = *nl;

			*nl = 0;
			hit = !found && pfb_is_oops_start(p);
			*nl = save;
		}
		if (hit) {
			char *q = p;
			int back = 6;

			found = true;

			while (q > pfb_log && back--) {
				q--;
				while (q > pfb_log && q[-1] != '\n')
					q--;
			}
			start = q;
		}
		if (!*nl)
			break;
	}

	rows = pfb_rows();
	cols = pfb_cols();
	/* wrap into a ring of display lines; row 0 is the header */
	for (p = start; *p; p = nl + 1) {
		size_t ll;

		nl = strchrnul(p, '\n');
		ll = nl - p;
		{
			char save = *nl;
			bool skip;

			*nl = 0;
			skip = pfb_skip(p);
			*nl = save;
			if (skip)
				ll = 0;
		}
		if (ll) {
			size_t o;

			for (o = 0; o < ll; o += cols) {
				size_t c = min_t(size_t, cols, ll - o);
				char *dst = pfb_lines[n % ARRAY_SIZE(pfb_lines)];

				memcpy(dst, p + o, c);
				dst[c] = 0;
				n++;
			}
		}
		if (!*nl)
			break;
	}

	pfb_fill(0, 0, PFB_W, PFB_H, PFB_BG);
	{
		char hdr[96];

#ifdef CONFIG_PASSPORT_PANIC_PROBE
		snprintf(hdr, sizeof(hdr), "PANICFB r=%d oops=%d idx=%d %ps",
			 reason, found, READ_ONCE(passport_probe_idx),
			 READ_ONCE(passport_probe_fn));
#else
		snprintf(hdr, sizeof(hdr), "PANICFB 4.19 reason=%d lines=%d oops=%d",
			 reason, n, found);
#endif
		pfb_text(0, hdr);
	}
	/* if it does not fit, keep the head (oops + call trace) */
	first = 0;
	if (n > rows - 1 && !found)
		first = n - (rows - 1);		/* no marker: show the tail */
	if (n > (int)ARRAY_SIZE(pfb_lines))
		first = max(first, n - (int)ARRAY_SIZE(pfb_lines));
	for (i = 0; i < rows - 1 && first + i < n; i++)
		pfb_text(1 + i, pfb_lines[(first + i) % ARRAY_SIZE(pfb_lines)]);
	pfb_flush();
}

static struct kmsg_dumper pfb_dumper = {
	.dump = pfb_dump,
	.max_reason = KMSG_DUMP_OOPS,
};

static int __init pfb_init(void)
{
	struct device_node *chosen = of_find_node_by_path("/chosen");
	const struct pfb_tag *tag;
	int sz = 0;

	if (!chosen)
		return 0;
	tag = of_get_property(chosen, "atag,videolfb", &sz);
	if (!tag || sz < (int)offsetof(struct pfb_tag, lcmname)) {
		pr_err("panicfb: no atag,videolfb\n");
		return 0;
	}
	pfb_font = &font_vga_8x16;
	pfb_pa = tag->fb_base;
	pfb_size = min_t(size_t, tag->vram, (size_t)PFB_PAGES * PFB_PAGE_LINES * PFB_STRIDE);
	pfb_va = memremap(pfb_pa, pfb_size, MEMREMAP_WB);
	if (!pfb_va) {
		pr_err("panicfb: memremap %pa failed\n", &pfb_pa);
		return 0;
	}
	/* armed: whole screen white (all pages) + bar/text at the bottom,
	 * so any visible effect of drawing is unmistakable */
	pfb_fill(0, 0, PFB_W, PFB_H, PFB_FG);
	pfb_fill(0, PFB_H - 2 * 16 * PFB_SCALE, PFB_W, 4, PFB_MARK);
	pfb_text(pfb_rows() - 1, "panicfb armed (4.19)");
	pfb_flush();
	kmsg_dump_register(&pfb_dumper);
	pr_info("panicfb: fb %pa size %zx lcm %s\n", &pfb_pa, pfb_size,
		tag->lcmname);
	return 0;
}
early_initcall(pfb_init);
