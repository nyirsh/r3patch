# r3patch

A PS3 port of [rePatch reDux0](https://github.com/dots-tb/rePatch-reDux0) (dots-tb,
CelesteBlue, SilicaAndPina): put modified game files in a folder on the HDD and the game loads
them instead of its own, without changing the game.

```
/dev_hdd0/rePatch/<TITLEID>/     same layout as the game's USRDIR
```

A file there replaces the file at the same path in `/dev_hdd0/game/<TITLEID>/USRDIR` (HDD games
and disc-game updates) and in `/dev_bdvd/PS3_GAME/USRDIR` (discs, ISOs, JB folders). Every other
file still loads from the game.

It comes in two forms:

- **Kernel plugin** (`r3patch_kernel.bin`, Cobra 8.5 or Mamba on 4.91-4.93 CEX): hooks lv2
  directly, notices each game launch and redirects that game's files only while it runs. See
  [Kernel plugin](#kernel-plugin).
- **VSH plugin** (`r3patch.sprx`, Cobra 8.5, Mamba or PS3HEN): maps folders with the payload's
  `sys_map_path` at boot and polls the disc. HEN has no kernel plugin loader, so this is the
  form for HEN.

> **Status: untested on hardware.** It builds, and the logic passes host tests against a mock of
> each payload's map_path code, but nothing has run on a console yet. See
> [Testing on a console](#testing-on-a-console).

## Kernel plugin

> **Status: works on 4.93 CEX, Cobra 8.5.** Checked with Sound Shapes (NPUA80543, HDD game):
> launch detected, the modded `patch_data002.psarc` loaded from the rePatch folder. Discs, ISOs,
> JB folders, Mamba and the game-exit line in the log are not checked yet.

Cobra 8.5 (and Mamba) run up to five kernel plugins listed in `/dev_hdd0/boot_plugins_kernel.txt`,
once `/dev_hdd0` is mounted and VSH has started: the file is read into lv2 memory and called with
the kernel's TOC. `r3patch_kernel.bin` then (`kernel/main.c`):

1. Checks the kernel: its TOC and the first instruction of each lv2 function it uses must match
   4.91-4.93 CEX (`kernel/main.c` has the offsets, from Cobra 8.5's `symbols.h`). Otherwise it
   does nothing.
2. Hooks two lv2 functions, in front of Cobra's own hooks on them (Cobra's hook still runs, after
   ours):
   - `load_process`: every process start. A game's EBOOT (`/dev_hdd0/game/<ID>/...` or
     `/dev_bdvd/PS3_GAME/...`, whose ID comes from `PARAM.SFO`) makes that title the running one,
     if `/dev_hdd0/rePatch/<ID>` exists. VSH starting again means the game has exited.
   - `open_path`: every path lv2 resolves. While a game with a rePatch folder runs, a path in its
     `USRDIR` (on the HDD, and on the disc when the disc is that game) is replaced with the same
     path under `/dev_hdd0/rePatch/<ID>/`, if that file exists.
3. Returns; the blob stays resident.

Compared to the VSH plugin, this means:

- No map table: no 32-slot limit, nothing in webMAN's way, no scan at boot, no disc polling. New
  rePatch folders count from the next launch.
- Only the running game is redirected, so deleting a game from the XMB deletes the game's own files.
- Only files are redirected, never folders, so directory listings show the game's own contents.
- The redirect sees a disc path before Cobra applies webMAN's `/dev_bdvd` mapping, so JB folders
  and ISOs work too.

`/dev_hdd0/tmp/r3patch_off` at boot turns it off. Whether it logs, to the same file
`/dev_hdd0/tmp/r3patch.log`, is chosen when it's built (`DEBUG=`, see Building):

| Build | Log |
|---|---|
| release (default) | none: the file isn't touched |
| `DEBUG=1` | the kernel check and hooks at boot, each launch and exit, the first 32 redirected files of each run |
| `DEBUG=2` | as `DEBUG=1`, plus every path lv2 opens, from any process, redirected (`path -> rePatch path`) or not. For finding out which files a game loads. File access gets slower and the log keeps growing until the next reboot. Threads take turns writing (an lv2 mutex), so no line is lost; one that waits over a second is dropped and counted |

With a debug build, no log at all after a reboot means the plugin wasn't loaded or refused the
kernel.

**Installing with the PKG** (the usual way): `build/r3patch-installer.pkg` holds a small app,
"r3patch installer", with the plugin inside.

1. Put the PKG on a USB stick's root or in `/dev_hdd0/packages/`, and install it from the XMB
   (Package Manager > Install Package Files).
2. Run "r3patch installer" from the Game column. It checks the console first (4.91 to 4.93 CEX,
   Cobra running; PS3HEN doesn't load kernel plugins), then asks to install: it copies the plugin
   to `/dev_hdd0/plugins/`, adds its line to `/dev_hdd0/boot_plugins_kernel.txt` (keeping the other
   lines, and refusing if the list already has Cobra's five), creates `/dev_hdd0/rePatch` and offers
   to restart.
3. Run it again to install a newer version over it, or to uninstall (the rePatch folder stays).

The PKG carries whichever plugin `./build.sh` built, so a release one unless `DEBUG=` was set.

**Installing over FTP** (for development):

```bash
python3 tools/ps3_comms.py install-kernel   # upload, add it to boot_plugins_kernel.txt
python3 tools/ps3_comms.py reboot
python3 tools/ps3_comms.py log              # debug builds only
python3 tools/ps3_comms.py uninstall-kernel # the line out, the blob deleted (hooks stay until reboot)
```

By hand: copy `build/r3patch_kernel.bin` to `/dev_hdd0/plugins/`, add that path as a line in
`/dev_hdd0/boot_plugins_kernel.txt`. Cobra reads `/dev_usb000/boot_plugins_kernel.txt` instead when it exists.

**If the console does not boot** after installing it: start it in recovery mode (from off, hold the power
button until the quick double beep). Cobra renames `boot_plugins_kernel.txt` to `.bak` there, and the next normal
boot runs without kernel plugins.

**How the blob is built** (`kernel/`): `start.S` relocates it, because the loader puts it at
whatever address its allocator returns. Everything is linked at a marker address, and at load time
every pointer-sized word in the data range that carries the marker gets the load offset added
(Mamba's stage2 does the same when it is loaded as a kernel plugin). `tools/kernel_check.py`
verifies after linking that every absolute pointer lies in that range. `hook.S` has the
trampolines. The compiler is a stock `powerpc64-linux-gnu-gcc`, which the vitals-ps3-sdk image has next
to PS3DK, because PS3DK's `ppu-gcc` uses the userland ABI's 32-bit function descriptors, which lv2 does not
use.

**Limitations:**

- 4.91-4.93 CEX only (other firmwares, DEX, need their offsets in `kernel/main.c`).
- If PS3MAPI or webMAN removes Cobra's hooks ("disable CFW syscalls"), ours go too: Cobra
  writes the functions' original first instructions back.
- Paths through `/app_home` are not redirected.

## How it works (VSH plugin)

At startup the plugin works out what the payload can do (`src/payload_detect.c`):

- Syscall 8 opcode `0x1337` returns `0x1337` on HEN only; `0x7FFF` returns `0x666` on Mamba
  only. This only selects HEN's `FLAG_MAX_PRIORITY`.
- A probe tests whether **partial mapping** works: a mapping whose target starts with `//`
  falls back to the original file when the target is missing (Cobra 8.5 and Mamba do this;
  HEN 3.6.0 does not).

Then it maps (`src/repatch_map.c`, `src/manager.c`):

| Mode | Used on | Mappings |
|---|---|---|
| partial | Cobra 8.5, Mamba | one per title per location: `<USRDIR>/` → `//dev_hdd0/rePatch/<ID>/` |
| per-file | HEN | one per replaced file per location |

- **HDD titles** are all mapped at boot, so the mapping is in place before a game starts.
- **The disc** is checked every 3 seconds (a `stat` of `PARAM.SFO`, plus a full read every
  minute). When its `TITLE_ID` changes, the mapping for `/dev_bdvd/PS3_GAME/USRDIR` changes too.
- Every mapping is recorded, and only recorded mappings are ever removed, so other tools'
  mappings (webMAN's) are left alone. Mappings are added with syscall 35, which webMAN's
  "unmap all" does not remove.

## Building

With Docker and the [vitals-ps3-sdk](https://gitlab.com/nyirsh/vitals-ps3-sdk) image (PS3DK):

```bash
./build.sh
```

This writes `build/r3patch.fake.sprx` (fake-signed), `build/r3patch.sprx` (real-signed) and
`build/r3patch_kernel.bin` (the kernel plugin, as a release, without any log) and
`build/r3patch-installer.pkg` (the installer, carrying that plugin). For a kernel
plugin that logs, `DEBUG=1 ./build.sh` or `DEBUG=2 ./build.sh` (see Kernel plugin); in
`kernel/` directly, `make DEBUG=1`. Changing the level rebuilds it. The image needs the ppc64 compiler stage, added to
vitals-ps3-sdk after its first release. Set `IMAGE=` to use another SDK image.

The module is linked with `cmake/r3patch-prx.ld` and finished by `tools/ps3_hw_layout.py`, both
from vitals: code and data in separate segments with Sony's ELF flags. PS3DK's default layout (one
read-write-execute segment) builds fine but a 4.93 Cobra console refuses to load it. The split
needs the vitals-ps3-sdk image's patched prx-gen.

Host tests (any C compiler, no PS3 toolchain):

```bash
make -C tests
```

### CI and releases

GitLab CI (`.gitlab-ci.yml`) runs on a self-hosted runner tagged `r3patch`
([docs/self-hosted-runner.md](docs/self-hosted-runner.md)). Every push builds everything in the
vitals-ps3-sdk image (`DOCKER='bash -c' ./build.sh`) and runs the host tests. A push to `main` then
publishes the version in `VERSION` if it isn't released yet: a tag, a release with
`CHANGELOG.md`'s section for it (`tools/release.py`, from vitals), and the installer PKG and the
kernel plugin attached. To release, raise `VERSION`, add its section to `CHANGELOG.md`, and push
both to `main`. The same `VERSION` is the kernel plugin's (its debug log's first line) and the
PKG's `APP_VER`.

## Installing (VSH plugin)

1. Copy `r3patch.fake.sprx` to `/dev_hdd0/plugins/r3patch.sprx` (any path works).
2. Add that path as a line in `/dev_hdd0/boot_plugins.txt` (Cobra and HEN) or
   `/dev_hdd0/mamba_plugins.txt` (Mamba).
3. Reboot.

With webMAN MOD on the console, `tools/ps3_comms.py` does this over FTP (modelled on vitals'
tool). Put the console's address in `.env` first (`cp .env.example .env`):

```bash
python3 tools/ps3_comms.py install     # upload, add the boot_plugins.txt line (Cobra)
python3 tools/ps3_comms.py reboot      # hard reboot through webMAN, waits until it's back
python3 tools/ps3_comms.py log         # print /dev_hdd0/tmp/r3patch.log, saved in fetched/
python3 tools/ps3_comms.py status      # the list, the module, the log, the slot it's in
python3 tools/ps3_comms.py load        # load it into a free slot now, no reboot (unload: the reverse)
python3 tools/ps3_comms.py rescan      # make the running plugin re-scan /dev_hdd0/rePatch
python3 tools/ps3_comms.py uninstall   # the line out, the module deleted
```

Before changing `boot_plugins.txt` it keeps a copy in `build/`.

Control files:

| File | Effect |
|---|---|
| `/dev_hdd0/tmp/r3patch_off` | if present at boot, the plugin does nothing |
| `/dev_hdd0/tmp/r3patch_rescan` | create it to re-scan `/dev_hdd0/rePatch` (deleted once done) |
| `/dev_hdd0/tmp/r3patch.log` | what the plugin detected and mapped |

## Known limitations

- **Deleting a game while its mod is installed** may delete the mod's files rather than the
  game's, if lv2 sends deletes through the same redirect. Remove the rePatch folder first, or
  boot with `r3patch_off`.
- **Directory listings (partial mode):** if a game lists a folder that also exists in its rePatch
  folder, it may see only the mod's files there.
- **webMAN JB folders on Cobra:** our disc mapping only wins if it sits in a higher map-table slot
  than webMAN's `/dev_bdvd` entry. HEN is fine (`FLAG_MAX_PRIORITY`).
- **Table limits:** Cobra and Mamba have 32 map slots shared with webMAN; partial mode uses one per
  title. HEN has about 450 entries; per-file mode uses one per file.
- New rePatch folders are picked up at boot or with `r3patch_rescan`.
- DLC (`reAddcont` on the Vita) is not ported: PS3 DLC is EDAT/SDAT with licences, a separate
  problem.

## Testing on a console

In order; each step depends on the one before:

1. **It loads.** After reboot, `/dev_hdd0/tmp/r3patch.log` exists and starts with
   `r3patch 0.1`. To try it without rebooting, load it into a free slot from webMAN's
   `/vshplugin.ps3mapi` page. Checked on 4.93 CEX, Cobra 8.5 (fake-signed).
2. **Detection.** The log's `payload ... map mode ...` line matches your setup: `Cobra`/`Mamba`
   with `partial`, `HEN` with `per-file`.
3. **HDD game.** Copy one file from a game's `USRDIR` into `/dev_hdd0/rePatch/<ID>/`, change it
   visibly (a texture, a text file), reboot, and check the game uses it.
4. **Disc / ISO / JB.** The same with a disc game: the log should show `disc <ID>: N mapping(s)`.
5. **Fallback.** Files not in the rePatch folder still load (the game runs normally).
6. **Unload.** If webMAN unloads the plugin, the log ends with `stopped, mappings removed`.

## Layout

```
src/lv2_syscall.h     raw lv2 syscalls, numbers, opcodes, error codes
src/payload_detect.*  payload identification and the partial-mapping probe
src/repatch_map.*     map / unmap one title (partial or per-file)
src/manager.*         HDD scan, disc tracking
src/sfo.*             PARAM.SFO reader
src/log.*             log file
src/main.c            plugin entry and background thread
kernel/               the kernel plugin: start.S (relocation), hook.S, main.c (lv2 glue),
                      kcore.* (launch and redirect logic), kernel.ld
installer/            the installer app in the PKG: main.c (checks, dialogs, files),
                      boot_list.* (boot_plugins_kernel.txt editing), pkg/ (icon, PARAM.SFO)
cmake/r3patch-prx.ld  the two-segment PRX layout (from vitals)
tools/                ps3_hw_layout.py (from vitals), ps3_comms.py (console over FTP),
                      kernel_check.py (relocation check for the kernel blob), release.py
docs/                 self-hosted-runner.md (the CI's runner)
VERSION, CHANGELOG.md the release version and each version's notes
.gitlab-ci.yml        build, test, release (tools/release.py)
tests/                mock lv2 and host tests (also kcore and the installer's list editing)
upstream/             the original Vita plugin, for reference
```
