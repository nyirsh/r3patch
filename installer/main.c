/*
 * r3patch installer: an app, installed from a PKG, that puts the kernel
 * plugin in place (or takes it away) and asks to restart. The PKG carries the
 * plugin next to the EBOOT.BIN, in USRDIR.
 *
 *   install    USRDIR/r3patch_kernel.bin -> /dev_hdd0/plugins/r3patch_kernel.bin,
 *              its line added to the payload's kernel plugin list (the other
 *              lines kept), /dev_hdd0/rePatch created
 *   uninstall  the line taken out of both lists, the plugin deleted (rePatch
 *              is left alone)
 *
 * Only on what the plugin is made for: 4.91-4.93 CEX, with Cobra, PS3HEN or
 * Mamba. Cobra and HEN read boot_plugins_kernel.txt (HEN as it's enabled, and
 * not while R2 is held), Mamba mamba_plugins_kernel.txt (current builds read
 * both). The screen is the system's own message dialog over a blank RSX
 * frame, flipped while a dialog is open.
 */
#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <cell/cell_fs.h>
#include <cell/msg_dialog.h>
#include <cell/sysutil.h>
#include <rsx/rsx.h>
#include <sys/lv2_syscall.h>
#include <sys/process.h>
#include <sysutil/video.h>

#include "boot_list.h"

SYS_PROCESS_PARAM(1001, 0x100000);

#define TITLE_ID     "RPAT00001"
#define PLUGIN_NAME  "r3patch_kernel.bin"
#define PLUGINS_DIR  "/dev_hdd0/plugins"
#define PLUGIN_PATH  PLUGINS_DIR "/" PLUGIN_NAME
/* The kernel plugin lists: Cobra's and PS3HEN's, and Mamba's own. Each is read
 * from /dev_usb000 (or /dev_usb001) instead of /dev_hdd0 while one is there.
 * Current Mamba reads both names, older builds only its own: on Mamba ours
 * goes in its own. */
#define COBRA_LIST   "/dev_hdd0/boot_plugins_kernel.txt"
#define COBRA_USB    "/dev_usb000/boot_plugins_kernel.txt"
#define MAMBA_LIST   "/dev_hdd0/mamba_plugins_kernel.txt"
#define MAMBA_USB    "/dev_usb000/mamba_plugins_kernel.txt"
#define REPATCH_DIR  "/dev_hdd0/rePatch"
#define VERSION_TXT  "/dev_flash/vsh/etc/version.txt"
/* Deleted by a proper shutdown; left behind, the next start says the system
 * wasn't turned off properly. webMAN MOD deletes it before its reboots too. */
#define TURNOFF      "/dev_hdd0/tmp/turnoff"

#define LIST_LIMIT   4096   /* a longer boot list isn't one */
#define PLUGIN_LIMIT 65536  /* the plugin is ~14-17 KB */

/* ---- screen: a blank frame under the system's dialogs -------------------- */

#define CB_SIZE   0x100000
#define HOST_SIZE (32 * 1024 * 1024)
#define LABEL     255

static gcmContextData *context;
static uint32_t width, height, pitch, offsets[2], current, first = 1, label = 1;

static void wait_idle(void)
{
	rsxSetWriteBackendLabel(context, LABEL, label);
	rsxSetWaitLabel(context, LABEL, label);
	++label;
	rsxSetWriteBackendLabel(context, LABEL, label);
	rsxFlushBuffer(context);
	while (*(volatile uint32_t *)gcmGetLabelAddress(LABEL) != label)
		usleep(30);
	++label;
}

static void set_target(uint32_t index)
{
	gcmSurface sf;
	memset(&sf, 0, sizeof(sf));
	sf.colorFormat = GCM_SURFACE_X8R8G8B8;
	sf.colorTarget = GCM_SURFACE_TARGET_0;
	for (int i = 0; i < GCM_MAX_MRT_COUNT; i++) {
		sf.colorLocation[i] = GCM_LOCATION_RSX;
		sf.colorPitch[i] = 64;
	}
	sf.colorOffset[0] = offsets[index];
	sf.colorPitch[0] = pitch;
	sf.depthFormat = GCM_SURFACE_ZETA_Z16;
	sf.depthLocation = GCM_LOCATION_RSX;
	sf.depthOffset = 0;
	sf.depthPitch = 64;
	sf.type = GCM_SURFACE_TYPE_LINEAR;
	sf.antiAlias = GCM_SURFACE_CENTER_1;
	sf.width = width;
	sf.height = height;
	rsxSetSurface(context, &sf);
	rsxSetClearColor(context, 0xFF101418);
	rsxSetColorMask(context, GCM_COLOR_MASK_R | GCM_COLOR_MASK_G | GCM_COLOR_MASK_B | GCM_COLOR_MASK_A);
	rsxClearSurface(context, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A);
}

static int screen_init(void)
{
	void *host = memalign(1024 * 1024, HOST_SIZE);
	if (host == NULL || rsxInit(&context, CB_SIZE, HOST_SIZE, host) != 0)
		return -1;

	videoState state;
	videoResolution res;
	if (videoGetState(0, 0, &state) != 0 || videoGetResolution(state.displayMode.resolution, &res) != 0)
		return -1;
	videoConfiguration config;
	memset(&config, 0, sizeof(config));
	config.resolution = state.displayMode.resolution;
	config.format = VIDEO_BUFFER_FORMAT_XRGB;
	config.pitch = res.width * sizeof(uint32_t);
	wait_idle();
	if (videoConfigure(0, &config, NULL, 0) != 0)
		return -1;
	gcmSetFlipMode(GCM_FLIP_VSYNC);

	width = res.width;
	height = res.height;
	pitch = width * sizeof(uint32_t);
	for (int i = 0; i < 2; i++) {
		void *buffer = rsxMemalign(64, height * pitch);
		if (buffer == NULL || rsxAddressToOffset(buffer, &offsets[i]) != 0)
			return -1;
		gcmSetDisplayBuffer(i, offsets[i], pitch, width, height);
	}
	set_target(0);
	return 0;
}

static void flip(void)
{
	if (!first) {
		while (gcmGetFlipStatus() != 0)
			usleep(200);
	}
	gcmResetFlipStatus();
	gcmSetFlip(context, current);
	rsxFlushBuffer(context);
	gcmSetWaitFlip(context);
	current ^= 1;
	set_target(current);
	first = 0;
}

/* ---- dialogs -------------------------------------------------------------- */

static volatile int answer, exiting;

static void on_button(int button, void *data)
{
	(void)data;
	answer = button == CELL_MSGDIALOG_BUTTON_YES ? 1 : 2; /* OK is YES's value */
}

static void on_sysutil(uint64_t status, uint64_t param, void *data)
{
	(void)param;
	(void)data;
	if (status == CELL_SYSUTIL_REQUEST_EXITGAME)
		exiting = 1;
}

/* 1 for Yes / OK, 0 for No / back, or when the system asks the app to quit */
static int dialog(int yes_no, const char *text)
{
	unsigned type = CELL_MSGDIALOG_TYPE_SE_TYPE_NORMAL | CELL_MSGDIALOG_TYPE_BG_VISIBLE |
	                (yes_no ? CELL_MSGDIALOG_TYPE_BUTTON_TYPE_YESNO | CELL_MSGDIALOG_TYPE_DEFAULT_CURSOR_YES
	                        : CELL_MSGDIALOG_TYPE_BUTTON_TYPE_OK);
	answer = 0;
	if (exiting || cellMsgDialogOpen2(type, text, on_button, NULL, NULL) != 0)
		return 0;
	while (!answer && !exiting) {
		cellSysutilCheckCallback();
		flip();
	}
	cellMsgDialogAbort();
	/* a few frames for the dialog to close before the next one opens */
	for (int i = 0; i < 10; i++) {
		cellSysutilCheckCallback();
		flip();
	}
	return answer == 1;
}

/* ---- the console ---------------------------------------------------------- */

static int exists(const char *path)
{
	CellFsStat st;
	return cellFsStat(path, &st) == CELL_FS_SUCCEEDED;
}

/* The whole of path, malloc'd (+1 byte, NUL-terminated), if it's at most limit. */
static int read_file(const char *path, size_t limit, char **data, size_t *length)
{
	int fd;
	CellFsStat st;
	*data = NULL;
	*length = 0;
	if (cellFsOpen(path, CELL_FS_O_RDONLY, &fd, NULL, 0) != CELL_FS_SUCCEEDED)
		return -1;
	int ok = cellFsFstat(fd, &st) == CELL_FS_SUCCEEDED && st.st_size <= limit;
	char *buf = ok ? malloc((size_t)st.st_size + 1) : NULL;
	uint64_t done = 0, got;
	while (buf != NULL && done < st.st_size &&
	       cellFsRead(fd, buf + done, st.st_size - done, &got) == CELL_FS_SUCCEEDED && got > 0)
		done += got;
	cellFsClose(fd);
	if (buf == NULL || done != st.st_size) {
		free(buf);
		return -1;
	}
	buf[done] = 0;
	*data = buf;
	*length = done;
	return 0;
}

/* data into path through path.new, renamed over it: the old file stays whole
 * until the new one is. */
static int write_file(const char *path, const void *data, size_t length)
{
	char temporary[128];
	snprintf(temporary, sizeof(temporary), "%s.new", path);
	int fd, rc = cellFsOpen(temporary, CELL_FS_O_WRONLY | CELL_FS_O_CREAT | CELL_FS_O_TRUNC, &fd, NULL, 0);
	if (rc != CELL_FS_SUCCEEDED)
		return -1;
	uint64_t done = 0, wrote;
	while (rc == CELL_FS_SUCCEEDED && done < length) {
		rc = cellFsWrite(fd, (const char *)data + done, length - done, &wrote);
		if (rc == CELL_FS_SUCCEEDED && wrote == 0)
			rc = -1;
		done += wrote;
	}
	if (rc == CELL_FS_SUCCEEDED)
		rc = cellFsFsync(fd);
	if (cellFsClose(fd) != CELL_FS_SUCCEEDED && rc == CELL_FS_SUCCEEDED)
		rc = -1;
	if (rc == CELL_FS_SUCCEEDED) {
		cellFsUnlink(path);
		rc = cellFsRename(temporary, path);
	}
	if (rc != CELL_FS_SUCCEEDED) {
		cellFsUnlink(temporary);
		return -1;
	}
	return 0;
}

typedef enum { PAYLOAD_NONE, PAYLOAD_COBRA, PAYLOAD_HEN, PAYLOAD_MAMBA } payload_t;

static const char *list_for(payload_t p) { return p == PAYLOAD_MAMBA ? MAMBA_LIST : COBRA_LIST; }
static const char *usb_for(payload_t p)  { return p == PAYLOAD_MAMBA ? MAMBA_USB : COBRA_USB; }

static char message[256];

/* list with our line added or taken out. *others: the other plugins in it. */
static int edit_list(const char *list, int add, int *had, int *others, int dry_run)
{
	char *current = NULL, *edited = NULL;
	size_t length = 0, edited_length = 0;
	*had = *others = 0;
	if (!exists(list)) {
		if (!add)
			return 0; /* nothing to take out of */
	} else if (read_file(list, LIST_LIMIT, &current, &length) != 0) {
		return -1;
	}
	int rc = boot_list_edit(current ? current : "", length, PLUGIN_PATH, add, &edited,
	                        &edited_length, had, others);
	if (rc == 0 && !dry_run && (add || *had))
		rc = write_file(list, edited, edited_length);
	free(current);
	free(edited);
	return rc;
}

/* What the console is, and whether the plugin is made for it: NULL if it is,
 * else why not. *payload: which one runs. */
static const char *unsupported(char *system, size_t size, payload_t *payload)
{
	char *text = NULL;
	size_t length;
	unsigned major = 0, minor = 0;
	if (read_file(VERSION_TXT, 4096, &text, &length) == 0) {
		const char *release = strstr(text, "release:");
		if (release != NULL)
			sscanf(release + 8, "%2u.%2u", &major, &minor);
	}
	free(text);

	/* lv2's console type (1 CEX, 2 DEX, 3 DECR) */
	static uint64_t type __attribute__((aligned(8)));
	type = 0;
	{
		lv2syscall1(985, (uint64_t)(uintptr_t)&type);
		if (p1 != 0)
			type = 0;
	}
	/* Syscall 8: 0x1337 answers 0x1337 on PS3HEN only, 0x7FFF answers 0x666 on
	 * Mamba only (which answers Cobra's version query, 0x7001, too) */
	*payload = PAYLOAD_NONE;
	{
		lv2syscall1(8, 0x1337);
		if ((uint32_t)p1 == 0x1337)
			*payload = PAYLOAD_HEN;
	}
	if (*payload == PAYLOAD_NONE) {
		lv2syscall1(8, 0x7FFF);
		if ((uint32_t)p1 == 0x666)
			*payload = PAYLOAD_MAMBA;
	}
	if (*payload == PAYLOAD_NONE) {
		static uint16_t cobra __attribute__((aligned(8)));
		cobra = 0;
		lv2syscall2(8, 0x7001, (uint64_t)(uintptr_t)&cobra);
		if (p1 == 0 && cobra != 0)
			*payload = PAYLOAD_COBRA;
	}
	static const char *const names[] = { "no Cobra, PS3HEN or Mamba", "Cobra", "PS3HEN", "Mamba" };
	snprintf(system, size, "%u.%02u %s, %s", major, minor,
	         type == 1 ? "CEX" : type == 2 ? "DEX" : type == 3 ? "DECR" : "(type unknown)",
	         names[*payload]);

	if (*payload == PAYLOAD_NONE)
		return "r3patch runs as a kernel plugin, which needs Cobra, PS3HEN or Mamba, "
		       "and none of them is running.";
	if (major != 4 || minor < 91 || minor > 93 || type != 1)
		return "r3patch is made for firmware 4.91 to 4.93 CEX.";
	return NULL;
}

static void reboot(void)
{
	cellFsUnlink(TURNOFF);
	/* sys_sm_shutdown: 0x1200 is a hard reboot, as webMAN MOD's /restart.ps3?hard */
	lv2syscall3(379, 0x1200, 0, 0);
}

/* USRDIR, from argv[0] (its EBOOT.BIN) or the title's own */
static void source_path(int argc, char **argv, char *out, size_t size)
{
	snprintf(out, size, "/dev_hdd0/game/" TITLE_ID "/USRDIR/" PLUGIN_NAME);
	if (argc > 0 && argv != NULL && argv[0] != NULL) {
		const char *slash = strrchr(argv[0], '/');
		if (slash != NULL && (size_t)(slash - argv[0]) + sizeof(PLUGIN_NAME) + 1 < size)
			snprintf(out, size, "%.*s/" PLUGIN_NAME, (int)(slash - argv[0]), argv[0]);
	}
}

static const char *install(const char *source, payload_t payload)
{
	const char *list = list_for(payload);
	char *plugin = NULL;
	size_t length;
	int had, others;
	if (edit_list(list, 1, &had, &others, 1) != 0) {
		snprintf(message, sizeof(message), "Couldn't read %s.", list);
		return message;
	}
	if (!had && others >= BOOT_LIST_MAX) {
		snprintf(message, sizeof(message), "%s already lists %d plugins, as many as are loaded. "
		         "Remove one of them first.", list, BOOT_LIST_MAX);
		return message;
	}
	if (read_file(source, PLUGIN_LIMIT, &plugin, &length) != 0)
		return "Couldn't read the plugin from the installer's folder. Reinstall the package.";
	cellFsMkdir(PLUGINS_DIR, CELL_FS_S_IFDIR | 0777);
	int rc = write_file(PLUGIN_PATH, plugin, length);
	free(plugin);
	if (rc != 0)
		return "Couldn't write " PLUGIN_PATH ".";
	if (edit_list(list, 1, &had, &others, 0) != 0) {
		snprintf(message, sizeof(message), "Couldn't write %s.", list);
		return message;
	}
	cellFsMkdir(REPATCH_DIR, CELL_FS_S_IFDIR | 0777);
	return NULL;
}

/* Out of both lists, whichever payload runs now: a console that changed payload
 * since installing is cleaned up too. */
static const char *uninstall(void)
{
	static const char *const lists[] = { COBRA_LIST, MAMBA_LIST };
	int had, others;
	for (unsigned i = 0; i < 2; i++)
		if (edit_list(lists[i], 0, &had, &others, 0) != 0) {
			snprintf(message, sizeof(message), "Couldn't write %s.", lists[i]);
			return message;
		}
	if (exists(PLUGIN_PATH) && cellFsUnlink(PLUGIN_PATH) != CELL_FS_SUCCEEDED)
		return "Couldn't delete " PLUGIN_PATH ".";
	return NULL;
}

int main(int argc, char **argv)
{
	char text[512], system[64], source[256], usb[200];
	payload_t payload = PAYLOAD_NONE;
	if (screen_init() != 0)
		return 1;
	cellSysutilRegisterCallback(0, on_sysutil, NULL);
	source_path(argc, argv, source, sizeof(source));

	const char *why = unsupported(system, sizeof(system), &payload);
	if (why != NULL) {
		snprintf(text, sizeof(text), "%s\n\nThis console: %s.", why, system);
		dialog(0, text);
		return 0;
	}

	int had = 0, had_other = 0, others = 0;
	edit_list(list_for(payload), 1, &had, &others, 1);
	edit_list(list_for(payload == PAYLOAD_MAMBA ? PAYLOAD_COBRA : PAYLOAD_MAMBA), 1, &had_other,
	          &others, 1);
	int installed = had || had_other || exists(PLUGIN_PATH);
	usb[0] = 0;
	if (exists(usb_for(payload)))
		snprintf(usb, sizeof(usb), "\n\nNote: %s is read instead while it exists; add "
		         PLUGIN_PATH " to it too, or remove it.", usb_for(payload));
	/* HEN isn't there at boot: it loads kernel plugins as it's enabled */
	int hen = payload == PAYLOAD_HEN;
	const char *when = hen ? "once PS3HEN is enabled after a restart" : "from the next restart";
	const char *note = hen
		? "\n\nNot tried on PS3HEN yet. If enabling HEN then hangs, restart and hold R2 while "
		  "enabling it: that skips plugins, and this app can uninstall r3patch."
		: payload == PAYLOAD_MAMBA
		? "\n\nNot tried on Mamba yet. If the console then hangs, start it without Mamba and "
		  "remove r3patch's line from " MAMBA_LIST "."
		: "";

	const char *error = NULL;
	int changed = 0, removed = 0;
	if (!installed) {
		snprintf(text, sizeof(text),
		         "Install r3patch " R3P_VERSION "?\n\nIt loads modded game files from " REPATCH_DIR
		         "/<TITLE ID>/ in place of the game's own, %s.%s%s", when, note, usb);
		if (dialog(1, text)) {
			error = install(source, payload);
			changed = 1;
		}
	} else if (dialog(1, "r3patch is installed.\n\nInstall version " R3P_VERSION " over it?")) {
		error = install(source, payload);
		changed = 1;
	} else if (dialog(1, "Uninstall r3patch?\n\nYour " REPATCH_DIR " folder stays.")) {
		error = uninstall();
		changed = removed = 1;
	}

	if (error != NULL) {
		dialog(0, error);
	} else if (changed) {
		snprintf(text, sizeof(text), "%s It takes effect %s.%s\n\nRestart now?",
		         removed ? "r3patch is uninstalled." : "r3patch is installed.",
		         hen ? "once PS3HEN is enabled after a restart" : "after a restart", removed ? "" : usb);
		if (dialog(1, text))
			reboot();
	}
	cellSysutilUnregisterCallback(0);
	return 0;
}
