#!/usr/bin/env python3
"""Track CachyOS cachyos-v3 Mesa packages (GL/EGL/GBM/DRI/VA/OpenCL/Vulkan) and checksums."""
import io
import os
from pathlib import Path
import re
import subprocess
import sys
import tarfile
import urllib.request

REPO = "https://mirror.cachyos.org/repo/x86_64_v3/cachyos-v3"
DB_URL = f"{REPO}/cachyos-v3.db"
ROOT = Path(__file__).resolve().parent.parent
SPEC = ROOT / "mesa-cachyos.spec"
SUMS = ROOT / "SHA256SUMS"
DRIVERS = (
    "asahi",
    "broadcom",
    "dzn",
    "freedreno",
    "intel",
    "nouveau",
    "panfrost",
    "powervr",
    "radeon",
    "swrast",
    "virtio",
)
PKGS64 = (
    "mesa",
    "opencl-mesa",
    "vulkan-mesa-implicit-layers",
    *(f"vulkan-{d}" for d in DRIVERS),
)
PKGS32 = (
    "lib32-mesa",
    "lib32-opencl-mesa",
    "lib32-vulkan-mesa-implicit-layers",
    *(f"lib32-vulkan-{d}" for d in DRIVERS),
)
SUFFIX = "x86_64_v3.pkg.tar.zst"
FIELDS = (
    "cachyos_epoch",
    "cachyos_version",
    "cachyos_release",
    "lib32_release",
    "spec_release",
)

EVR_RE = re.compile(r"^(?:(\d+):)?([A-Za-z0-9._+~]+)-([A-Za-z0-9._+~]+)\Z")
SAFE_RE = re.compile(r"^[A-Za-z0-9._+~]+\Z")
SHA256_RE = re.compile(r"^[0-9a-f]{64}\Z")
KEY_RE = re.compile(r"^%([A-Z0-9_]+)%\Z")
ZSTD_MAGIC = b"\x28\xb5\x2f\xfd"


def parse_db(tar_bytes):
    """Parse an uncompressed (or tarfile-supported) pacman sync DB tar archive."""
    db = {}
    with tarfile.open(fileobj=io.BytesIO(tar_bytes), mode="r:*") as archive:
        for member in archive.getmembers():
            if not member.isfile() or not member.name.endswith("/desc"):
                continue
            handle = archive.extractfile(member)
            if handle is None:
                continue
            text = handle.read().decode("utf-8")
            entry = {}
            current_key = None
            for line in text.splitlines():
                if not line:
                    current_key = None
                    continue
                match = KEY_RE.fullmatch(line)
                if match:
                    current_key = match.group(1)
                    continue
                if current_key is not None and current_key not in entry:
                    entry[current_key] = line
            name = entry.get("NAME")
            if not name:
                raise ValueError(f"DB entry {member.name!r} missing %NAME%")
            db[name] = entry
    return db


def split_evr(value):
    """Split an Arch package version string into (epoch, version, release)."""
    match = EVR_RE.fullmatch(str(value))
    if not match:
        raise ValueError(f"Unsupported version string: {value!r}")
    epoch, version, release = match.groups()
    return (epoch or "0", version, release)


def collect(db):
    """Validate required 64-bit and lib32 packages and extract EVRs and checksums."""
    sums = {}
    results = []
    for packages, expected_base in ((PKGS64, "mesa"), (PKGS32, "lib32-mesa")):
        group_version = None
        group_evr = None
        for name in packages:
            if name not in db:
                raise ValueError(f"Missing package in CachyOS DB: {name}")
            entry = db[name]
            base = entry.get("BASE")
            if base != expected_base:
                raise ValueError(
                    f"Unexpected BASE for {name}: {base!r} (expected {expected_base!r})"
                )
            version_str = entry.get("VERSION", "")
            evr = split_evr(version_str)
            if group_version is None:
                group_version = version_str
                group_evr = evr
            elif version_str != group_version:
                raise ValueError(
                    f"Mixed versions in {expected_base} group: {name} has {version_str!r}, expected {group_version!r}"
                )
            expected_filename = f"{name}-{version_str}-{SUFFIX}"
            filename = entry.get("FILENAME")
            if filename != expected_filename:
                raise ValueError(
                    f"Unexpected FILENAME for {name}: {filename!r} (expected {expected_filename!r})"
                )
            sha256 = entry.get("SHA256SUM", "")
            if not SHA256_RE.fullmatch(sha256):
                raise ValueError(f"Invalid SHA256SUM for {name}: {sha256!r}")
            sums[filename] = sha256
        results.append(group_evr)
    return results[0], results[1], sums


def format_sums(sums):
    return "".join(f"{sums[name]}  {name}\n" for name in sorted(sums))


def vercmp(a, b):
    if not SAFE_RE.fullmatch(a) or not SAFE_RE.fullmatch(b):
        raise ValueError(f"Unsafe version value for vercmp: {a!r}, {b!r}")
    expression = '%%{lua:print(rpm.vercmp("%s", "%s"))}' % (a, b)
    return int(subprocess.check_output(["rpm", "--eval", expression], text=True))


def _read_spec_fields(spec_text):
    values = {}
    for field in FIELDS:
        matches = re.findall(rf"^%global {field} (\S+)$", spec_text, re.M)
        if len(matches) != 1:
            raise ValueError(f"Expected exactly one %global {field} in spec")
        value = matches[0]
        if field in ("cachyos_epoch", "spec_release"):
            if not value.isdecimal():
                raise ValueError(f"Expected integer for {field}: {value!r}")
        elif not SAFE_RE.fullmatch(value):
            raise ValueError(f"Unsupported spec value for {field}: {value!r}")
        values[field] = value
    return values


def _set_spec_fields(spec_text, updates):
    for field, value in updates.items():
        spec_text = re.sub(
            rf"^%global {field} \S+$",
            f"%global {field} {value}",
            spec_text,
            count=1,
            flags=re.M,
        )
    return spec_text


def plan(spec_text, sums_text, db):
    """Compute updated spec and SHA256SUMS contents from a parsed repo DB."""
    evr64, evr32, sums = collect(db)
    if (evr64[0], evr64[1]) != (evr32[0], evr32[1]):
        return (
            spec_text,
            sums_text,
            False,
            f"lib32 lags behind 64-bit (64-bit {evr64[0]}:{evr64[1]}-{evr64[2]}, "
            f"lib32 {evr32[0]}:{evr32[1]}-{evr32[2]}); waiting",
        )

    old = _read_spec_fields(spec_text)
    new_epoch, new_version, new_rel64 = evr64
    new_rel32 = evr32[2]

    cmp = (int(new_epoch) > int(old["cachyos_epoch"])) - (
        int(new_epoch) < int(old["cachyos_epoch"])
    )
    if not cmp:
        cmp = (
            vercmp(new_version, old["cachyos_version"])
            or vercmp(new_rel64, old["cachyos_release"])
            or vercmp(new_rel32, old["lib32_release"])
        )

    new_sums = format_sums(sums)
    tracked_str = (
        f"{old['cachyos_epoch']}:{old['cachyos_version']}-"
        f"{old['cachyos_release']}/{old['lib32_release']} (spec {old['spec_release']})"
    )
    upstream_str = f"{new_epoch}:{new_version}-{new_rel64}/{new_rel32}"

    if cmp > 0:
        new_spec = _set_spec_fields(
            spec_text,
            {
                "cachyos_epoch": new_epoch,
                "cachyos_version": new_version,
                "cachyos_release": new_rel64,
                "lib32_release": new_rel32,
                "spec_release": "1",
            },
        )
        return (
            new_spec,
            new_sums,
            True,
            f"Updated CachyOS Mesa Vulkan: {tracked_str} -> {upstream_str} (spec 1)",
        )

    if cmp < 0:
        return (
            spec_text,
            sums_text,
            False,
            f"Warning: upstream {upstream_str} is older than tracked {tracked_str}; leaving unchanged",
        )

    if not sums_text.strip():
        return (
            spec_text,
            new_sums,
            True,
            f"Bootstrapped SHA256SUMS for {tracked_str}",
        )

    if sums_text != new_sums:
        next_spec_release = str(int(old["spec_release"]) + 1)
        new_spec = _set_spec_fields(spec_text, {"spec_release": next_spec_release})
        return (
            new_spec,
            new_sums,
            True,
            f"Checksums changed for {upstream_str}; bumped spec_release to {next_spec_release}",
        )

    return (
        spec_text,
        sums_text,
        False,
        f"Up to date: {upstream_str}; tracked: {tracked_str}",
    )


def main():
    request = urllib.request.Request(
        DB_URL, headers={"User-Agent": "cachyos-mesa-vulkan-updater/1.0"}
    )
    with urllib.request.urlopen(request, timeout=60) as response:
        raw = response.read()
    if raw.startswith(ZSTD_MAGIC):
        tar_bytes = subprocess.run(
            ["zstd", "-dc"], input=raw, capture_output=True, check=True
        ).stdout
    else:
        tar_bytes = raw

    db = parse_db(tar_bytes)
    spec_text = SPEC.read_text()
    sums_text = SUMS.read_text() if SUMS.exists() else ""
    new_spec, new_sums, changed, message = plan(spec_text, sums_text, db)
    print(message)
    if changed:
        if new_spec != spec_text:
            SPEC.write_text(new_spec)
        if new_sums != sums_text:
            SUMS.write_text(new_sums)
    if os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a") as output:
            print(f"changed={str(changed).lower()}", file=output)


if __name__ == "__main__":
    try:
        main()
    except (
        OSError,
        ValueError,
        KeyError,
        tarfile.TarError,
        subprocess.CalledProcessError,
    ) as error:
        print(f"Update failed: {error}", file=sys.stderr)
        sys.exit(1)
