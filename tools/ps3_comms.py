#!/usr/bin/env python3
"""Puts r3patch on a PS3 over FTP (webMAN MOD's server), and takes it off again. Modelled on
vitals' ps3/tools/ps3_comms.py:

    tools/ps3_comms.py install [--signed]   uploads build/r3patch.fake.sprx (or the real-signed one) as
                                            /dev_hdd0/plugins/r3patch.sprx and adds it to
                                            /dev_hdd0/boot_plugins.txt (a copy of the list in build/ first)
    tools/ps3_comms.py uninstall            the line out of boot_plugins.txt, the module deleted
    tools/ps3_comms.py install-kernel       uploads build/r3patch_kernel.bin as /dev_hdd0/plugins/r3patch_kernel.bin,
                                            adds it to /dev_hdd0/boot_plugins_kernel.txt and takes the VSH
                                            plugin out of boot_plugins.txt (Cobra 8.5 / Mamba; needs a reboot)
    tools/ps3_comms.py uninstall-kernel     the line out of boot_plugins_kernel.txt, the blob deleted
    tools/ps3_comms.py load                 loads the uploaded module into a free VSH plugin slot now,
                                            without a reboot (webMAN MOD's PS3MAPI page)
    tools/ps3_comms.py unload               unloads it from its slot (its stop removes its mappings)
    tools/ps3_comms.py rescan               asks the running plugin to scan /dev_hdd0/rePatch again
    tools/ps3_comms.py log                  fetches /dev_hdd0/tmp/r3patch.log into fetched/ and prints it
    tools/ps3_comms.py status               what's on the console now: the list, the module, the slots
    tools/ps3_comms.py reboot               a full reboot through webMAN MOD, waiting until it's back

The console is PS3_HOST, its FTP port PS3_PORT (21) and web port PS3_HTTP_PORT (80), from the
environment or else from .env at the top of the repository (copy .env.example)."""

import argparse
import datetime
import ftplib
import io
import os
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
FETCHED = os.path.join(ROOT, "fetched")

BOOT_PLUGINS = "/dev_hdd0/boot_plugins.txt"
PLUGIN = "/dev_hdd0/plugins/r3patch.sprx"
BOOT_KERNEL = "/dev_hdd0/boot_plugins_kernel.txt"
KERNEL = "/dev_hdd0/plugins/r3patch_kernel.bin"
LOG = "/dev_hdd0/tmp/r3patch.log"
OFF = "/dev_hdd0/tmp/r3patch_off"
RESCAN = "/dev_hdd0/tmp/r3patch_rescan"
REPATCH = "/dev_hdd0/rePatch"
SLOTS = range(1, 7)  # webMAN's page lists 0-6; 0 is reserved


# --- settings and connections ------------------------------------------------

def load_env():
    """.env's KEY=VALUE lines into the environment, where they aren't set already"""
    try:
        with open(os.path.join(ROOT, ".env"), encoding="utf-8") as env:
            lines = env.read().splitlines()
    except FileNotFoundError:
        return
    for line in lines:
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        key = key.removeprefix("export ").strip()
        if not os.environ.get(key):
            os.environ[key] = value.strip().strip("'\"")


def host():
    value = os.environ.get("PS3_HOST", "")
    if not value:
        sys.exit("PS3_HOST isn't set: put the console's address in .env (cp .env.example .env)")
    return value


def web(path):
    """GET a webMAN MOD page; its text"""
    url = f"http://{host()}:{os.environ.get('PS3_HTTP_PORT', '80')}{path}"
    with urllib.request.urlopen(url, timeout=20) as reply:
        return reply.read().decode("latin1")


def connect():
    # Replies after a listing can carry bytes that aren't UTF-8 (webMAN MOD's degree sign)
    ftp = ftplib.FTP(encoding="latin1")
    try:
        ftp.connect(host(), int(os.environ.get("PS3_PORT", "21")), timeout=30)
    except OSError as error:
        sys.exit(f"{host()}: {error} (is webMAN MOD's FTP server on?)")
    ftp.login()
    return ftp


def read(ftp, path):
    """The file's bytes, or None when it isn't there"""
    data = io.BytesIO()
    try:
        ftp.retrbinary("RETR " + path, data.write)
    except ftplib.error_perm:
        return None
    return data.getvalue()


def write(ftp, path, data):
    ftp.storbinary("STOR " + path, io.BytesIO(data))


def delete(ftp, path):
    try:
        ftp.delete(path)
        return True
    except ftplib.error_perm:
        return False


def size(ftp, path):
    try:
        return ftp.size(path)
    except ftplib.error_perm:
        return None


# --- boot_plugins.txt --------------------------------------------------------

def plugin_lines(data):
    text = (data or b"").decode("latin1")
    ending = "\r\n" if "\r\n" in text else "\n"
    return text.splitlines(), ending


def keep_copy(path, data):
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    backup = os.path.join(BUILD, f"{os.path.basename(path)}.{stamp}")
    os.makedirs(BUILD, exist_ok=True)
    with open(backup, "wb") as file:
        file.write(data)
    print(f"{path} kept as {os.path.relpath(backup, ROOT)}")


def add_line(ftp, path, entry):
    current = read(ftp, path)
    lines, ending = plugin_lines(current)
    if entry in (line.strip() for line in lines):
        print(f"{path}: already has {entry}")
        return
    if current is not None:
        keep_copy(path, current)
    lines.append(entry)
    write(ftp, path, (ending.join(lines) + ending).encode("latin1"))
    print(f"{path}: added {entry}")


def remove_line(ftp, path, entry):
    current = read(ftp, path)
    if current is None:
        return
    lines, ending = plugin_lines(current)
    kept = [line for line in lines if line.strip() != entry]
    if len(kept) == len(lines):
        print(f"{path}: has no {entry}")
        return
    keep_copy(path, current)
    write(ftp, path, (ending.join(kept) + ending).encode("latin1") if kept else b"")
    print(f"{path}: removed {entry}")


# --- VSH plugin slots (webMAN MOD's PS3MAPI page) ------------------------------

def slots():
    """{slot: file loaded there, or None}"""
    text = re.sub(r"<[^>]*>", " ", web("/vshplugin.ps3mapi"))
    text = re.sub(r"\s+", " ", text).replace(" / ", "/")
    found = {}
    for slot in SLOTS:
        match = re.search(rf"\b{slot} (NULL|\S+ (/dev_\S+))", text)
        if match:
            found[slot] = None if match.group(1) == "NULL" else match.group(2)
    return found


def our_slot(loaded):
    return next((slot for slot, path in loaded.items() if path == PLUGIN), None)


def load():
    loaded = slots()
    if our_slot(loaded) is not None:
        sys.exit(f"{PLUGIN} is already loaded in slot {our_slot(loaded)} (unload it first)")
    free = [slot for slot in SLOTS if slot in loaded and loaded[slot] is None]
    if not free:
        sys.exit("No free VSH plugin slot")
    slot = free[0]
    web(f"/vshplugin.ps3mapi?prx={urllib.parse.quote(PLUGIN)}&load_slot={slot}")
    time.sleep(3)
    if our_slot(slots()) != slot:
        sys.exit(f"{PLUGIN}: not loaded (slot {slot} still empty): the kernel refused it")
    print(f"{PLUGIN}: loaded in slot {slot}")


def unload():
    slot = our_slot(slots())
    if slot is None:
        sys.exit(f"{PLUGIN} isn't loaded")
    web(f"/vshplugin.ps3mapi?unload_slot={slot}")
    time.sleep(3)
    if our_slot(slots()) is not None:
        sys.exit(f"slot {slot}: still loaded")
    print(f"slot {slot}: unloaded")


# --- commands ----------------------------------------------------------------

def install(ftp, signed):
    source = os.path.join(BUILD, "r3patch.sprx" if signed else "r3patch.fake.sprx")
    if not os.path.isfile(source):
        sys.exit(f"{source} is missing: build it first (./build.sh)")
    with open(source, "rb") as file:
        ftp.storbinary("STOR " + PLUGIN, file)
    print(f"{os.path.relpath(source, ROOT)} -> {PLUGIN} ({os.path.getsize(source)} bytes)")
    add_line(ftp, BOOT_PLUGINS, PLUGIN)
    print("Reboot to load it at boot (tools/ps3_comms.py reboot), or load it now (tools/ps3_comms.py load).")


def uninstall(ftp):
    remove_line(ftp, BOOT_PLUGINS, PLUGIN)
    if delete(ftp, PLUGIN):
        print(f"{PLUGIN}: deleted")
    print("A copy loaded right now stays until it's unloaded or the console reboots.")


def install_kernel(ftp):
    source = os.path.join(BUILD, "r3patch_kernel.bin")
    if not os.path.isfile(source):
        sys.exit(f"{source} is missing: build it first (./build.sh)")
    with open(source, "rb") as file:
        ftp.storbinary("STOR " + KERNEL, file)
    print(f"{os.path.relpath(source, ROOT)} -> {KERNEL} ({os.path.getsize(source)} bytes)")
    add_line(ftp, BOOT_KERNEL, KERNEL)
    # Both at once would work (the kernel hook runs first), but would map twice.
    remove_line(ftp, BOOT_PLUGINS, PLUGIN)
    print("Reboot to load it (tools/ps3_comms.py reboot). Cobra reads /dev_usb000/boot_plugins_kernel.txt "
          "instead if that exists. If the console doesn't boot, use recovery mode: Cobra renames "
          f"{BOOT_KERNEL} to .bak there.")


def uninstall_kernel(ftp):
    remove_line(ftp, BOOT_KERNEL, KERNEL)
    if delete(ftp, KERNEL):
        print(f"{KERNEL}: deleted")
    print("The hooks stay in place until the console reboots.")


def rescan(ftp):
    write(ftp, RESCAN, b"")
    print(f"{RESCAN}: created; the plugin picks it up within a few seconds and deletes it")


def fetch_log(ftp):
    data = read(ftp, LOG)
    if data is None:
        sys.exit(f"{LOG}: not there (is the plugin loaded?)")
    os.makedirs(FETCHED, exist_ok=True)
    local = os.path.join(FETCHED, "r3patch.log")
    with open(local, "wb") as file:
        file.write(data)
    sys.stdout.write(data.decode("latin1"))
    print(f"-- saved as {os.path.relpath(local, ROOT)}")


def status(ftp):
    lines, _ending = plugin_lines(read(ftp, BOOT_PLUGINS))
    print(f"{BOOT_PLUGINS}:")
    for line in lines:
        print(f"  {line}{'   <- r3patch' if line.strip() == PLUGIN else ''}")
    lines, _ending = plugin_lines(read(ftp, BOOT_KERNEL))
    print(f"{BOOT_KERNEL}:")
    for line in lines:
        print(f"  {line}{'   <- r3patch (kernel)' if line.strip() == KERNEL else ''}")
    for path in (PLUGIN, KERNEL, LOG, OFF, RESCAN):
        found = size(ftp, path)
        print(f"{path}: {'missing' if found is None else f'{found} bytes'}")
    try:
        names = [os.path.basename(name) for name in ftp.nlst(REPATCH)]
        names = [name for name in names if name not in (".", "..")]
        print(f"{REPATCH}: {', '.join(names) or 'empty'}")
    except ftplib.error_perm:
        print(f"{REPATCH}: missing")
    try:
        slot = our_slot(slots())
        print(f"loaded: {'no' if slot is None else f'slot {slot}'}")
    except (urllib.error.URLError, OSError) as error:
        print(f"loaded: unknown ({error})")


def reboot():
    """A hard reboot through webMAN MOD, then waits until its FTP server answers again"""
    try:
        web("/restart.ps3?hard")
    except (urllib.error.URLError, OSError):
        pass  # webMAN may drop the connection as the console goes down
    print(f"{host()}: rebooting")
    # First until FTP stops answering (the console is going down), then until it answers again
    for going_down, limit in ((True, 60), (False, 240)):
        deadline = time.monotonic() + limit
        while time.monotonic() < deadline:
            try:
                connect().quit()
                answering = True
            except ftplib.all_errors + (SystemExit,):
                answering = False
            if answering != going_down:
                break
            time.sleep(2 if going_down else 5)
        else:
            sys.exit("The console didn't go down within a minute: is webMAN MOD's web server on?"
                     if going_down else "The console didn't answer within 4 minutes: check it")
    print("The console is back.")


def main():
    load_env()
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=("install", "uninstall", "install-kernel", "uninstall-kernel", "load", "unload", "rescan", "log", "status", "reboot"))
    parser.add_argument("--signed", action="store_true", help="install the real-signed container")
    arguments = parser.parse_args()
    if arguments.command == "reboot":
        reboot()
        return
    if arguments.command == "load":
        load()
        return
    if arguments.command == "unload":
        unload()
        return
    ftp = connect()
    try:
        {"install": lambda: install(ftp, arguments.signed), "uninstall": lambda: uninstall(ftp),
         "install-kernel": lambda: install_kernel(ftp), "uninstall-kernel": lambda: uninstall_kernel(ftp),
         "rescan": lambda: rescan(ftp), "log": lambda: fetch_log(ftp), "status": lambda: status(ftp)}[arguments.command]()
    finally:
        ftp.quit()


if __name__ == "__main__":
    main()
