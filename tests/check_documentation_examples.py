#!/usr/bin/env python3
"""Compile maintained C++ fences and enforce documentation/build contracts."""

from __future__ import annotations

import argparse
import configparser
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
GUIDE = ROOT / "docsrc" / "user" / "USAGE_GUIDE.md"
HEADER = ROOT / "src" / "slmp_minimal.h"
API_REFERENCE = ROOT / "docsrc" / "user" / "API_REFERENCE.md"
README = ROOT / "examples" / "README.md"
PLATFORMIO = ROOT / "platformio.ini"
RUN_CI = ROOT / "run_ci.bat"
W6300_SOURCE = (
    ROOT
    / "examples"
    / "wiznet_w6300_evb_pico2_polling_reconnect"
    / "wiznet_w6300_evb_pico2_polling_reconnect.cpp"
)


def cpp_fence_after_heading(markdown: str, heading: str) -> str:
    heading_at = markdown.find(heading)
    if heading_at < 0:
        raise AssertionError(f"missing heading: {heading}")
    fence_at = markdown.find("```cpp\n", heading_at)
    if fence_at < 0:
        raise AssertionError(f"missing C++ fence after: {heading}")
    code_at = fence_at + len("```cpp\n")
    fence_end = markdown.find("\n```", code_at)
    if fence_end < 0:
        raise AssertionError(f"unterminated C++ fence after: {heading}")
    return markdown[code_at:fence_end] + "\n"


def require_order(code: str, *needles: str) -> None:
    position = -1
    for needle in needles:
        next_position = code.find(needle, position + 1)
        if next_position < 0:
            raise AssertionError(f"missing ordered documentation token: {needle}")
        position = next_position


def check_qualified_buffer_notation() -> None:
    header = HEADER.read_text(encoding="utf-8")
    api_reference = API_REFERENCE.read_text(encoding="utf-8")
    if "`U\\\\HG`" in header or "U\\\\HG, and J\\\\device" in api_reference:
        raise AssertionError("qualified CPU periodic buffer must not be documented as general U\\HG")
    for token in ("Un\\\\G", "U3En\\\\G", "U3En\\\\HG"):
        if token not in header:
            raise AssertionError(f"public header is missing qualified-buffer notation: {token}")
    for token in ("Un&#92;G", "U3En&#92;G", "U3En&#92;HG"):
        if token not in api_reference:
            raise AssertionError(f"API reference is missing qualified-buffer notation: {token}")


def check_w6300_contract() -> None:
    parser = configparser.ConfigParser(interpolation=None, strict=True)
    parser.read(PLATFORMIO, encoding="utf-8")
    parent = parser["env"]
    w6300 = parser["env:wiznet-w6300-evb-pico2-polling-reconnect"]

    if "-std=c++17" not in parent.get("build_flags", ""):
        raise AssertionError("parent PlatformIO environment must select C++17")
    ignored = set(w6300.get("lib_ignore", "").split())
    if "${env.lib_ignore}" not in ignored or "lwIP_ESPHost" not in ignored:
        raise AssertionError(
            "W6300 lib_ignore must inherit env.lib_ignore and exclude lwIP_ESPHost"
        )
    if "${env.build_flags}" not in w6300.get("build_flags", ""):
        raise AssertionError(
            "W6300 environment must inherit the parent C++17 build flags"
        )
    if (
        w6300.get("board") != "wiznet_6300_evb_pico2"
        or w6300.get("framework") != "arduino"
    ):
        raise AssertionError("W6300 board/framework contract changed")
    if "examples/wiznet_w6300_evb_pico2_polling_reconnect/" not in w6300.get(
        "build_src_filter", ""
    ):
        raise AssertionError(
            "W6300 CI environment no longer builds the documented source"
        )

    readme = README.read_text(encoding="utf-8")
    command = "pio run -e wiznet-w6300-evb-pico2-polling-reconnect -t upload"
    for phrase in (command, "uses wired Ethernet", "`lwIP_ESPHost` backend"):
        if phrase not in readme:
            raise AssertionError(f"W6300 README contract missing: {phrase}")
    run_ci = RUN_CI.read_text(encoding="utf-8")
    if (
        "run -e esp32-devkitc-low-level -e esp32-devkitc-high-level "
        "-e wiznet-w6300-evb-pico2-polling-reconnect" not in run_ci
    ):
        raise AssertionError("run_ci.bat must build the documented W6300 environment")
    source = W6300_SOURCE.read_text(encoding="utf-8")
    for token in ("#include <W6300lwIP.h>", "WiFiUDP g_udp", "SLMP UDP"):
        if token not in source:
            raise AssertionError(f"W6300 wired UDP source contract missing: {token}")


def check_safety_contract(markdown: str) -> tuple[dict[str, str], dict[str, str]]:
    fragments = {
        "extended_device": cpp_fence_after_heading(
            markdown, "## Extended device access"
        ),
        "monitor_clear": cpp_fence_after_heading(
            markdown, "## Monitor, self-test, and Clear Error"
        ),
        "remote_password": cpp_fence_after_heading(markdown, "## Remote password"),
    }
    sketches = {
        "single_write": cpp_fence_after_heading(markdown, "## Write a single value"),
        "named_write": cpp_fence_after_heading(markdown, "## Named snapshot"),
    }

    require_order(
        fragments["extended_device"],
        "ExtendedDeviceSpec::moduleBuf",
        "readWordsExtended(moduleBuffer",
        "writeWordsExtended(moduleBuffer, moduleWrite",
        "moduleWriteErr == slmp::Error::Ok",
        "writeWordsExtended(moduleBuffer, originalModuleWords",
        "restoreErr == slmp::Error::OutcomeUnknown",
        "restoreErr != slmp::Error::Ok",
        "Restoration failed. Inspect and reconcile",
        "moduleWriteErr == slmp::Error::OutcomeUnknown",
        "do not retry or restore blindly",
    )
    require_order(
        fragments["monitor_clear"],
        "registerMonitorDevices",
        "registerErr == slmp::Error::Ok",
        "runMonitorCycle",
        "selfTestLoopback",
        "selfTestErr != slmp::Error::Ok",
        "clearErrorApproved = false",
        "plc.clearError()",
        "clearErr != slmp::Error::Ok",
    )
    require_order(
        fragments["remote_password"],
        "remotePasswordUnlock",
        "unlockErr == slmp::Error::Ok",
        "readTyped",
        "remotePasswordLock",
        "lockErr != slmp::Error::Ok",
        "unlockErr == slmp::Error::OutcomeUnknown",
        "do not retry blindly",
    )
    require_order(
        sketches["single_write"],
        "writeAttempted = false",
        'readTyped(plc, "D9000:U", original)',
        "writeTyped(",
        "writeErr == slmp::Error::Ok",
        'readTyped(plc, "D9000:U", readback)',
        'writeTyped(plc, "D9000:U", original)',
        "restoreErr == slmp::Error::OutcomeUnknown",
        "writeErr == slmp::Error::OutcomeUnknown",
        "do not retry or restore blindly",
    )
    require_order(
        sketches["named_write"],
        "readNamed(plc, writeAddresses, originalValues)",
        "writeNamed(plc, updates)",
        "writeErr == slmp::Error::Ok",
        "writeNamed(plc, originalValues)",
        "restoreErr == slmp::Error::OutcomeUnknown",
        "writeErr == slmp::Error::OutcomeUnknown",
        "do not retry or restore blindly",
    )

    required_prose = (
        "controlled test PLC and a buffer range",
        "Clear Error clears the current PLC error indication",
        "Always surface the re-lock result",
        "controlled test PLC whose password and recovery",
        "attempts restoration after a confirmed write even if readback fails",
        "reserved test devices\nonly. It saves the original values and restores them",
    )
    for phrase in required_prose:
        if phrase not in markdown:
            raise AssertionError(f"missing safety guidance: {phrase}")

    return fragments, sketches


def run_compiler(compiler: str, source: Path, include_arduino: bool = False) -> None:
    command = [compiler, "-std=c++17", "-pedantic-errors", "-Wall", "-Wextra"]
    if include_arduino:
        command.extend(
            ["-DARDUINO_ARCH_ESP32", f"-I{ROOT / 'tests' / 'arduino_stubs'}"]
        )
    command.extend([f"-I{ROOT / 'src'}", "-fsyntax-only", str(source)])
    result = subprocess.run(command, cwd=ROOT, text=True, capture_output=True)
    if result.returncode != 0:
        raise AssertionError(
            f"C++17 syntax check failed for {source.name}:\n{result.stdout}{result.stderr}"
        )


def compile_fences(
    compiler: str, fragments: dict[str, str], sketches: dict[str, str]
) -> None:
    with tempfile.TemporaryDirectory(
        prefix=".documentation-examples-", dir=ROOT
    ) as temp:
        temp_dir = Path(temp)
        for name, code in fragments.items():
            source = temp_dir / f"{name}.cpp"
            wrapped = (
                '#include "slmp_minimal.h"\n'
                '#include "slmp_high_level.h"\n\n'
                "void documentation_example(slmp::SlmpClient& plc) {\n"
                "    constexpr auto kProfile = slmp::PlcProfile::IqR;\n"
                f"{code}"
                "}\n"
            )
            source.write_text(wrapped, encoding="utf-8", newline="\n")
            run_compiler(compiler, source)

        for name, code in sketches.items():
            source = temp_dir / f"{name}.cpp"
            source.write_text(code, encoding="utf-8", newline="\n")
            run_compiler(compiler, source, include_arduino=True)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True)
    args = parser.parse_args()

    markdown = GUIDE.read_text(encoding="utf-8").replace("\r\n", "\n")
    check_qualified_buffer_notation()
    check_w6300_contract()
    fragments, sketches = check_safety_contract(markdown)
    compile_fences(args.compiler, fragments, sketches)
    print("documentation safety, W6300 configuration, and C++17 checks passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
