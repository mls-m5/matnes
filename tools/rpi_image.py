#!/usr/bin/env python3
"""Prepared Raspberry Pi SD cards that boot straight into matnes (PI4).

  rpi_image.py image  --deb matnes_V_arm64.deb [--image URL|FILE] --out DIR
  rpi_image.py sdcard BOOT_DIR --payload matnes-V-rpi-boot.zip

`image` takes the official Raspberry Pi OS Lite arm64 image (newest by
default), resolves the libraries matnes needs that the image lacks (from the
image's own apt sources, checked against its dpkg status read with debugfs),
and writes them with matnes, a cloud-init user-data, start/first-boot scripts,
matnes.conf and a roms folder into the FAT boot partition with mtools. No
root, no loop mounts: the root partition is only read. It writes
matnes-V-rpi-arm64.img.xz and the boot payload as matnes-V-rpi-boot.zip.

`sdcard` copies such a payload onto the boot partition of a card already
flashed with Raspberry Pi OS Lite (trixie), e.g. /media/$USER/bootfs or a
Windows drive letter. See docs/raspberry-pi.md.
"""
import argparse
import gzip
import hashlib
import io
import lzma
import os
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
PAYLOAD_SOURCES = HERE.parent / "packaging" / "rpi"
LITE_INDEX = "https://downloads.raspberrypi.com/raspios_lite_arm64/images/"
# Not pulled in by the Depends chain of libgles2/libsdl2 but needed to draw
# with KMS/DRM: the Mesa EGL vendor and the V3D/VC4 drivers.
# SDL dlopens libEGL.so.1 and libasound.so.2, so nothing links them.
EXTRA_PACKAGES = ["libegl1", "libegl-mesa0", "libgl1-mesa-dri", "libgbm1", "libasound2t64",
                  "plymouth", "fontconfig"]  # Boot splash (script plugin; our theme in packaging/rpi/plymouth).
# Quiet boot with the splash: no kernel or systemd text, no blinking cursor;
# plymouth ignores the serial console (console=serial0 is in the stock line).
QUIET_BOOT = ["quiet", "splash", "loglevel=3", "logo.nologo", "vt.global_cursor_default=0",
              "plymouth.ignore-serial-consoles", "systemd.show_status=false"]


def log(*parts):
    print("rpi_image:", *parts, file=sys.stderr, flush=True)


def fetch(url, path=None):
    with urllib.request.urlopen(url, timeout=120) as response:
        if path is None:
            return response.read()
        with open(path, "wb") as out:
            shutil.copyfileobj(response, out)
    return None


# ---- Debian versions (dpkg's ordering) -------------------------------------

def _order(c):
    if c.isdigit():
        return 0
    if c.isalpha():
        return ord(c)
    if c == "~":
        return -1
    return ord(c) + 256


def _verrevcmp(a, b):
    """dpkg's verrevcmp: non-digit runs by _order, digit runs numerically."""
    i = j = 0
    while i < len(a) or j < len(b):
        first_diff = 0
        while (i < len(a) and not a[i].isdigit()) or (j < len(b) and not b[j].isdigit()):
            ac = _order(a[i]) if i < len(a) else 0
            bc = _order(b[j]) if j < len(b) else 0
            if ac != bc:
                return ac - bc
            i += 1
            j += 1
        while i < len(a) and a[i] == "0":
            i += 1
        while j < len(b) and b[j] == "0":
            j += 1
        while i < len(a) and a[i].isdigit() and j < len(b) and b[j].isdigit():
            if not first_diff:
                first_diff = ord(a[i]) - ord(b[j])
            i += 1
            j += 1
        if i < len(a) and a[i].isdigit():
            return 1
        if j < len(b) and b[j].isdigit():
            return -1
        if first_diff:
            return first_diff
    return 0


def compare_versions(a, b):
    def split(v):
        epoch, rest = v.split(":", 1) if ":" in v else ("0", v)
        upstream, revision = rest.rsplit("-", 1) if "-" in rest else (rest, "")
        return int(epoch), upstream, revision
    ea, ua, ra = split(a)
    eb, ub, rb = split(b)
    if ea != eb:
        return ea - eb
    return _verrevcmp(ua, ub) or _verrevcmp(ra, rb)


def satisfies(version, relation, wanted):
    if not relation:
        return True
    c = compare_versions(version, wanted)
    return {"<<": c < 0, "<=": c <= 0, "=": c == 0, ">=": c >= 0, ">>": c > 0}[relation]


# ---- Package metadata ------------------------------------------------------

def parse_stanzas(text):
    for block in text.split("\n\n"):
        fields, key = {}, None
        for line in block.splitlines():
            if line.startswith((" ", "\t")) and key:
                fields[key] += "\n" + line
            elif ":" in line:
                key, _, value = line.partition(":")
                fields[key] = value.strip()
        if "Package" in fields:
            yield fields


def parse_relations(text):
    """'a (>= 1) | b, c:any' -> [[('a','>=','1'), ('b',None,None)], [('c',None,None)]]"""
    groups = []
    for group in filter(None, (g.strip() for g in (text or "").split(","))):
        alternatives = []
        for alt in group.split("|"):
            m = re.match(r"\s*([^\s(:\[]+)(?::\S+)?\s*(?:\(\s*([<>=]+)\s*([^)\s]+)\s*\))?", alt)
            if m:
                alternatives.append((m.group(1), m.group(2), m.group(3)))
        groups.append(alternatives)
    return groups


class Repositories:
    """Candidate packages from the image's apt sources (arm64 and all)."""

    def __init__(self, sources):
        self.candidates = {}  # name -> [fields]
        self.provides = {}    # virtual name -> [fields]
        for base, suite, components in sources:
            for component in components:
                folder = f"{base.rstrip('/')}/dists/{suite}/{component}/binary-arm64/"
                text = None
                for name, unpack in (("Packages.xz", lzma.decompress), ("Packages.gz", gzip.decompress),
                                     ("Packages", lambda data: data)):
                    try:
                        text = unpack(fetch(folder + name)).decode("utf-8", "replace")
                        break
                    except Exception:  # Not offered in this format; try the next.
                        continue
                if text is None:
                    log(f"skipped {folder}: no package index")
                    continue
                count = 0
                for fields in parse_stanzas(text):
                    fields["_base"] = base
                    self.candidates.setdefault(fields["Package"], []).append(fields)
                    for name, _, _ in (a for g in parse_relations(fields.get("Provides")) for a in g):
                        self.provides.setdefault(name, []).append(fields)
                    count += 1
                log(f"{count} packages from {suite}/{component} at {base}")

    def best(self, name, relation=None, wanted=None):
        options = [f for f in self.candidates.get(name, []) if satisfies(f["Version"], relation, wanted)]
        return max(options, key=lambda f: _VersionKey(f["Version"]), default=None)


class _VersionKey:
    def __init__(self, version):
        self.version = version

    def __lt__(self, other):
        return compare_versions(self.version, other.version) < 0


def installed_packages(status_text):
    installed, provided = {}, {}
    for fields in parse_stanzas(status_text):
        if "install ok installed" not in fields.get("Status", ""):
            continue
        installed[fields["Package"]] = fields["Version"]
        for name, _, version in (a for g in parse_relations(fields.get("Provides")) for a in g):
            provided.setdefault(name, []).append(version or fields["Version"])
    return installed, provided


def deb_control(path):
    """The control fields of a .deb (ar archive with control.tar.*)."""
    data = Path(path).read_bytes()
    assert data.startswith(b"!<arch>\n"), f"{path} is not a .deb"
    at = 8
    while at < len(data):
        name = data[at:at + 16].decode().strip().rstrip("/")
        size = int(data[at + 48:at + 58].decode().strip())
        body = data[at + 60:at + 60 + size]
        if name.startswith("control.tar"):
            with tarfile.open(fileobj=io.BytesIO(body)) as tar:
                member = next(m for m in tar.getmembers() if m.name.lstrip("./") == "control")
                return next(parse_stanzas(tar.extractfile(member).read().decode()))
        at += 60 + size + (size & 1)
    raise ValueError(f"{path} has no control file")


def resolve(roots, installed, provided, repos):
    """Packages to add (name -> fields) so every dependency of `roots` holds."""
    chosen = {}

    def present(name, relation, wanted):
        if name in chosen:
            return satisfies(chosen[name]["Version"], relation, wanted)
        if name in installed and satisfies(installed[name], relation, wanted):
            return True
        if not relation:  # Virtual packages satisfy unversioned dependencies.
            if name in provided or any(p["Package"] in chosen for p in repos.provides.get(name, [])):
                return True
        return any(satisfies(v, relation, wanted) for v in provided.get(name, []) if v)

    queue = [[(name, None, None)] for name in roots]
    while queue:
        group = queue.pop(0)
        if any(present(*alt) for alt in group):
            continue
        pick = None
        for name, relation, wanted in group:
            pick = repos.best(name, relation, wanted)
            if pick is None and not relation:
                providers = repos.provides.get(name, [])
                pick = next((p for p in providers if p["Package"] in installed), providers[0] if providers else None)
            if pick:
                break
        if pick is None:
            raise RuntimeError(f"cannot satisfy {group}")
        chosen[pick["Package"]] = pick
        for field in ("Pre-Depends", "Depends"):
            queue.extend(parse_relations(pick.get(field)))
    # Every chosen package's dependencies hold in the final state.
    for fields in chosen.values():
        for field in ("Pre-Depends", "Depends"):
            for group in parse_relations(fields.get(field)):
                if not any(present(*alt) for alt in group):
                    raise RuntimeError(f"{fields['Package']}: unresolved {group}")
    return chosen


def apt_sources(text):
    """deb822 .sources text -> [(base URL, suite, ["main"])]"""
    out = []
    for block in text.split("\n\n"):
        fields = {}
        for line in block.splitlines():
            if ":" in line and not line.startswith((" ", "\t", "#")):
                key, _, value = line.partition(":")
                fields[key.strip()] = value.split()
        if "deb" not in fields.get("Types", []) or "main" not in fields.get("Components", []):
            continue
        for base in fields.get("URIs", []):
            for suite in fields.get("Suites", []):
                out.append((base, suite, ["main"]))
    return out


# ---- Images ----------------------------------------------------------------

def partitions(image):
    with open(image, "rb") as f:
        mbr = f.read(512)
    out = []
    for i in range(4):
        entry = mbr[446 + 16 * i: 462 + 16 * i]
        kind, (start, count) = entry[4], struct.unpack("<II", entry[8:16])
        if kind:
            out.append((kind, start * 512, count * 512))
    return out


def debugfs_cat(image, offset, path):
    result = subprocess.run(["debugfs", "-R", f"cat {path}", f"{image}?offset={offset}"],
                            capture_output=True, check=True)
    return result.stdout.decode("utf-8", "replace")


def newest_lite_image():
    index = fetch(LITE_INDEX).decode()
    for folder in sorted(set(re.findall(r'href="(raspios_lite_arm64-[0-9-]+)/"', index)), reverse=True):
        page = fetch(f"{LITE_INDEX}{folder}/").decode()
        names = [n for n in re.findall(r'href="([^"/]+\.img\.xz)"', page)]
        if names:
            return f"{LITE_INDEX}{folder}/{names[0]}"
    raise RuntimeError("no Raspberry Pi OS Lite arm64 image found")


def verify_binaries(image, rootfs_offset, debs, work, matnes_deb):
    """Run matnes' programs under qemu-aarch64 against the image's libraries
    plus the added packages, with LD_BIND_NOW=1: every symbol of every linked
    library (SDL2, GLES, libstdc++ ...) must resolve, as on the Pi."""
    qemu = shutil.which("qemu-aarch64-static") or shutil.which("qemu-aarch64")
    if not qemu:
        log("qemu-aarch64 not found: the programs were not run against the image's libraries")
        return False
    sysroot = work / "sysroot"
    (sysroot / "usr" / "lib").mkdir(parents=True)
    subprocess.run(["debugfs", "-R", f"rdump /usr/lib/aarch64-linux-gnu {sysroot / 'usr' / 'lib'}",
                    f"{image}?offset={rootfs_offset}"], check=True, capture_output=True)
    (sysroot / "lib").symlink_to("usr/lib")  # Debian's merged /usr.
    # The program interpreter /lib/ld-linux-aarch64.so.1, as on the Pi.
    (sysroot / "usr" / "lib" / "ld-linux-aarch64.so.1").symlink_to("aarch64-linux-gnu/ld-linux-aarch64.so.1")
    for deb in debs:
        subprocess.run(["dpkg-deb", "-x", str(deb), str(sysroot)], check=True)
    # Loaded at run time (dlopen), so running the programs does not prove them.
    libdir = sysroot / "usr" / "lib" / "aarch64-linux-gnu"
    for needed in ("libEGL.so.1", "libEGL_mesa.so.0", "libgbm.so.1", "libasound.so.2"):
        if not (libdir / needed).exists():
            raise RuntimeError(f"{needed} is missing from the image (SDL loads it at run time: no picture or no sound)")
    if not (sysroot / "usr" / "share" / "glvnd" / "egl_vendor.d" / "50_mesa.json").exists():
        # Only the added packages' /usr/share is unpacked here, not the image's own.
        log("note: 50_mesa.json is not in the added packages (fine if the image already has libegl-mesa0)")
    if not list(libdir.glob("dri/*_dri.so")) and not list(libdir.glob("libgallium*.so")):
        raise RuntimeError("no Mesa DRI driver in the image")
    log("found libEGL, Mesa's EGL library, GBM and the DRI drivers")
    programs = [line.split()[-1].lstrip(".") for line in subprocess.run(
        ["dpkg-deb", "-c", str(matnes_deb)], check=True, capture_output=True, text=True).stdout.splitlines()
        if line.split()[-1].startswith("./usr/bin/")]
    env = dict(os.environ, LD_BIND_NOW="1", QEMU_LD_PREFIX=str(sysroot))
    checked = 0
    for program in programs:
        path = sysroot / program.lstrip("/")
        if not path.is_file() or path.is_symlink() or path.read_bytes()[:4] != b"\x7fELF":
            continue  # matnes-autostart is a shell script.
        result = subprocess.run([qemu, "-L", str(sysroot), str(path), "--version"], env=env,
                                capture_output=True, text=True, timeout=120)
        if result.returncode != 0:
            raise RuntimeError(f"{program} does not run against the image's libraries:\n{result.stdout}{result.stderr}")
        log(f"ran {program} under qemu with the image's libraries: {result.stdout.strip().splitlines()[0]}")
        checked += 1
    return checked > 0


def mtools(*args, check=True):
    env = dict(os.environ, MTOOLS_SKIP_CHECK="1")
    return subprocess.run(list(args), check=check, env=env, capture_output=True, text=True)


def password_hash(password):
    return subprocess.run(["openssl", "passwd", "-6", "-stdin"], input=password, capture_output=True,
                          text=True, check=True).stdout.strip()


def build_payload(directory, debs, user, password):
    """The files added to the boot partition, laid out as on the partition."""
    matnes_dir = directory / "matnes"
    (matnes_dir / "debs").mkdir(parents=True)
    for deb in debs:
        shutil.copy(deb, matnes_dir / "debs" / Path(deb).name)
    for name in ("firstboot.sh", "start.sh", "prestart.sh", "matnes.service.in", "matnes.conf"):
        shutil.copy(PAYLOAD_SOURCES / name, matnes_dir / name)
    shutil.copytree(PAYLOAD_SOURCES / "plymouth", matnes_dir / "plymouth")
    (directory / "roms").mkdir()
    shutil.copy(PAYLOAD_SOURCES / "roms-README.txt", directory / "roms" / "README.txt")
    user_data = (PAYLOAD_SOURCES / "user-data.in").read_text()
    user_data = user_data.replace("@USER@", user).replace("@PASSWORD_HASH@", password_hash(password))
    (directory / "user-data").write_text(user_data)
    shutil.copy(PAYLOAD_SOURCES / "meta-data", directory / "meta-data")


def patch_cmdline(text, hdmi, quiet=True):
    words = text.split()
    words = [w for w in words if not w.startswith("video=HDMI-A-1:") and w not in QUIET_BOOT
             and not w.startswith("loglevel=")]
    # Kernel and boot messages to tty3 (Ctrl+Alt+F3), never over the game on tty1.
    words = [("console=tty3" if quiet else "console=tty1") if w in ("console=tty1", "console=tty3") else w
             for w in words]
    if quiet:
        words += QUIET_BOOT
    if hdmi:
        words.append(f"video=HDMI-A-1:{hdmi}")
    return " ".join(words) + "\n"


def patch_config(text, quiet=True):
    """config.txt: no rainbow square at power on (disable_splash=1, in [all])."""
    block = ["# matnes: quiet boot", "[all]", "disable_splash=1"]
    lines = text.splitlines()
    while "# matnes: quiet boot" in lines:  # Our earlier block (marker, [all], setting).
        at = lines.index("# matnes: quiet boot")
        end = at + 1
        while end < len(lines) and end < at + 3 and lines[end].strip() == block[end - at]:
            end += 1
        del lines[at:end]
    while lines and not lines[-1].strip():
        lines.pop()
    if quiet:
        lines += [""] + block
    return "\n".join(lines) + "\n"


def command_image(args):
    work = Path(tempfile.mkdtemp(prefix="matnes-rpi-", dir=args.work))
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    try:
        control = deb_control(args.deb)
        version = control["Version"]
        assert control["Architecture"] == "arm64", "the .deb must be arm64"

        source = args.image or newest_lite_image()
        if re.match(r"https?://", source):
            log(f"downloading {source}")
            fetch(source, work / "lite.img.xz")
            expected = fetch(source + ".sha256").decode().split()[0]
            actual = hashlib.sha256((work / "lite.img.xz").read_bytes()).hexdigest()
            if actual != expected:
                raise RuntimeError(f"image checksum mismatch: {actual} != {expected}")
            source = work / "lite.img.xz"
        image = work / "matnes.img"
        log(f"unpacking {source}")
        with lzma.open(source) if str(source).endswith(".xz") else open(source, "rb") as src, open(image, "wb") as dst:
            shutil.copyfileobj(src, dst, 16 << 20)

        parts = partitions(image)
        boot = next(p for p in parts if p[0] in (0x0b, 0x0c, 0x0e))
        rootfs = next(p for p in parts if p[0] == 0x83)
        status = debugfs_cat(image, rootfs[1], "/var/lib/dpkg/status")
        release = debugfs_cat(image, rootfs[1], "/usr/lib/os-release")
        log(release.splitlines()[0] if release else "unknown OS")
        sources = []
        for name in ("debian.sources", "raspi.sources"):
            sources += apt_sources(debugfs_cat(image, rootfs[1], f"/etc/apt/sources.list.d/{name}"))
        installed, provided = installed_packages(status)
        log(f"{len(installed)} packages installed in the image")

        repos = Repositories(sources)
        roots = [g[0][0] for g in parse_relations(control.get("Depends"))] + EXTRA_PACKAGES
        chosen = resolve(roots, installed, provided, repos)
        debs = [Path(args.deb)]
        (work / "debs").mkdir()
        total = 0
        for name, fields in sorted(chosen.items()):
            target = work / "debs" / Path(fields["Filename"]).name
            fetch(f"{fields['_base'].rstrip('/')}/{fields['Filename']}", target)
            digest = hashlib.sha256(target.read_bytes()).hexdigest()
            if digest != fields["SHA256"]:
                raise RuntimeError(f"{target.name}: checksum mismatch")
            total += target.stat().st_size
            debs.append(target)
            log(f"  + {name} {fields['Version']}")
        log(f"{len(chosen)} library packages, {total >> 20} MiB")
        if args.verify != "off":
            ok = verify_binaries(image, rootfs[1], debs, work, args.deb)
            if not ok and args.verify == "on":
                raise RuntimeError("--verify on: the programs could not be run (qemu-aarch64 missing?)")

        payload = work / "payload"
        payload.mkdir()
        build_payload(payload, debs, args.user, args.password)
        (payload / "matnes" / "packages.txt").write_text(
            "".join(f"{n} {f['Version']}\n" for n, f in sorted(chosen.items())))

        target = f"{image}@@{boot[1]}"
        cmdline = mtools("mtype", "-i", target, "::/cmdline.txt").stdout
        (work / "cmdline.txt").write_text(patch_cmdline(cmdline, args.hdmi, args.splash))
        config = mtools("mtype", "-i", target, "::/config.txt").stdout
        (work / "config.txt").write_text(patch_config(config, args.splash))
        mtools("mcopy", "-i", target, "-s", "-o", str(payload / "matnes"), str(payload / "roms"), "::/")
        for name in ("user-data", "meta-data"):
            mtools("mcopy", "-i", target, "-o", str(payload / name), f"::/{name}")
        mtools("mcopy", "-i", target, "-o", str(work / "cmdline.txt"), "::/cmdline.txt")
        mtools("mcopy", "-i", target, "-o", str(work / "config.txt"), "::/config.txt")
        log(mtools("mdir", "-i", target, "-/", "::/matnes").stdout.strip().splitlines()[-2])

        # The payload also as a zip for tools/pi-sdcard.sh (cmdline is patched there).
        with zipfile.ZipFile(out / f"matnes-{version}-rpi-boot.zip", "w", zipfile.ZIP_DEFLATED) as z:
            for path in sorted(payload.rglob("*")):
                if path.is_file():
                    z.write(path, path.relative_to(payload).as_posix())
        log("compressing the image")
        result = out / f"matnes-{version}-rpi-arm64.img.xz"
        with open(result, "wb") as dst:
            subprocess.run(["xz", "-T0", "-6", "-c", str(image)], stdout=dst, check=True)
        print(result)
        print(out / f"matnes-{version}-rpi-boot.zip")
    finally:
        if not args.keep:
            shutil.rmtree(work, ignore_errors=True)
        else:
            log(f"kept {work}")


def command_sdcard(args):
    boot = Path(args.boot)
    if not (boot / "cmdline.txt").is_file() or not (boot / "config.txt").is_file():
        raise SystemExit(f"{boot} does not look like a Raspberry Pi boot partition (no cmdline.txt/config.txt)")
    if not (boot / "user-data").exists() and not (boot / "meta-data").exists():
        log("warning: no cloud-init files on the card; matnes needs Raspberry Pi OS trixie or later")
    with zipfile.ZipFile(args.payload) as z:
        for info in z.infolist():
            if info.is_dir():
                continue
            target = boot / info.filename
            if info.filename.startswith("roms/") and target.exists():
                continue  # Keep the player's games and notes.
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(z.read(info))
    if args.user != "matnes" or args.password != "matnes":
        text = (boot / "user-data").read_text()
        text = re.sub(r"(?m)^(  - name: )\S+", rf"\g<1>{args.user}", text, count=1)
        text = re.sub(r'passwd: "[^"]*"', f'passwd: "{password_hash(args.password)}"', text)
        text = re.sub(r"(firstboot\.sh, )\S+\]", rf"\g<1>{args.user}]", text)
        (boot / "user-data").write_text(text)
    cmdline = boot / "cmdline.txt"
    cmdline.write_text(patch_cmdline(cmdline.read_text(), args.hdmi, args.splash))
    config = boot / "config.txt"
    config.write_text(patch_config(config.read_text(), args.splash))
    print(f"matnes is on {boot}: put the card in the Pi; the first start installs it and restarts.")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    image = sub.add_parser("image", help="build matnes-V-rpi-arm64.img.xz and the boot payload zip")
    image.add_argument("--deb", required=True, help="matnes_VERSION_arm64.deb")
    image.add_argument("--image", help="Raspberry Pi OS Lite arm64 .img.xz URL or file (default: newest)")
    image.add_argument("--out", default=".", help="output folder")
    image.add_argument("--work", help="folder for temporary files (needs about 4 GB)")
    image.add_argument("--keep", action="store_true", help="keep the temporary files")
    image.add_argument("--verify", choices=["auto", "on", "off"], default="auto",
                       help="run the .deb's programs under qemu-aarch64 against the image's libraries "
                            "(auto: when qemu is installed)")
    card = sub.add_parser("sdcard", help="put the payload on a flashed card's boot partition")
    card.add_argument("boot", help="the mounted boot partition (bootfs), e.g. /media/$USER/bootfs or E:\\")
    card.add_argument("--payload", required=True, help="matnes-VERSION-rpi-boot.zip")
    for p in (image, card):
        p.add_argument("--user", default="matnes", help="login name (default matnes)")
        p.add_argument("--password", default="matnes", help="password (default matnes; SSH stays off)")
        p.add_argument("--hdmi", default="1920x1080@60",
                       help="HDMI mode for the console and kmsdrm, e.g. 1280x720@60; '' keeps the TV's choice")
        p.add_argument("--splash", choices=["on", "off"], default="on",
                       help="quiet boot with the matnes splash (off: the usual boot text)")
    args = parser.parse_args()
    args.splash = args.splash == "on"
    {"image": command_image, "sdcard": command_sdcard}[args.command](args)


if __name__ == "__main__":
    main()
