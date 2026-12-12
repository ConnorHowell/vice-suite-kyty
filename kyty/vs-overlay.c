/* vs-overlay: shows Vice Suite's menu over a game running on KytyPS5-Native under gamescope.
 *
 *   vs-overlay SHM_FILE [OUTPUT_WIDTH OUTPUT_HEIGHT] [--pid EMULATOR_PID]
 *   vs-overlay --test [OUTPUT_WIDTH OUTPUT_HEIGHT]       (a test card for ten seconds, no menu needed)
 *
 * The X server is the first of VICE_SUITE_OVERLAY_DISPLAY, KYTYPS5_ROOT_DISPLAY (gamescope's root server, where
 * the KytyPS5-Native runner puts it) and DISPLAY. Without a size it takes the connected screen's mode under
 * gamescope and the X screen's size elsewhere. With --pid it leaves, and removes SHM_FILE, when that process ends.
 *
 * On a PS5 the menu draws straight into the game's display buffers. KytyPS5-Native's GPU path never shows what
 * the CPU writes there, so the emulator build of the menu (VS_KYTY) draws into a buffer of its own instead: a shared
 * memory file with the layout of a PS5 display buffer (3840x2160, 128x128-pixel tiles, RGBA8, premultiplied alpha,
 * zero where nothing is drawn), behind a small header that says which elements are on screen. This program maps that
 * file, scales the elements to the screen and puts them in an X11 window that gamescope composites over the game
 * (GAMESCOPE_EXTERNAL_OVERLAY, as MangoHud's mangoapp does). The window is mapped only while something is showing.
 *
 * Part of a port of Vice Suite by voidgrain (https://github.com/voidgrain/vice-suite), which builds on basic-menu-src
 * by XeMo (https://github.com/insertwhatever/basic-menu-src). CC BY-NC-SA 4.0 like Vice Suite: credit both,
 * non-commercial, share alike.
 *
 * Build: gcc -O2 -Wall -o vs-overlay vs-overlay.c -lX11 -lXfixes
 */
#define _GNU_SOURCE
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/shape.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define FB_W 3840u
#define FB_H 2160u
#define FB_BYTES 0x1FE0000u
#define HDR_BYTES 0x4000u
#define TILE_BYTES 0x10000u /* one 128x128 tile is 64 KB in a row */
#define TILES_X 30u
#define N_TILES (FB_BYTES / TILE_BYTES)
#define TILES_Y (N_TILES / TILES_X)
#define SHM_MAGIC 0x31594C52564F5356ull /* "VSOVRLY1" */
#define N_ELEM 4

/* Keep in step with KytyOverlayShm in vice-suite/src/overlay/Overlay.cpp */
struct shm_header {
	uint64_t magic;
	uint32_t version;
	volatile uint32_t seq;      /* goes up with every change; from version 2 on it is odd while the menu draws */
	volatile uint32_t live;     /* bit i: element i is on screen */
	uint32_t width, height, fb_offset;
	struct { uint32_t x, y, w, h; } rect[N_ELEM]; /* where element i can draw, shadow included */
	volatile uint64_t beat_ms;  /* the menu's clock, written at every poll */
};

static volatile sig_atomic_t g_stop;
static void on_signal(int s) { (void)s; g_stop = 1; }

static uint32_t g_tx_block[FB_W], g_tx_o[FB_W], g_ty_block[FB_H], g_ty_o[FB_H];

/* Offset of pixel (x, y) in a tiled buffer = ((ty_block + tx_block) << 16) | (tx_o ^ ty_o): the x and y bits of
 * Vice Suite's TiledOffset() never overlap except where it XORs them. */
static void build_tile_tables(void)
{
	for (uint32_t x = 0; x < FB_W; x++) {
		g_tx_block[x] = x >> 7;
		g_tx_o[x] = ((x & 3) << 2) | (((x >> 2) & 1) << 7) | (((x >> 3) & 1) << 8) | (((x >> 4) & 1) << 9) |
			(((x >> 6) & 1) << 10) | (((x >> 5) & 1) << 11) | (((x >> 4) & 1) << 13) | (((x >> 6) & 1) << 15);
	}
	for (uint32_t y = 0; y < FB_H; y++) {
		g_ty_block[y] = (y >> 7) * 30u;
		g_ty_o[y] = ((y & 7) << 4) | (((y >> 3) & 1) << 8) | (((y >> 4) & 1) << 9) | (((y >> 5) & 1) << 10) |
			(((y >> 6) & 1) << 11) | (((y >> 3) & 1) << 12) | (((y >> 6) & 1) << 14);
	}
}

static inline uint32_t fb_px(const uint8_t *fb, uint32_t x, uint32_t y)
{
	uint32_t off = ((g_ty_block[y] + g_tx_block[x]) << 16) | (g_tx_o[x] ^ g_ty_o[y]);
	uint32_t v;
	memcpy(&v, fb + off, 4);
	return v;
}

/* A box filter tap list for one output coordinate: up to 4 source pixels, weights adding up to 256. */
struct taps { uint16_t n, src[4], w[4]; };

static void build_taps(struct taps *t, uint32_t out_n, uint32_t src_n)
{
	for (uint32_t o = 0; o < out_n; o++) {
		/* the source span [a, b) in 1/1024ths of a source pixel */
		uint64_t a = (uint64_t)o * src_n * 1024u / out_n, b = (uint64_t)(o + 1) * src_n * 1024u / out_n;
		uint32_t first = (uint32_t)(a >> 10), n = 0, sum = 0;
		for (uint32_t s = first; s < src_n && ((uint64_t)s << 10) < b && n < 4; s++) {
			uint64_t lo = (uint64_t)s << 10, hi = lo + 1024u;
			uint64_t cover = (hi < b ? hi : b) - (lo > a ? lo : a);
			uint32_t w = (uint32_t)(cover * 256u / (b - a));
			t[o].src[n] = (uint16_t)s;
			t[o].w[n] = (uint16_t)w;
			sum += w;
			n++;
		}
		if (n == 0) { t[o].src[0] = (uint16_t)(first < src_n ? first : src_n - 1); t[o].w[0] = 0; n = 1; }
		t[o].w[0] = (uint16_t)(t[o].w[0] + 256u - sum); /* rounding goes to the first tap */
		t[o].n = (uint16_t)n;
	}
}

/* Scales the rectangle [x0, x1) x [y0, y1) of the screen from the tiled picture fb into argb (out_w pixels a row). */
static void scale_rect(uint32_t *argb, uint32_t out_w, const uint8_t *fb, const struct taps *tx, const struct taps *ty,
	uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1)
{
	for (uint32_t y = y0; y < y1; y++) {
		const struct taps *vy = &ty[y];
		for (uint32_t x = x0; x < x1; x++) {
			const struct taps *vx = &tx[x];
			uint32_t r = 0, g = 0, b = 0, a = 0;
			for (uint32_t j = 0; j < vy->n; j++) {
				for (uint32_t i = 0; i < vx->n; i++) {
					uint32_t p = fb_px(fb, vx->src[i], vy->src[j]), w = (uint32_t)vx->w[i] * vy->w[j];
					r += (p & 0xFF) * w;
					g += ((p >> 8) & 0xFF) * w;
					b += ((p >> 16) & 0xFF) * w;
					a += (p >> 24) * w;
				}
			}
			/* RGBA in the buffer, ARGB32 (premultiplied) for X */
			argb[y * out_w + x] = ((a >> 16) << 24) | ((r >> 16) << 16) | ((g >> 16) << 8) | (b >> 16);
		}
	}
}

static uint64_t now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* The mode of the first connected screen, as the kernel lists it ("2560x1440"): what gamescope outputs. */
static int drm_mode(uint32_t *w, uint32_t *h)
{
	glob_t g;
	int found = 0;
	if (glob("/sys/class/drm/card*-*/status", 0, NULL, &g) != 0) return 0;
	for (size_t i = 0; i < g.gl_pathc && !found; i++) {
		char line[64] = "", path[512];
		FILE *f = fopen(g.gl_pathv[i], "r");
		if (!f) continue;
		if (!fgets(line, sizeof(line), f)) line[0] = 0;
		fclose(f);
		if (strncmp(line, "connected", 9) != 0) continue;
		snprintf(path, sizeof(path), "%.*s/modes", (int)(strlen(g.gl_pathv[i]) - strlen("/status")), g.gl_pathv[i]);
		f = fopen(path, "r");
		if (!f) continue;
		unsigned mw = 0, mh = 0;
		if (fgets(line, sizeof(line), f) && sscanf(line, "%ux%u", &mw, &mh) == 2 && mw && mh) { *w = mw; *h = mh; found = 1; }
		fclose(f);
	}
	globfree(&g);
	return found;
}

int main(int argc, char **argv)
{
	int test = argc > 1 && strcmp(argv[1], "--test") == 0;
	long follow_pid = 0;
	uint32_t arg_w = 0, arg_h = 0;
	for (int i = 2; i < argc; i++) {
		if (strcmp(argv[i], "--pid") == 0 && i + 1 < argc) follow_pid = atol(argv[++i]);
		else if (i + 1 < argc && atoi(argv[i]) > 0 && atoi(argv[i + 1]) > 0) { arg_w = (uint32_t)atoi(argv[i]); arg_h = (uint32_t)atoi(argv[i + 1]); i++; }
		else { argc = 1; break; }
	}
	if (argc < 2) {
		fprintf(stderr, "usage: vs-overlay SHM_FILE [WIDTH HEIGHT] [--pid PID] | --test [WIDTH HEIGHT]\n");
		return 2;
	}
	const char *dpy = getenv("VICE_SUITE_OVERLAY_DISPLAY");
	if (!dpy || !*dpy) dpy = getenv("KYTYPS5_ROOT_DISPLAY");
	if (!dpy || !*dpy) dpy = getenv("DISPLAY");
	Display *d = XOpenDisplay(dpy);
	if (!d) { fprintf(stderr, "vs-overlay: cannot open display %s\n", dpy ? dpy : "(unset)"); return 1; }
	int scr = DefaultScreen(d);
	uint32_t out_w = arg_w, out_h = arg_h;
	if (!out_w) {
		/* gamescope's root server is not the size of the screen; an atom of its own says it is gamescope */
		int gamescope = XInternAtom(d, "GAMESCOPECTRL_BASELAYER_APPID", True) != None ||
			XInternAtom(d, "GAMESCOPE_FOCUSED_APP", True) != None;
		if (!gamescope || !drm_mode(&out_w, &out_h)) {
			out_w = (uint32_t)DisplayWidth(d, scr);
			out_h = (uint32_t)DisplayHeight(d, scr);
		}
	}
	if (out_w < 320 || out_h < 180 || out_w > FB_W || out_h > FB_H) { fprintf(stderr, "vs-overlay: bad size %ux%u\n", out_w, out_h); return 1; }

	XVisualInfo vi;
	if (!XMatchVisualInfo(d, scr, 32, TrueColor, &vi)) { fprintf(stderr, "vs-overlay: no 32-bit visual\n"); return 1; }
	XSetWindowAttributes at;
	memset(&at, 0, sizeof(at));
	at.colormap = XCreateColormap(d, RootWindow(d, scr), vi.visual, AllocNone);
	at.override_redirect = True;
	Window win = XCreateWindow(d, RootWindow(d, scr), 0, 0, out_w, out_h, 0, 32, InputOutput, vi.visual,
		CWColormap | CWBorderPixel | CWBackPixel | CWOverrideRedirect, &at);
	XStoreName(d, win, "vs-overlay");
	unsigned long one = 1;
	XChangeProperty(d, win, XInternAtom(d, "GAMESCOPE_EXTERNAL_OVERLAY", False), XA_CARDINAL, 32, PropModeReplace,
		(unsigned char *)&one, 1);
	/* clicks and keys go through to the game */
	XserverRegion none = XFixesCreateRegion(d, NULL, 0);
	XFixesSetWindowShapeRegion(d, win, ShapeInput, 0, 0, none);
	XFixesDestroyRegion(d, none);
	GC gc = XCreateGC(d, win, 0, NULL);

	uint32_t *argb = calloc((size_t)out_w * out_h, 4);
	XImage *img = XCreateImage(d, vi.visual, 32, ZPixmap, 0, (char *)argb, out_w, out_h, 32, (int)(out_w * 4));
	if (!argb || !img) { fprintf(stderr, "vs-overlay: no memory\n"); return 1; }

	signal(SIGTERM, on_signal);
	signal(SIGINT, on_signal);

	if (test) {
		/* a translucent card with an opaque bar, top right, like the menu's place */
		uint32_t x0 = out_w * 3 / 4 - 20, y0 = out_h / 5, w = out_w / 4, h = out_h / 2;
		for (uint32_t y = y0; y < y0 + h; y++)
			for (uint32_t x = x0; x < x0 + w; x++)
				argb[y * out_w + x] = (y - y0 < h / 8) ? 0xFFFF2D95u : 0xC0180C30u; /* premultiplied */
		XMapRaised(d, win);
		XPutImage(d, win, gc, img, 0, 0, 0, 0, out_w, out_h);
		XFlush(d);
		printf("vs-overlay: test card %ux%u at %u,%u on a %ux%u window\n", w, h, x0, y0, out_w, out_h);
		fflush(stdout);
		for (int i = 0; i < 100 && !g_stop; i++) usleep(100000);
		return 0;
	}

	int fd = -1;
	for (int i = 0; i < 200 && fd < 0 && !g_stop; i++) {
		fd = open(argv[1], O_RDONLY | O_CLOEXEC);
		struct stat st;
		if (fd >= 0 && (fstat(fd, &st) != 0 || (uint64_t)st.st_size < HDR_BYTES + FB_BYTES)) { close(fd); fd = -1; }
		if (fd < 0) usleep(100000);
	}
	if (fd < 0) { fprintf(stderr, "vs-overlay: no %s\n", argv[1]); return 1; }
	const uint8_t *map = mmap(NULL, HDR_BYTES + FB_BYTES, PROT_READ, MAP_SHARED, fd, 0);
	if (map == MAP_FAILED) { perror("vs-overlay: mmap"); return 1; }
	const struct shm_header *h = (const struct shm_header *)map;
	for (int i = 0; i < 200 && h->magic != SHM_MAGIC && !g_stop; i++) usleep(100000);
	if (h->magic != SHM_MAGIC || h->width != FB_W || h->height != FB_H || h->fb_offset != HDR_BYTES) {
		fprintf(stderr, "vs-overlay: %s is not a Vice Suite overlay buffer\n", argv[1]);
		return 1;
	}
	const uint8_t *fb = map + HDR_BYTES;
	/* The menu redraws a card in place, so the picture is never scaled straight from its buffer: the tiles are
	 * copied first, quickly and only while the menu is not drawing. Pages nothing is drawn on cost no memory. */
	uint8_t *snap = mmap(NULL, FB_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (snap == MAP_FAILED) { perror("vs-overlay: mmap"); return 1; }

	build_tile_tables();
	struct taps *tx = calloc(out_w, sizeof(*tx)), *ty = calloc(out_h, sizeof(*ty));
	build_taps(tx, out_w, FB_W);
	build_taps(ty, out_h, FB_H);

	/* each element's rectangle on the screen: every output pixel that takes anything from its source rectangle */
	struct { uint32_t x0, y0, x1, y1; } orect[N_ELEM];
	for (int e = 0; e < N_ELEM; e++) {
		uint32_t sx0 = h->rect[e].x, sy0 = h->rect[e].y, sx1 = sx0 + h->rect[e].w, sy1 = sy0 + h->rect[e].h;
		if (sx1 > FB_W) sx1 = FB_W;
		if (sy1 > FB_H) sy1 = FB_H;
		orect[e].x0 = (uint32_t)((uint64_t)sx0 * out_w / FB_W);
		orect[e].y0 = (uint32_t)((uint64_t)sy0 * out_h / FB_H);
		orect[e].x1 = (uint32_t)(((uint64_t)sx1 * out_w + FB_W - 1) / FB_W);
		orect[e].y1 = (uint32_t)(((uint64_t)sy1 * out_h + FB_H - 1) / FB_H);
		if (orect[e].x1 > out_w) orect[e].x1 = out_w;
		if (orect[e].y1 > out_h) orect[e].y1 = out_h;
	}
	/* which elements take pixels from each tile: every source pixel the scaler reads for an element's rectangle */
	static uint8_t tile_elems[N_TILES];
	for (int e = 0; e < N_ELEM; e++) {
		if (orect[e].x1 <= orect[e].x0 || orect[e].y1 <= orect[e].y0) continue;
		const struct taps *lx = &tx[orect[e].x1 - 1], *ly = &ty[orect[e].y1 - 1];
		uint32_t sx0 = tx[orect[e].x0].src[0], sx1 = lx->src[lx->n - 1];
		uint32_t sy0 = ty[orect[e].y0].src[0], sy1 = ly->src[ly->n - 1];
		for (uint32_t tyi = sy0 >> 7; tyi <= sy1 >> 7; tyi++)
			for (uint32_t txi = sx0 >> 7; txi <= sx1 >> 7; txi++)
				tile_elems[tyi * TILES_X + txi] |= (uint8_t)(1u << e);
	}
	/* elements whose rectangles on the screen overlap (a toast can sit where the speedometer goes) */
	uint32_t overlaps[N_ELEM] = {0};
	for (int e = 0; e < N_ELEM; e++)
		for (int o = 0; o < N_ELEM; o++)
			if (o != e && orect[e].x0 < orect[o].x1 && orect[o].x0 < orect[e].x1 && orect[e].y0 < orect[o].y1 &&
				orect[o].y0 < orect[e].y1)
				overlaps[e] |= 1u << o;
	printf("vs-overlay: %s on %ux%u, display %s\n", argv[1], out_w, out_h, DisplayString(d));
	fflush(stdout);

	const int bracketed = h->version >= 2; /* the menu marks its draws: seq is odd from the first write to the last */
	static uint8_t tile_dirty[N_TILES]; /* copied since the screen was last brought up to date */
	uint32_t seen_seq = ~h->seq, shown = 0;
	uint64_t busy_since = 0;
	int retries = 0;
	int mapped = 0;
	uint64_t last_beat = 0, last_beat_change = now_ms(), last_pid_check = 0;
	int emulator_gone = 0;
	while (!g_stop) {
		uint64_t beat = h->beat_ms, t = now_ms();
		if (follow_pid > 0 && t - last_pid_check > 1000u) {
			last_pid_check = t;
			if (kill((pid_t)follow_pid, 0) != 0 && errno == ESRCH) { emulator_gone = 1; break; }
		}
		if (beat != last_beat) { last_beat = beat; last_beat_change = t; }
		/* the game ended or the menu stopped: nothing to show, and after a while nothing to wait for */
		int menu_alive = t - last_beat_change < 3000u;
		uint32_t seq = h->seq, live = menu_alive ? (h->live & ((1u << N_ELEM) - 1u)) : 0;
		if (seq != seen_seq || live != shown) {
			if (live) {
				/* Take the picture while the menu is not drawing. If a draw is under way, wait for its end; if one
				 * started while the tiles were copied, take them again: a picture caught half-way would show a card
				 * with rows missing or two states mixed. (A draw that never ends, a frozen game: show what is there.) */
				if (bracketed && (seq & 1u)) {
					if (!busy_since) busy_since = t;
					if (t - busy_since < 250u) { usleep(300); continue; }
				}
				busy_since = 0;
				for (uint32_t i = 0; i < N_TILES; i++) {
					uint32_t m = tile_elems[i] & live;
					if (!m) continue;
					const uint8_t *src = fb + (size_t)i * TILE_BYTES;
					uint8_t *dst = snap + (size_t)i * TILE_BYTES;
					if (memcmp(dst, src, TILE_BYTES) != 0) {
						memcpy(dst, src, TILE_BYTES);
						tile_dirty[i] = 1;
					}
				}
				if (bracketed && h->seq != seq && ++retries < 200) { usleep(300); continue; }
				retries = 0;
			}
			/* What left the screen goes first. Its rectangle may take a piece of one that stays with it: that one
			 * is then drawn again in full. */
			uint32_t redo = 0;
			for (int e = 0; e < N_ELEM; e++) {
				uint32_t bit = 1u << e;
				if ((live & bit) || !(shown & bit)) continue;
				uint32_t x0 = orect[e].x0, y0 = orect[e].y0, x1 = orect[e].x1, y1 = orect[e].y1;
				if (x1 <= x0 || y1 <= y0) continue;
				for (uint32_t y = y0; y < y1; y++) memset(&argb[y * out_w + x0], 0, (size_t)(x1 - x0) * 4);
				if (mapped) XPutImage(d, win, gc, img, (int)x0, (int)y0, (int)x0, (int)y0, x1 - x0, y1 - y0);
				redo |= overlaps[e] & live;
			}
			for (int e = 0; e < N_ELEM; e++) {
				uint32_t bit = 1u << e;
				if (!(live & bit)) continue;
				uint32_t x0 = orect[e].x0, y0 = orect[e].y0, x1 = orect[e].x1, y1 = orect[e].y1;
				if (x1 <= x0 || y1 <= y0) continue;
				if (!(shown & bit) || (redo & bit)) { /* new on the screen, or a piece of it was just wiped: all of it */
					scale_rect(argb, out_w, snap, tx, ty, x0, y0, x1, y1);
					XPutImage(d, win, gc, img, (int)x0, (int)y0, (int)x0, (int)y0, x1 - x0, y1 - y0);
					continue;
				}
				/* On the screen already: only what changed, one row of tiles at a time. A move of the selection
				 * touches a few rows of a card; scaling all of it each time would miss frames of the animation. */
				for (uint32_t tyi = 0; tyi < TILES_Y; tyi++) {
					uint32_t t0 = TILES_X, t1 = 0;
					for (uint32_t txi = 0; txi < TILES_X; txi++) {
						uint32_t i = tyi * TILES_X + txi;
						if (!(tile_elems[i] & bit) || !tile_dirty[i]) continue;
						if (t0 == TILES_X) t0 = txi;
						t1 = txi;
					}
					if (t0 == TILES_X) continue;
					/* every screen pixel that takes anything from these tiles, and one more all round for rounding */
					uint64_t bx0 = (uint64_t)t0 * 128u * out_w / FB_W, bx1 = ((uint64_t)(t1 + 1u) * 128u * out_w + FB_W - 1) / FB_W + 1u;
					uint64_t by0 = (uint64_t)tyi * 128u * out_h / FB_H, by1 = ((uint64_t)(tyi + 1u) * 128u * out_h + FB_H - 1) / FB_H + 1u;
					bx0 = bx0 > 0 ? bx0 - 1u : 0;
					by0 = by0 > 0 ? by0 - 1u : 0;
					if (bx0 < x0) bx0 = x0;
					if (by0 < y0) by0 = y0;
					if (bx1 > x1) bx1 = x1;
					if (by1 > y1) by1 = y1;
					if (bx1 <= bx0 || by1 <= by0) continue;
					scale_rect(argb, out_w, snap, tx, ty, (uint32_t)bx0, (uint32_t)by0, (uint32_t)bx1, (uint32_t)by1);
					XPutImage(d, win, gc, img, (int)bx0, (int)by0, (int)bx0, (int)by0, (uint32_t)(bx1 - bx0), (uint32_t)(by1 - by0));
				}
			}
			memset(tile_dirty, 0, sizeof(tile_dirty));
			seen_seq = seq;
			shown = live;
			if (live && !mapped) {
				XMapRaised(d, win);
				XPutImage(d, win, gc, img, 0, 0, 0, 0, out_w, out_h);
				mapped = 1;
			} else if (!live && mapped) {
				/* Let the emptied picture reach the compositor before the window goes: gamescope went on showing
				 * the last picture it had of a window that was unmapped in the same breath. */
				XSync(d, False);
				usleep(150000);
				XUnmapWindow(d, win);
				mapped = 0;
			}
			XSync(d, False);
		}
		while (XPending(d)) { XEvent ev; XNextEvent(d, &ev); }
		if (!menu_alive && t - last_beat_change > 15000u && access(argv[1], F_OK) != 0) break;
		usleep(mapped ? 4000 : 25000); /* the menu draws about fifty times a second while something moves */
	}
	if (mapped) XUnmapWindow(d, win);
	XFlush(d);
	XCloseDisplay(d);
	/* Told to stop together with the game (a unit being stopped): see the emulator out, so the buffer can go. */
	for (int i = 0; follow_pid > 0 && !emulator_gone && i < 100; i++) {
		if (kill((pid_t)follow_pid, 0) != 0 && errno == ESRCH) emulator_gone = 1;
		else usleep(100000);
	}
	if (emulator_gone) unlink(argv[1]); /* 32 MB of RAM nobody draws into any more */
	return 0;
}
