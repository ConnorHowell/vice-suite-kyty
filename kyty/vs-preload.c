/* libvs-kyty.so: loads Vice Suite into GTA VI (PPSA38500 01.002.001) running on KytyPS5-Native. No root, no debugger.
 *
 * The emulator loads this library itself (LD_PRELOAD). It stands in for Vice Suite's PS5 loader
 * (loader/injector.cpp): once the game is in play it maps build/vice_suite.elf (built with KYTY=1) into the
 * emulator, fills in the two tables the menu reads (g_hostApi, g_kytyHost) and points the game's scePadReadState
 * import at the menu's pad_bootstrap. The menu starts itself at the game's next pad read. Then it starts vs-overlay,
 * which shows the menu over the game.
 *
 * It does nothing at all unless the program it finds itself in is kyty_emulator and VICE_SUITE_ELF is set.
 *
 *   VICE_SUITE_ELF              the menu (vice_suite.elf)                                  required
 *   VICE_SUITE_DATA             folder for the menu's settings and logs                    required
 *   VICE_SUITE_SHM              the file the menu draws into   (default /dev/shm/vice-suite-overlay-UID)
 *   VICE_SUITE_OVERLAY          vs-overlay, started once the menu is in  (default: none started)
 *   VICE_SUITE_DELAY            seconds of play before the menu goes in  (default 20)
 *   VICE_SUITE_ALLOW_MAIN_SAVE  1: also load when the game runs on the normal save folder
 *                               (~/.local/share/KytyPS5-Native/data). Without it, it refuses.
 *
 * Part of a port of Vice Suite by voidgrain (https://github.com/voidgrain/vice-suite), which builds on basic-menu-src
 * by XeMo (https://github.com/insertwhatever/basic-menu-src). CC BY-NC-SA 4.0 like Vice Suite: credit both,
 * non-commercial, share alike.
 *
 * Build: gcc -O2 -Wall -shared -fPIC -o libvs-kyty.so vs-preload.c -lpthread -ldl
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* PPSA38500 01.002.001 under KytyPS5-Native; keep in step with src/game/Offsets.h */
#define EBOOT_BASE 0x900000000ull         /* where Kyty maps eboot.bin */
#define GOT_PAD_READ_STATE 0xA3EA780ull   /* import slot of scePadReadState */
#define GAME_STATE_FLAGS 0xAD94BA0ull     /* u32, 0x30003 in free roam */
#define LOCAL_PLAYER_PED 0xDCDBCB0ull     /* ped* */
#define CHEAT_TABLE 0x9ECE1D0ull          /* the menu's own version check: four entries of this table */
#define CHEAT_HEAL_REPAIR 0x53775C0ull
#define CHEAT_WANTED_UP 0x5377AC0ull
#define CHEAT_WANTED_DOWN 0x5377D50ull
#define CHEAT_WEATHER 0x53780C0ull
#define HOST_API_MAGIC 0x4D454E55484F5354ull  /* "MENUHOST" */
#define KYTY_HOST_MAGIC 0x4B59545948535431ull /* "KYTYHST1" */

extern char **environ;

static const char *const k_host_funcs[] = { "mmap", "clock_gettime", "open", "read", "write", "close", "mkdir",
	"pipe2", "ftruncate" };
#define N_HOST_FUNCS (sizeof(k_host_funcs) / sizeof(k_host_funcs[0]))

/* src/core/Runtime.h: KytyHost */
struct kyty_host {
	uint64_t magic;
	uint64_t func[N_HOST_FUNCS];
	char data_dir[256];
	char shm_path[128];
};

static char g_log_path[PATH_MAX];

static void say(const char *fmt, ...)
{
	char line[1024];
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	int n = snprintf(line, sizeof(line), "[%9.3f] ", (double)ts.tv_sec + (double)ts.tv_nsec / 1e9);
	va_list ap;
	va_start(ap, fmt);
	n += vsnprintf(line + n, sizeof(line) - (size_t)n - 2, fmt, ap);
	va_end(ap);
	if (n > (int)sizeof(line) - 2) n = (int)sizeof(line) - 2;
	line[n++] = '\n';
	int fd = g_log_path[0] ? open(g_log_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644) : -1;
	if (fd >= 0) {
		if (write(fd, line, (size_t)n) < 0) { /* nothing to be done about a full disk here */ }
		close(fd);
	}
}

/* Is the page at addr mapped? Asks the kernel, so a wrong address costs nothing. */
static int mapped(uint64_t addr)
{
	unsigned char v;
	return mincore((void *)(uintptr_t)(addr & ~0xFFFull), 1, &v) == 0;
}

/* The same test the menu makes in Engine::Init(): another game, or another version of this one, fails it. */
static int right_game(void)
{
	const uint64_t table = EBOOT_BASE + CHEAT_TABLE;
	if (!mapped(table) || !mapped(table + 7 * 8)) return 0;
	const volatile uint64_t *t = (const volatile uint64_t *)(uintptr_t)table;
	return t[2] == EBOOT_BASE + CHEAT_HEAL_REPAIR && t[3] == EBOOT_BASE + CHEAT_WANTED_UP &&
		t[4] == EBOOT_BASE + CHEAT_WANTED_DOWN && t[6] == EBOOT_BASE + CHEAT_WEATHER;
}

static int in_emulator(uint64_t addr)
{
	Dl_info di;
	if (!dladdr((void *)(uintptr_t)addr, &di) || !di.dli_fname) return 0;
	const char *b = strrchr(di.dli_fname, '/');
	return strcmp(b ? b + 1 : di.dli_fname, "kyty_emulator") == 0;
}

static void *read_file(const char *path, size_t *len)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	struct stat st;
	if (fd < 0 || fstat(fd, &st) != 0 || st.st_size < (off_t)sizeof(Elf64_Ehdr)) { if (fd >= 0) close(fd); return NULL; }
	uint8_t *buf = malloc((size_t)st.st_size);
	size_t got = 0;
	while (buf && got < (size_t)st.st_size) {
		ssize_t r = read(fd, buf + got, (size_t)st.st_size - got);
		if (r <= 0) { free(buf); buf = NULL; break; }
		got += (size_t)r;
	}
	close(fd);
	*len = got;
	return buf;
}

/* Value of a defined symbol in the file's symbol tables, 0 if it has none of that name. */
static uint64_t find_symbol(const uint8_t *d, size_t len, const Elf64_Ehdr *eh, const char *name)
{
	const Elf64_Shdr *sh = (const Elf64_Shdr *)(d + eh->e_shoff);
	for (unsigned i = 0; i < eh->e_shnum; i++) {
		if (sh[i].sh_type != SHT_SYMTAB && sh[i].sh_type != SHT_DYNSYM) continue;
		if (sh[i].sh_link >= eh->e_shnum || !sh[i].sh_entsize) continue;
		const Elf64_Shdr *str = &sh[sh[i].sh_link];
		if (sh[i].sh_offset + sh[i].sh_size > len || str->sh_offset + str->sh_size > len) continue;
		const Elf64_Sym *sym = (const Elf64_Sym *)(d + sh[i].sh_offset);
		for (uint64_t j = 0; j < sh[i].sh_size / sh[i].sh_entsize; j++) {
			if (!sym[j].st_shndx || !sym[j].st_value || sym[j].st_name >= str->sh_size) continue;
			const char *n = (const char *)(d + str->sh_offset + sym[j].st_name);
			if (strncmp(n, name, str->sh_size - sym[j].st_name) == 0) return sym[j].st_value;
		}
	}
	return 0;
}

/* Does this game run on the save folder that matters? */
static int on_main_save(void)
{
	char cwd[PATH_MAX], want[PATH_MAX], real[PATH_MAX], cwd_real[PATH_MAX];
	const char *home = getenv("HOME");
	if (!home || !getcwd(cwd, sizeof(cwd))) return 0;
	snprintf(want, sizeof(want), "%s/.local/share/KytyPS5-Native/data", home);
	if (!realpath(want, real) || !realpath(cwd, cwd_real)) return 0;
	return strcmp(cwd_real, real) == 0;
}

/* Maps the menu, relocated, with its tables filled in. Returns the address of pad_bootstrap, 0 on failure. */
static uint64_t load_menu(const char *elf_path, uint64_t slot, uint64_t orig, const char *data_dir, const char *shm,
	uint64_t *img_base, uint64_t *img_size)
{
	size_t len = 0;
	uint8_t *d = read_file(elf_path, &len);
	if (!d) { say("cannot read %s", elf_path); return 0; }
	const Elf64_Ehdr *eh = (const Elf64_Ehdr *)d;
	if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0 || eh->e_ident[EI_CLASS] != ELFCLASS64 ||
		eh->e_phoff + (uint64_t)eh->e_phnum * sizeof(Elf64_Phdr) > len ||
		eh->e_shoff + (uint64_t)eh->e_shnum * sizeof(Elf64_Shdr) > len) {
		say("%s is not a usable 64-bit ELF", elf_path);
		free(d);
		return 0;
	}
	const Elf64_Phdr *ph = (const Elf64_Phdr *)(d + eh->e_phoff);
	const Elf64_Shdr *sh = (const Elf64_Shdr *)(d + eh->e_shoff);
	uint64_t min_va = UINT64_MAX, max_va = 0;
	for (unsigned i = 0; i < eh->e_phnum; i++) {
		if (ph[i].p_type != PT_LOAD) continue;
		if (ph[i].p_offset + ph[i].p_filesz > len) { say("%s: a segment runs past the end of the file", elf_path); free(d); return 0; }
		if (ph[i].p_vaddr < min_va) min_va = ph[i].p_vaddr;
		if (ph[i].p_vaddr + ph[i].p_memsz > max_va) max_va = ph[i].p_vaddr + ph[i].p_memsz;
	}
	if (max_va <= min_va) { say("%s has nothing to load", elf_path); free(d); return 0; }
	uint64_t size = (max_va - min_va + 0x3FFFull) & ~0x3FFFull;

	uint64_t s_boot = find_symbol(d, len, eh, "pad_bootstrap"), s_api = find_symbol(d, len, eh, "g_hostApi"),
		s_kyty = find_symbol(d, len, eh, "g_kytyHost");
	if (!s_boot || !s_api || !s_kyty || s_api < min_va || s_kyty < min_va || s_api + 80 > max_va ||
		s_kyty + sizeof(struct kyty_host) > max_va) {
		say("%s lacks pad_bootstrap, g_hostApi or g_kytyHost: build it with make KYTY=1", elf_path);
		free(d);
		return 0;
	}

	/* a free place well away from everything else; the address is taken only if nothing is there */
	uint8_t *img = MAP_FAILED;
	for (uint64_t want = 0x7D0000000000ull; want >= 0x700000000000ull && img == MAP_FAILED; want -= 0x40000000ull)
		img = mmap((void *)(uintptr_t)want, size, PROT_READ | PROT_WRITE | PROT_EXEC,
			MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
	if (img == MAP_FAILED) { say("no room for the menu's image (%s)", strerror(errno)); free(d); return 0; }
	uint64_t base = (uint64_t)(uintptr_t)img;

	for (unsigned i = 0; i < eh->e_phnum; i++)
		if (ph[i].p_type == PT_LOAD) memcpy(img + (ph[i].p_vaddr - min_va), d + ph[i].p_offset, ph[i].p_filesz);
	unsigned n_rel = 0;
	for (unsigned i = 0; i < eh->e_shnum; i++) {
		if (sh[i].sh_type != SHT_RELA || !sh[i].sh_entsize || sh[i].sh_offset + sh[i].sh_size > len) continue;
		const Elf64_Rela *r = (const Elf64_Rela *)(d + sh[i].sh_offset);
		for (uint64_t j = 0; j < sh[i].sh_size / sh[i].sh_entsize; j++, n_rel++) {
			/* R_X86_64_RELATIVE only, as on the PS5 */
			if (ELF64_R_TYPE(r[j].r_info) != R_X86_64_RELATIVE || r[j].r_offset < min_va || r[j].r_offset + 8 > max_va) {
				say("%s: unexpected relocation (type %u at 0x%llx)", elf_path, (unsigned)ELF64_R_TYPE(r[j].r_info),
					(unsigned long long)r[j].r_offset);
				munmap(img, size);
				free(d);
				return 0;
			}
			uint64_t v = base + (uint64_t)r[j].r_addend - min_va;
			memcpy(img + (r[j].r_offset - min_va), &v, 8);
		}
	}
	free(d);

	/* loader/injector.cpp: HostApi */
	uint64_t api[10] = { HOST_API_MAGIC, 0, 0, orig, slot, 0, (uint64_t)getpid(), EBOOT_BASE, 0, 0 };
	memcpy(img + (s_api - min_va), api, sizeof(api));

	struct kyty_host *kh = (struct kyty_host *)(img + (s_kyty - min_va));
	if (kh->magic != KYTY_HOST_MAGIC) {
		say("g_kytyHost has the wrong magic: %s was not built with make KYTY=1, or is older than this library", elf_path);
		munmap(img, size);
		return 0;
	}
	for (unsigned i = 0; i < N_HOST_FUNCS; i++) {
		kh->func[i] = (uint64_t)(uintptr_t)dlsym(RTLD_DEFAULT, k_host_funcs[i]);
		if (!kh->func[i]) { say("the C library has no %s", k_host_funcs[i]); munmap(img, size); return 0; }
	}
	snprintf(kh->data_dir, sizeof(kh->data_dir), "%s", data_dir);
	snprintf(kh->shm_path, sizeof(kh->shm_path), "%s", shm);

	say("image 0x%llx bytes at 0x%llx, %u relocations, pad read was 0x%llx", (unsigned long long)size,
		(unsigned long long)base, n_rel, (unsigned long long)orig);
	*img_base = base;
	*img_size = size;
	return base + s_boot - min_va;
}

/* vs-overlay follows the emulator's process id and leaves when the emulator does. */
static void start_overlay(const char *overlay, const char *shm)
{
	char pid[32];
	snprintf(pid, sizeof(pid), "%d", (int)getpid());
	char *argv[] = { (char *)overlay, (char *)shm, "--pid", pid, NULL };
	/* the helper has no use for this library */
	size_t n = 0;
	while (environ[n]) n++;
	char **env = calloc(n + 1, sizeof(*env));
	size_t k = 0;
	for (size_t i = 0; env && i < n; i++)
		if (strncmp(environ[i], "LD_PRELOAD=", 11) != 0) env[k++] = environ[i];
	pid_t child;
	int rc = posix_spawn(&child, overlay, NULL, NULL, argv, env ? env : environ);
	free(env);
	if (rc != 0) say("could not start %s: %s", overlay, strerror(rc));
	else say("overlay window: %s (pid %d)", overlay, (int)child);
}

static void *loader_thread(void *arg)
{
	(void)arg;
	const char *elf = getenv("VICE_SUITE_ELF"), *data = getenv("VICE_SUITE_DATA"), *shm_env = getenv("VICE_SUITE_SHM"),
		*overlay = getenv("VICE_SUITE_OVERLAY"), *delay_env = getenv("VICE_SUITE_DELAY"),
		*allow = getenv("VICE_SUITE_ALLOW_MAIN_SAVE");
	char shm[128];
	if (shm_env && *shm_env) snprintf(shm, sizeof(shm), "%s", shm_env);
	else snprintf(shm, sizeof(shm), "/dev/shm/vice-suite-overlay-%u", (unsigned)getuid());
	int delay = delay_env && *delay_env ? atoi(delay_env) : 20;
	if (delay < 0) delay = 0;

	if (strlen(data) > 255) { say("VICE_SUITE_DATA is too long"); return NULL; }
	const uint64_t slot = EBOOT_BASE + GOT_PAD_READ_STATE;

	/* 1: the game's image, with its pad import resolved by the emulator */
	uint64_t orig = 0;
	for (int waited = 0;; waited++) {
		if (mapped(slot) && mapped(EBOOT_BASE + GAME_STATE_FLAGS) && mapped(EBOOT_BASE + LOCAL_PLAYER_PED)) {
			orig = *(volatile uint64_t *)(uintptr_t)slot;
			if (orig && in_emulator(orig)) break;
		}
		/* the emulator also runs as a helper (progress screen, archive reader): those never get a game image */
		if (waited == 180) say("no game image at 0x%llx after three minutes (pid %d): still waiting",
			(unsigned long long)EBOOT_BASE, (int)getpid());
		sleep(1);
	}
	/* the emulator fills the image in while it loads: give the table a moment before judging it */
	int ok = 0;
	for (int i = 0; i < 60 && !(ok = right_game()); i++) sleep(1);
	if (!ok) { say("this is not GTA VI (PPSA38500) 01.002.001: the menu stays out"); return NULL; }
	say("game image is up (pid %d), pad read at 0x%llx; waiting for %d s of play", (int)getpid(),
		(unsigned long long)orig, delay);

	/* 2: in play, with a player, for a while without a break */
	for (int in_play = 0; in_play < delay;) {
		sleep(1);
		uint32_t state = *(volatile uint32_t *)(uintptr_t)(EBOOT_BASE + GAME_STATE_FLAGS);
		uint64_t ped = *(volatile uint64_t *)(uintptr_t)(EBOOT_BASE + LOCAL_PLAYER_PED);
		in_play = (state == 0x30003u && ped) ? in_play + 1 : 0;
	}

	if (on_main_save() && !(allow && strcmp(allow, "1") == 0)) {
		say("this game runs on the normal save folder: not loading the menu there "
			"(start it through vice-suite-kyty, or set VICE_SUITE_ALLOW_MAIN_SAVE=1)");
		return NULL;
	}
	orig = *(volatile uint64_t *)(uintptr_t)slot;
	if (!in_emulator(orig)) { say("the pad import changed to 0x%llx: something else hooked it", (unsigned long long)orig); return NULL; }

	unlink(shm); /* a file left by a game that was killed: the overlay must not show its last picture */
	uint64_t base = 0, size = 0;
	uint64_t hook = load_menu(elf, slot, orig, data, shm, &base, &size);
	if (!hook) return NULL;

	/* 3: one aligned 8-byte store; the game's next pad read enters the menu's bootstrap */
	__atomic_store_n((uint64_t *)(uintptr_t)slot, hook, __ATOMIC_SEQ_CST);

	/* the bootstrap puts the import back, then the menu's input hook takes it: a pointer into the image */
	uint64_t now = hook;
	for (int i = 0; i < 300; i++) {
		usleep(100000);
		now = *(volatile uint64_t *)(uintptr_t)slot;
		if (now != hook && now >= base && now < base + size) break;
	}
	if (now != hook && now >= base && now < base + size) say("menu is up: pad hook at 0x%llx", (unsigned long long)now);
	else say("pad import holds 0x%llx after 30 s (%s)", (unsigned long long)now,
		now == hook ? "the game has not read the pad since" : "the menu did not take the pad hook");

	if (overlay && *overlay) start_overlay(overlay, shm);
	return NULL;
}

__attribute__((constructor)) static void vs_kyty_init(void)
{
	const char *elf = getenv("VICE_SUITE_ELF"), *data = getenv("VICE_SUITE_DATA");
	if (!elf || !*elf || !data || !*data) return;
	char exe[PATH_MAX];
	ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if (n <= 0) return;
	exe[n] = 0;
	const char *b = strrchr(exe, '/');
	if (strcmp(b ? b + 1 : exe, "kyty_emulator") != 0) return; /* the runner's shell, its helpers: not for us */

	mkdir(data, 0755);
	snprintf(g_log_path, sizeof(g_log_path), "%s/loader.log", data);
	pthread_t t;
	pthread_attr_t at;
	pthread_attr_init(&at);
	pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&t, &at, loader_thread, NULL) != 0) say("could not start the loader thread");
	pthread_attr_destroy(&at);
}
