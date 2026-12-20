"""Build the signed SWD installer and Zigbee update in an nRF Connect SDK terminal."""

import argparse
import hashlib
import json
import struct
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from filelock import FileLock
from intelhex import IntelHex


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--key", type=Path, default=Path(".keys/door.pem"))
    args = parser.parse_args()
    root = Path(__file__).resolve().parent
    key = args.key.resolve(strict=True)
    dist = root / "dist"
    dist.mkdir(exist_ok=True)
    with FileLock(dist / ".build.lock"):
        build_firmware(root, key, dist)


def build_firmware(root, key, dist):
    fields = dict(line.split(" = ", 1) for line in (root / "VERSION").read_text().splitlines() if " = " in line)
    parts = [int(fields[name]) for name in ("VERSION_MAJOR", "VERSION_MINOR", "PATCHLEVEL", "VERSION_TWEAK")]
    file_version = int.from_bytes(bytes(parts), "big")
    version = ".".join(str(n) for n in parts[:3])
    if parts[3]:
        version += f"+{parts[3]}"
    build = root / "build"
    subprocess.run([
        "west", "build", "--sysbuild", "-b", "bath_door_e73/nrf52840", "-d", str(build), str(root), "--",
        f"-DBOARD_ROOT={root}", f"-DZEPHYR_EXTRA_MODULES={root}/deps/ncs-zigbee",
        f'-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE="{key}"',
        f'-D{root.name}_CONFIG_MCUBOOT_IMGTOOL_SIGN_VERSION="{version}"',
    ], cwd=root, check=True)

    app = build / root.name / "zephyr"
    mcuboot = Path(subprocess.check_output(["west", "list", "mcuboot", "-f", "{abspath}"], text=True).strip())
    signed = app / "zephyr.signed.bin"
    subprocess.run([sys.executable, str(mcuboot / "scripts/imgtool.py"), "verify", "-k", str(key),
                    str(signed)], check=True)
    package = build / f"FFF1-4244-{file_version:08X}-BathDoor-E73.zigbee"
    data = package.read_bytes()
    magic, _, _, _, manufacturer, image_type, actual_version = struct.unpack_from("<I5HI", data)
    if (magic, manufacturer, image_type, actual_version) != (0x0BEEF11E, 0xFFF1, 0x4244, file_version):
        raise ValueError("Unexpected Zigbee OTA header.")
    if not data.endswith(signed.read_bytes()):
        raise ValueError("The OTA package does not contain the verified signed image.")

    boot = IntelHex(str(build / "mcuboot/zephyr/zephyr.hex"))
    primary = IntelHex(str(app / "zephyr.signed.hex"))
    if boot.minaddr() != 0 or boot.maxaddr() >= 0x10000 or primary.minaddr() != 0x10000 or primary.maxaddr() >= 0x80000:
        raise ValueError("The installer extends outside its reserved flash partitions.")
    primary.start_addr = None
    boot.merge(primary)
    entry = {"manufacturerCode": manufacturer, "imageType": image_type, "modelId": "BathDoor-E73",
             "fileVersion": file_version, "fileSize": len(data), "url": package.name,
             "sha512": hashlib.sha512(data).hexdigest()}
    # Keep each published checksum tied to its release even after "latest" moves.
    release_url = f"https://github.com/elmaranin-sh/bathroom-door/releases/download/v{version}/{package.name}"
    indexes = {
        "index.json": entry,
        "zha-index.json": {**entry, "path": package.name},
        "release/index.json": {**entry, "url": release_url},
    }
    (dist / "release").mkdir(exist_ok=True)
    with TemporaryDirectory(dir=dist) as temp:
        staging = Path(temp)
        boot.write_hex_file(str(staging / "install.hex"))
        (staging / package.name).write_bytes(data)
        (staging / "release").mkdir()
        for name, metadata in indexes.items():
            (staging / name).write_text(json.dumps([metadata], indent=2) + "\n")
        for name in ("install.hex", package.name, *indexes):
            (staging / name).replace(dist / name)
    for old in dist.glob("FFF1-4244-*-BathDoor-E73.zigbee"):
        if old.name != package.name:
            old.unlink()
    print(f"Firmware {version} is ready in {dist}")


if __name__ == "__main__":
    main()
