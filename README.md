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

It is a VSH plugin. It needs a kernel payload with `sys_map_path`: Cobra 8.5, Mamba or PS3HEN.

> **Status: untested on hardware.** It builds, and the logic passes host tests against a mock of
> each payload's map_path code, but nothing has run on a console yet. See
> [Testing on a console](#testing-on-a-console).

## How it works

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

This writes `build/r3patch.fake.sprx` (fake-signed) and `build/r3patch.sprx` (real-signed).
Set `IMAGE=` to use another image.

The module is linked with `cmake/r3patch-prx.ld` and finished by `tools/ps3_hw_layout.py`, both
from vitals: code and data in separate segments with Sony's ELF flags. PS3DK's default layout (one
read-write-execute segment) builds fine but a 4.93 Cobra console refuses to load it. The split
needs the vitals-ps3-sdk image's patched prx-gen.

Host tests (any C compiler, no PS3 toolchain):

```bash
make -C tests
```

## Installing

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
cmake/r3patch-prx.ld  the two-segment PRX layout (from vitals)
tools/                ps3_hw_layout.py (from vitals), ps3_comms.py (console over FTP)
tests/                mock lv2 and host tests
upstream/             the original Vita plugin, for reference
```
