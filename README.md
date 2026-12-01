<img src="docs/icon.png" alt="r3patch" width="96" />

# r3patch

A PS3 port of [rePatch reDux0](https://github.com/dots-tb/rePatch-reDux0) (dots-tb,
CelesteBlue, SilicaAndPina): put modified game files in a folder on the HDD and the game loads
them instead of its own, without changing the game.

```
/dev_hdd0/rePatch/<TITLE ID>/     same layout as the game's USRDIR
```

A file there replaces the file at the same path in `/dev_hdd0/game/<TITLE ID>/USRDIR` (HDD games
and disc-game updates), and is meant to in `/dev_bdvd/PS3_GAME/USRDIR` too (discs, ISOs, JB
folders; not checked yet). Every other file still loads from the game, and nothing in the game's
own folder is touched.

## Contents

- [For users](#for-users)
  - [What you need](#what-you-need)
  - [Installing](#installing)
  - [Adding mods](#adding-mods)
  - [Uninstalling](#uninstalling)
  - [Turning it off, and if the console doesn't boot](#turning-it-off-and-if-the-console-doesnt-boot)
  - [Limitations](#limitations)
- [For developers](#for-developers)
  - [Kernel plugin](#kernel-plugin)
  - [Installer](#installer)
  - [VSH plugin](#vsh-plugin)
  - [Building](#building)
  - [CI and releases](#ci-and-releases)
  - [Layout](#layout)
- [License](#license)

## For users

### What you need

- A PS3 on firmware **4.91, 4.92 or 4.93 CEX**, with **Cobra** (Evilnat's CFW, Cobra 8.5),
  **PS3HEN** or **Mamba**.
- That's all: r3patch runs as a kernel plugin and needs nothing else running. It starts with the
  payload: at boot with Cobra, when Mamba loads, and each time PS3HEN is enabled.

PS3HEN and Mamba support is new and hasn't been tried on a console yet.

### Installing

1. Download `r3patch-installer.pkg` from the
   [releases](https://gitlab.com/nyirsh/r3patch/-/releases).
2. Copy it to the root of a USB stick (or to `/dev_hdd0/packages/` over FTP), and install it from
   the XMB: **Game > Package Manager > Install Package Files**.
3. Start **r3patch installer** from the Game column and choose **Yes** to install. It checks the
   console first and says so if r3patch isn't made for it.
4. Let it restart the console when it asks. With PS3HEN, enable HEN again after the restart, as
   usual: r3patch starts with it.

The installer copies the plugin to `/dev_hdd0/plugins/r3patch_kernel.bin`, adds that path to the
kernel plugin list, `/dev_hdd0/boot_plugins_kernel.txt` (Cobra, PS3HEN) or
`/dev_hdd0/mamba_plugins_kernel.txt` (Mamba), keeping whatever else is listed there, and creates
`/dev_hdd0/rePatch`. To update, install a newer PKG and run the installer again.

### Adding mods

Put the mod's files in `/dev_hdd0/rePatch/<TITLE ID>/`, laid out as in the game's `USRDIR`, and
start the game. No restart is needed: the folder is looked up each time a game starts.

- The title ID is the game's folder name in `/dev_hdd0/game/` (HDD games, and the update of a
  disc game), or the code on the disc's case (`BLUS30443`, `BLES01807`...). webMAN MOD shows it too.
- Example: Sound Shapes (`NPUA80543`) loads `USRDIR/patch_data002.psarc`, so a modded one goes in
  `/dev_hdd0/rePatch/NPUA80543/patch_data002.psarc`.
- Only files are replaced, never whole folders: anything the mod doesn't have still comes from the
  game. To go back to the unmodded game, delete or rename its rePatch folder.

### Uninstalling

Start **r3patch installer**, choose **No** when it offers to install over the current version,
then **Yes** to uninstall, and let it restart. It takes r3patch's line out of both lists and
deletes the plugin. Your `/dev_hdd0/rePatch` folder and its mods
stay. The installer itself can then be deleted from the Game column like any game.

### Turning it off, and if the console doesn't boot

**To switch it off without uninstalling,** create an empty file `/dev_hdd0/tmp/r3patch_off`
(webMAN MOD's file manager, FTP, or any file manager app) and restart. r3patch then does nothing
until the file is deleted and the console restarts.

**With PS3HEN, if enabling HEN hangs** after installing: restart the console (hold the power
button until it switches off, then turn it on), and hold **R2** while enabling HEN. HEN then
skips all plugins for that session, and **r3patch installer** can uninstall it.

**With Mamba, if the console hangs** after installing: start it without Mamba (how depends on
what loads your Mamba), then delete the line `/dev_hdd0/plugins/r3patch_kernel.bin` from
`/dev_hdd0/mamba_plugins_kernel.txt` (and from `boot_plugins_kernel.txt`, which current Mamba reads
too) with a file manager app.

**With Cobra, if the console hangs or shows a black screen at boot** after installing (it
shouldn't, but a kernel plugin runs before almost everything else):

1. Turn the console off: hold the power button until it switches off.
2. Start it in Cobra's safe mode: hold the power button again and let go after the quick double
   beep.
3. The console starts without any plugins. Cobra renames `/dev_hdd0/boot_plugins_kernel.txt`
   **and** `/dev_hdd0/boot_plugins.txt` to `.bak`, so r3patch is off, but so are your other
   plugins (webMAN MOD, its FTP server...).
4. With a file manager app (multiMAN, IRISMAN...), rename `/dev_hdd0/boot_plugins.txt.bak` back to
   `boot_plugins.txt` to get your other plugins back. Leave `boot_plugins_kernel.txt.bak` as it
   is: that keeps r3patch off.
5. Restart normally, run **r3patch installer** and uninstall it.

Please report what happened, with your firmware and Cobra, HEN or Mamba version, in the project's
[issues](https://gitlab.com/nyirsh/r3patch/-/issues).

### Limitations

- 4.91 to 4.93 CEX only. Other firmwares and DEX consoles need their own kernel offsets.
- If webMAN MOD or PS3MAPI removes Cobra's hooks ("disable CFW syscalls"), r3patch's go too,
  until the next restart.
- Paths through `/app_home` are not redirected.

## For developers

r3patch comes in two forms:

- **Kernel plugin** (`r3patch_kernel.bin`, Cobra 8.5, PS3HEN or Mamba on 4.91-4.93 CEX): hooks lv2 directly,
  notices each game launch and redirects that game's files only while it runs. This is what the
  installer installs.
- **VSH plugin** (`r3patch.sprx`, Cobra 8.5, Mamba or PS3HEN): maps folders with the payload's
  `sys_map_path` at boot and polls the disc. The older form, from before the kernel plugin.

PS3HEN loads kernel plugins too (`payload/modulespatch.c` in PS3HEN: the same three
`boot_plugins_kernel.txt` paths, the same read-into-lv2-and-call-with-the-TOC loader), but when
HEN is enabled rather than at boot, and holding R2 while enabling it skips them. The kernel
plugin's checks apply the same there, and the installer installs it on HEN too; neither form has
been tried on HEN yet. One difference to watch: HEN doesn't hook `load_process` as Cobra does, so
the plugin finds that function's own first instruction there; if it isn't one it can relocate,
it hooks nothing and says so in a debug build's log.

### Kernel plugin

Cobra 8.5 runs up to five kernel plugins listed in `boot_plugins_kernel.txt` (`/dev_usb000/`,
then `/dev_hdd0/`), once `/dev_hdd0` is mounted and VSH has started: the file is read into lv2
memory and called with the kernel's TOC. PS3HEN reads the same list (see above). Mamba loads the
same way once VSH runs (`stage2/modulespatch.c` and `main.c` in aldostools' Mamba): current builds
read `boot_plugins_kernel.txt` and then `mamba_plugins_kernel.txt`, older ones only the latter,
which is the one the installer writes on Mamba. Mamba refuses a plugin whose size isn't a multiple
of 8, so the Makefile pads the blob to 16 bytes. It hooks `open_path` and `load_process` with a
branch, as Cobra does.
`r3patch_kernel.bin` then (`kernel/main.c`):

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
3. Returns; the blob stays resident (about 14 KB of lv2 memory, 17 KB for debug builds).

Compared to the VSH plugin, this means:

- No map table: no 32-slot limit, nothing in webMAN's way, no scan at boot, no disc polling. New
  rePatch folders count from the next launch.
- Only the running game is redirected, so deleting a game from the XMB deletes the game's own files.
- Only files are redirected, never folders, so directory listings show the game's own contents.
- The redirect sees a disc path before Cobra applies webMAN's `/dev_bdvd` mapping, so JB folders
  and ISOs should work too (not checked yet).

Whether it logs, to `/dev_hdd0/tmp/r3patch.log`, is chosen when it's built (`DEBUG=`, see
[Building](#building)):

| Build             | Log                                                                                                                                                                                                                                                                                                                                          |
| ----------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| release (default) | none: the file isn't touched                                                                                                                                                                                                                                                                                                                 |
| `DEBUG=1`         | the kernel check and hooks at boot, each launch and exit, the first 32 redirected files of each run                                                                                                                                                                                                                                          |
| `DEBUG=2`         | as `DEBUG=1`, plus every path lv2 opens, from any process, redirected (`path -> rePatch path`) or not. For finding out which files a game loads. File access gets slower and the log keeps growing until the next reboot. Threads take turns writing (an lv2 mutex), so no line is lost; one that waits over a second is dropped and counted |

With a debug build, no log at all after a reboot means the plugin wasn't loaded or refused the
kernel. With a release build, webMAN's `/peek.lv2?297638` shows whether `open_path` branches to
it (anything but Cobra's own `482892E8`).

**Installing over FTP** (development; webMAN MOD on the console, its address in `.env`, from
`.env.example`):

```bash
python3 tools/ps3_comms.py install-kernel   # upload, add it to boot_plugins_kernel.txt
python3 tools/ps3_comms.py reboot
python3 tools/ps3_comms.py log              # debug builds only
python3 tools/ps3_comms.py uninstall-kernel # the line out, the blob deleted (hooks stay until reboot)
```

By hand: copy `build/r3patch_kernel.bin` to `/dev_hdd0/plugins/`, add that path as a line in
`/dev_hdd0/boot_plugins_kernel.txt`. Cobra and PS3HEN read `/dev_usb000/boot_plugins_kernel.txt`
instead when it exists.

**How the blob is built** (`kernel/`): `start.S` relocates it, because the loader puts it at
whatever address its allocator returns. Everything is linked at a marker address, and at load time
every pointer-sized word in the data range that carries the marker gets the load offset added
(Mamba's stage2 does the same when it is loaded as a kernel plugin). `tools/kernel_check.py`
verifies after linking that every absolute pointer lies in that range. `hook.S` has the
trampolines. The compiler is a stock `powerpc64-linux-gnu-gcc`, which the vitals-ps3-sdk image
has next to PS3DK, because PS3DK's `ppu-gcc` uses the userland ABI's 32-bit function
descriptors, which lv2 does not use.

### Installer

`installer/` is the app in `r3patch-installer.pkg` (title ID `RPAT00001`): the system's message
dialogs over a blank RSX frame. It checks the firmware (`version.txt`), the console type and
the payload (syscall 8: `0x1337` for PS3HEN, then `0x7FFF` for Mamba, which answers Cobra's
version query too, then Cobra's `0x7001`) before offering anything. It writes the payload's list
(`mamba_plugins_kernel.txt` on Mamba, `boot_plugins_kernel.txt` otherwise), words its prompts for
HEN and Mamba, uninstalls from both lists, and edits them with
`installer/boot_list.c` (host-tested), and writes each file through a `.new` copy renamed over
the old one. The PKG carries whichever kernel plugin `./build.sh` built, so a release one unless
`DEBUG=` was set.

### VSH plugin

At startup the plugin works out what the payload can do (`src/payload_detect.c`):

- Syscall 8 opcode `0x1337` returns `0x1337` on HEN only; `0x7FFF` returns `0x666` on Mamba
  only. This only selects HEN's `FLAG_MAX_PRIORITY`.
- A probe tests whether **partial mapping** works: a mapping whose target starts with `//`
  falls back to the original file when the target is missing (Cobra 8.5 and Mamba do this;
  HEN 3.6.0 does not).

Then it maps (`src/repatch_map.c`, `src/manager.c`):

| Mode     | Used on          | Mappings                                                             |
| -------- | ---------------- | -------------------------------------------------------------------- |
| partial  | Cobra 8.5, Mamba | one per title per location: `<USRDIR>/` → `//dev_hdd0/rePatch/<ID>/` |
| per-file | HEN              | one per replaced file per location                                   |

- **HDD titles** are all mapped at boot, so the mapping is in place before a game starts.
- **The disc** is checked every 3 seconds (a `stat` of `PARAM.SFO`, plus a full read every
  minute). When its `TITLE_ID` changes, the mapping for `/dev_bdvd/PS3_GAME/USRDIR` changes too.
- Every mapping is recorded, and only recorded mappings are ever removed, so other tools'
  mappings (webMAN's) are left alone. Mappings are added with syscall 35, which webMAN's
  "unmap all" does not remove.

**Installing it:**

1. Copy `r3patch.fake.sprx` to `/dev_hdd0/plugins/r3patch.sprx` (any path works).
2. Add that path as a line in `/dev_hdd0/boot_plugins.txt` (Cobra and HEN) or
   `/dev_hdd0/mamba_plugins.txt` (Mamba).
3. Reboot.

Use one form or the other: with both, each file would be redirected twice. Over FTP:

```bash
python3 tools/ps3_comms.py install     # upload, add the boot_plugins.txt line (Cobra)
python3 tools/ps3_comms.py reboot      # hard reboot through webMAN, waits until it's back
python3 tools/ps3_comms.py log         # print /dev_hdd0/tmp/r3patch.log, saved in fetched/
python3 tools/ps3_comms.py status      # the lists, the modules, the log, the slot it's in
python3 tools/ps3_comms.py load        # load it into a free slot now, no reboot (unload: the reverse)
python3 tools/ps3_comms.py rescan      # make the running plugin re-scan /dev_hdd0/rePatch
python3 tools/ps3_comms.py uninstall   # the line out, the module deleted
```

Before changing `boot_plugins.txt` it keeps a copy in `build/`.

| File                           | Effect                                                       |
| ------------------------------ | ------------------------------------------------------------ |
| `/dev_hdd0/tmp/r3patch_off`    | if present at boot, the plugin does nothing                  |
| `/dev_hdd0/tmp/r3patch_rescan` | create it to re-scan `/dev_hdd0/rePatch` (deleted once done) |
| `/dev_hdd0/tmp/r3patch.log`    | what the plugin detected and mapped                          |

Its limitations, on top of the kernel plugin's:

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

To check it on a console, in order: the log starts with `r3patch <VERSION>` after a reboot; its
`payload ... map mode ...` line matches the setup (`Cobra`/`Mamba` with `partial`, `HEN` with
`per-file`); a modded file in an HDD game's rePatch folder loads (checked: 4.93 CEX, Cobra 8.5,
Sound Shapes); a disc game's log shows `disc <ID>: N mapping(s)`; and if webMAN unloads the
plugin, the log ends with `stopped, mappings removed`.

### Building

With Docker and the [vitals-ps3-sdk](https://gitlab.com/nyirsh/vitals-ps3-sdk) image (PS3DK, and
the ppc64 compiler for the kernel plugin):

```bash
./build.sh
```

This writes, in `build/`:

- `r3patch_kernel.bin`: the kernel plugin, as a release, without any log. `DEBUG=1 ./build.sh` or
  `DEBUG=2 ./build.sh` for one that logs (or `make DEBUG=1` in `kernel/`); changing the level
  rebuilds it.
- `r3patch-installer.pkg`: the installer, carrying that plugin.
- `r3patch.fake.sprx` (fake-signed) and `r3patch.sprx` (real-signed): the VSH plugin.

Set `IMAGE=` to use another SDK image, or `DOCKER='bash -c'` when already inside it (CI).

The VSH module is linked with `cmake/r3patch-prx.ld` and finished by `tools/ps3_hw_layout.py`,
both from vitals: code and data in separate segments with Sony's ELF flags. PS3DK's default layout
(one read-write-execute segment) builds fine but a 4.93 Cobra console refuses to load it. The
split needs the vitals-ps3-sdk image's patched prx-gen.

Host tests (any C compiler, no PS3 toolchain):

```bash
make -C tests
```

### CI and releases

GitLab CI (`.gitlab-ci.yml`) runs on a self-hosted runner tagged `r3patch`
([docs/self-hosted-runner.md](docs/self-hosted-runner.md)). Every push builds everything in the
vitals-ps3-sdk image and runs the host tests. A push to `main` then publishes the version in
`VERSION` if it isn't released yet: a tag, a release with `CHANGELOG.md`'s section for it
(`tools/release.py`, from vitals), and the installer PKG and the kernel plugin attached. The
GitHub mirror (GitLab's push mirror) gets the same release from the `release-github` job, when
the project has a `GITHUB_TOKEN` variable (step 5 of the runner guide).

To release, raise `VERSION`, add its section to `CHANGELOG.md`, and push both to `main`. The same
`VERSION` is the plugins' (their log's first line) and the PKG's `APP_VER`.

### Layout

```
src/                  the VSH plugin: lv2_syscall.h (raw syscalls), payload_detect.* (payload
                      and partial-mapping probe), repatch_map.* (map / unmap one title),
                      manager.* (HDD scan, disc tracking), sfo.* (PARAM.SFO reader, shared with
                      the kernel plugin), log.*, main.c (entry and background thread)
kernel/               the kernel plugin: start.S (relocation), hook.S, main.c (lv2 glue),
                      kcore.* (launch and redirect logic), kernel.ld
installer/            the installer app in the PKG: main.c (checks, dialogs, files),
                      boot_list.* (boot_plugins_kernel.txt editing), pkg/ (icon, PARAM.SFO)
cmake/r3patch-prx.ld  the two-segment PRX layout (from vitals)
tools/                ps3_hw_layout.py (from vitals), ps3_comms.py (console over FTP),
                      kernel_check.py (relocation check for the kernel blob), release.py
tests/                mock lv2 and host tests (also kcore and the installer's list editing)
docs/                 self-hosted-runner.md (the CI's runner), icon.png (the project's icon)
VERSION, CHANGELOG.md the release version and each version's notes
.gitlab-ci.yml        build, test, release (tools/release.py)
LICENSE, licenses/    r3patch's license, and PS3DK's for the linker script
```

## License

r3patch is under the Zero-Clause BSD license (0BSD, [LICENSE](LICENSE)): you can use, copy, modify
and distribute it for any purpose, with or without credit.

Not covered by it:

- **`cmake/r3patch-prx.ld`** is derived from PS3DK's `lv2-prx.ld` (by way of vitals), under PS3DK's
  MIT license ([licenses/PS3DK-LICENSE.txt](licenses/PS3DK-LICENSE.txt)).
- **PS3DK**, the build environment, is fetched and built by
  [vitals-ps3-sdk](https://gitlab.com/nyirsh/vitals-ps3-sdk) under its own licenses (MIT for its
  own code, GPL for GCC and binutils); none of it is in this repository.
- **Sony material:** none is in the repository or the release files. The kernel offsets in
  `kernel/main.c` are addresses in Sony's lv2, not code from it.

r3patch is not affiliated with or endorsed by Sony Interactive Entertainment.
