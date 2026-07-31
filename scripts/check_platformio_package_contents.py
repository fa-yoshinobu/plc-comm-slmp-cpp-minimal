#!/usr/bin/env python3
"""Pack and inspect the PlatformIO consumer artifact."""

from __future__ import annotations

import shutil
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
REQUIRED = {
    "LICENSE",
    "README.md",
    "library.json",
    "library.properties",
    "src/slmp_arduino_transport.h",
    "src/slmp_error_codes.cpp",
    "src/slmp_error_codes.h",
    "src/slmp_high_level.cpp",
    "src/slmp_high_level.h",
    "src/slmp_minimal.h",
    "src/slmp_minimal.cpp",
    "src/slmp_utility.h",
    "examples/README.md",
    "examples/esp32_devkitc_high_level/esp32_devkitc_high_level.cpp",
    "examples/esp32_devkitc_low_level/esp32_devkitc_low_level.cpp",
    "examples/esp32_devkitc_polling_reconnect/esp32_devkitc_polling_reconnect.cpp",
    "examples/high_level_snapshot/high_level_snapshot.cpp",
    "examples/high_level_snapshot/platformio.ini",
    "examples/wiznet_w6300_evb_pico2_polling_reconnect/wiznet_w6300_evb_pico2_polling_reconnect.cpp",
}
FORBIDDEN_PREFIXES = (
    ".codex/",
    ".github/",
    ".pio/",
    ".tools/",
    "build/",
    "build_win/",
    "docsrc/",
    "docs/",
    "internal_docs/",
    "release-artifacts/",
    "scripts/",
    "tests/",
    "tools/",
)
FORBIDDEN_NAMES = {
    ".env",
    ".gitattributes",
    ".gitignore",
    "AGENTS.md",
    "TODO.md",
    "release_check.bat",
    "run_ci.bat",
}
FORBIDDEN_SUFFIXES = (".key", ".pem", ".pfx", ".snk")


def platformio_command() -> list[str]:
    executable = shutil.which("pio") or shutil.which("platformio")
    if executable:
        return [executable]
    candidate = Path.home() / ".platformio" / "penv" / "Scripts" / "pio.exe"
    if candidate.is_file():
        return [str(candidate)]
    return [sys.executable, "-m", "platformio"]


def main() -> int:
    with tempfile.TemporaryDirectory(
        prefix=".slmp-platformio-package-", dir=ROOT.parent
    ) as temp:
        output = Path(temp)
        completed = subprocess.run(
            [*platformio_command(), "pkg", "pack", str(ROOT), "--output", str(output)],
            cwd=ROOT,
            check=False,
        )
        if completed.returncode:
            return completed.returncode
        packages = sorted(output.glob("*.tar.gz"))
        if len(packages) != 1:
            raise SystemExit(f"Expected one PlatformIO package, found {len(packages)}")
        with tarfile.open(packages[0], "r:gz") as archive:
            names = {
                member.name.removeprefix("./")
                for member in archive.getmembers()
                if member.isfile()
            }

        missing = sorted(REQUIRED - names)
        if missing:
            raise SystemExit("Package is missing required consumer files: " + ", ".join(missing))
        forbidden = sorted(
            name
            for name in names
            if any(name.startswith(prefix) for prefix in FORBIDDEN_PREFIXES)
            or Path(name).name in FORBIDDEN_NAMES
            or name.lower().endswith(FORBIDDEN_SUFFIXES)
        )
        if forbidden:
            raise SystemExit("Package contains repository-only files: " + ", ".join(forbidden))
        extracted = output / "extracted"
        with tarfile.open(packages[0], "r:gz") as archive:
            archive.extractall(extracted)
        completed = subprocess.run(
            [
                *platformio_command(),
                "run",
                "--project-dir",
                str(extracted / "examples" / "high_level_snapshot"),
                "--environment",
                "native",
            ],
            cwd=ROOT,
            check=False,
        )
        if completed.returncode:
            return completed.returncode
        print(f"[OK] PlatformIO package content passed: files={len(names)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
