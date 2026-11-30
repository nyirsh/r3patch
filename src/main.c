/*
 * r3patch - VSH plugin entry point.
 *
 * PS3 port of rePatch reDux0 (dots-tb, CelesteBlue, SilicaAndPina): files in
 * /dev_hdd0/rePatch/<TITLEID>/ replace the matching files in the game's
 * USRDIR, without modifying the game. Built on the kernel payload's
 * sys_map_path (Cobra 8.5, Mamba, HEN); see payload_detect.h.
 *
 * Install: copy r3patch.sprx somewhere on /dev_hdd0 and add its path to
 * /dev_hdd0/boot_plugins.txt. Then reboot.
 *
 * Control files:
 *   /dev_hdd0/tmp/r3patch_off      if present at boot, do nothing
 *   /dev_hdd0/tmp/r3patch_rescan   create to re-scan /dev_hdd0/rePatch
 *                                  (deleted once handled)
 * Log: /dev_hdd0/tmp/r3patch.log
 */
#include <stddef.h>
#include <stdint.h>
#include <sys/moduleexport.h>
#include <sys/prx.h>
#include <sys/thread.h>
#include <sys/timer.h>

#include "log.h"
#include "lv2_syscall.h"
#include "manager.h"

#ifndef R3P_VERSION
#define R3P_VERSION "dev" /* CMake passes VERSION */
#endif
#include "payload_detect.h"

SYS_MODULE_INFO(r3patch, 0, 0, 1);
SYS_MODULE_START(r3patch_start);
SYS_MODULE_STOP(r3patch_stop);

#define OFF_FILE      "/dev_hdd0/tmp/r3patch_off"
#define RESCAN_FILE   "/dev_hdd0/tmp/r3patch_rescan"
#define POLL_MS       3000
#define TICK_MS       250

static volatile int     g_stop;
static sys_ppu_thread_t g_thread;
static int              g_thread_ok;
static r3p_mgr_t        g_mgr;

static int exists(const char *path)
{
	return r3p_fs_is_dir(path) >= 0;
}

static int unlink_file(const char *path)
{
	return R3P_SC_RET(r3p_syscall(R3P_SC_FS_UNLINK, R3P_PTR(path), 0, 0, 0, 0, 0));
}

/* Sleep up to ms, waking early when asked to stop. */
static void nap(uint32_t ms)
{
	for (uint32_t t = 0; t < ms && !g_stop; t += TICK_MS)
		sys_timer_usleep(TICK_MS * 1000);
}

static void log_titles(const r3p_mgr_t *m)
{
	for (uint32_t i = 0; i < m->n_hdd; i++)
		r3p_log("  hdd  %s: %u mapping(s), %u skipped, err %x\n",
		        m->hdd[i].title_id, m->hdd[i].count, m->hdd[i].skipped,
		        (uint32_t)m->hdd[i].last_err);
	if (m->hdd_dropped)
		r3p_log("  %u title(s) not mapped: title slots or tracking space full\n",
		        m->hdd_dropped);
}

static void worker(void *arg)
{
	(void)arg;
	r3p_env_t env;

	/* /dev_hdd0 is mounted before VSH plugins load, but wait for it rather
	 * than assume. */
	for (int i = 0; i < 60 && !g_stop && r3p_fs_is_dir("/dev_hdd0/tmp") != 1; i++)
		nap(1000);
	if (g_stop) goto out;

	r3p_log_open();
	r3p_log("r3patch " R3P_VERSION "\n");

	if (exists(OFF_FILE)) {
		r3p_log("%s present: disabled\n", OFF_FILE);
		goto out;
	}

	r3p_detect(&env);
	r3p_log("payload %s (version %x, hen %x), map mode %s, probe err %x\n",
	        r3p_payload_name(env.payload), env.version, env.hen_rev,
	        r3p_map_mode_name(env.mode), (uint32_t)env.probe_err);
	if (env.mode == R3P_MAP_NONE) {
		r3p_log("map_path unusable: nothing to do\n");
		goto out;
	}

	/* HEN checks oldest mappings first, so ours would lose to webMAN's
	 * /dev_bdvd mapping without this. Cobra and Mamba ignore the flag. */
	uint32_t flags = env.payload == R3P_PAYLOAD_HEN ? R3P_MAPF_HEN_MAX_PRIORITY : 0;
	r3p_mgr_init(&g_mgr, env.mode, flags);

	r3p_log("hdd scan: %d title(s)\n", r3p_mgr_scan_hdd(&g_mgr));
	log_titles(&g_mgr);

	while (!g_stop) {
		if (r3p_mgr_poll_disc(&g_mgr)) {
			if (g_mgr.disc_id[0])
				r3p_log("disc %s: %u mapping(s), %u skipped, err %x\n",
				        g_mgr.disc_id, g_mgr.disc.count, g_mgr.disc.skipped,
				        (uint32_t)g_mgr.disc.last_err);
			else
				r3p_log("disc: none\n");
		}

		if (exists(RESCAN_FILE)) {
			unlink_file(RESCAN_FILE);
			r3p_log("rescan: %d title(s)\n", r3p_mgr_scan_hdd(&g_mgr));
			log_titles(&g_mgr);
		}

		nap(POLL_MS);
	}

	r3p_mgr_clear_all(&g_mgr);
	r3p_log("stopped, mappings removed\n");

out:
	r3p_log_close();
	sysThreadExit(0);
}

int r3patch_start(size_t args, void *argp)
{
	(void)args; (void)argp;
	g_stop = 0;
	g_thread_ok = sysThreadCreate(&g_thread, worker, NULL, 3000, 0x10000,
	                              THREAD_JOINABLE, (char *)"r3patch") == 0;
	return SYS_PRX_RESIDENT;
}

int r3patch_stop(size_t args, void *argp)
{
	uint64_t ret;
	(void)args; (void)argp;
	g_stop = 1;
	if (g_thread_ok) sysThreadJoin(g_thread, &ret);
	return SYS_PRX_STOP_OK;
}
