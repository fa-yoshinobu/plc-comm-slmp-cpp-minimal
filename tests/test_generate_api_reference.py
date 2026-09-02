#!/usr/bin/env python3
"""Regression tests for the generated public C++ API reference."""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path


REPOSITORY_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPOSITORY_ROOT / "scripts"))

import generate_api_reference as generator  # noqa: E402


class ApiReferenceGeneratorTests(unittest.TestCase):
    def test_doxygen_group_compounds_are_rendered(self) -> None:
        xml = """\
<doxygen>
  <compounddef kind="group">
    <compoundname>Example_Group</compoundname>
    <briefdescription><para>Example public API.</para></briefdescription>
    <sectiondef kind="func">
      <memberdef kind="function" prot="public">
        <definition>Error example::readNamed</definition>
        <argsstring>()</argsstring>
        <name>readNamed</name>
        <briefdescription><para>Read one snapshot.</para></briefdescription>
        <detaileddescription />
        <location file="example.h" line="10" />
      </memberdef>
    </sectiondef>
  </compounddef>
</doxygen>
"""
        with tempfile.TemporaryDirectory() as temporary_directory:
            xml_path = Path(temporary_directory) / "group.xml"
            xml_path.write_text(xml, encoding="utf-8")
            compound = generator.parse_compound(xml_path)

        self.assertIsNotNone(compound)
        assert compound is not None
        self.assertEqual("group", compound.kind)
        self.assertEqual(["readNamed"], [member.name for member in compound.members])

        rendered = generator.render_markdown(
            "Example API", [Path("example.h")], [compound]
        )
        self.assertIn("## API Groups", rendered)
        self.assertIn("### API Group `Example_Group`", rendered)
        self.assertIn("#### `readNamed`", rendered)

    def test_checked_in_reference_contains_high_level_contract(self) -> None:
        reference = (
            REPOSITORY_ROOT / "docsrc" / "user" / "API_REFERENCE.md"
        ).read_text(encoding="utf-8")

        expected_function_counts = {
            "plcProfileCanonicalName": 1,
            "parsePlcProfile": 1,
            "availablePlcProfiles": 1,
            "plcProfileDescriptors": 1,
            "plcProfileDisplayName": 1,
            "plcProfileDefaults": 1,
            "deviceRangeProfileLabel": 1,
            "readDeviceRangeCatalogForPlcProfile": 1,
            "parseDeviceAddress": 1,
            "formatDeviceAddress": 1,
            "normalizeDeviceAddress": 1,
            "parseAddressSpec": 1,
            "formatAddressSpec": 1,
            "normalizeAddress": 1,
            "readTyped": 2,
            "writeTyped": 2,
            "writeBitInWord": 1,
            "writeBitInWordExtended": 1,
            "compileReadPlan": 1,
            "readNamed": 2,
            "writeNamed": 1,
        }
        for symbol, expected_count in expected_function_counts.items():
            self.assertEqual(
                expected_count,
                reference.count(f"#### `{symbol}`"),
                msg=f"generated reference coverage for {symbol}",
            )

        for contract_text in (
            "explicit read-only, non-atomic evidence aggregate",
            "emits exactly one random-read request",
            "complete collection is encoded as one random-write request",
            "two-request read-modify-write",
            "one packed block point representing 16 consecutive bit devices",
            "Every bit pattern from 0x0000 through 0xFFFF is valid",
            "A device range must also fit the selected wire-format namespace",
            "Link-direct device specifications are always Q/L layout",
            "its DWord form consumes thirty-two",
        ):
            self.assertIn(contract_text, reference)

        for symbol in (
            "readWordsExtended",
            "beginReadWordsExtended",
            "writeWordsExtended",
            "beginWriteWordsExtended",
            "readBitsExtended",
            "beginReadBitsExtended",
            "writeBitsExtended",
            "beginWriteBitsExtended",
            "readRandomExtended",
            "writeRandomWordsExtended",
            "writeRandomBitsExtended",
            "registerMonitorDevicesExtended",
            "readLatestSelfDiagnosisErrorCode",
            "beginExtended",
        ):
            self.assertIn(f"#### `{symbol}`", reference)

        for removed_symbol in (
            "readWordsModuleBuf",
            "beginReadWordsModuleBuf",
            "writeWordsModuleBuf",
            "beginWriteWordsModuleBuf",
            "readWordsLinkDirect",
            "beginReadWordsLinkDirect",
            "writeWordsLinkDirect",
            "beginWriteWordsLinkDirect",
            "readBitsLinkDirect",
            "beginReadBitsLinkDirect",
            "writeBitsLinkDirect",
            "beginWriteBitsLinkDirect",
            "writeBitInWordModuleBuf",
            "writeBitInWordLinkDirect",
            "beginModuleBuf",
            "beginLinkDirect",
            "readMemoryWords",
            "beginReadMemoryWords",
            "writeMemoryWords",
            "beginWriteMemoryWords",
            "readExtendUnitBytes",
            "beginReadExtendUnitBytes",
            "readExtendUnitWords",
            "readExtendUnitWord",
            "readExtendUnitDWord",
            "writeExtendUnitBytes",
            "beginWriteExtendUnitBytes",
            "writeExtendUnitWords",
            "writeExtendUnitWord",
            "writeExtendUnitDWord",
        ):
            self.assertNotIn(f"#### `{removed_symbol}`", reference)

        self.assertNotIn(
            "Each element should be either 0 or 1 when targeting bit devices",
            reference,
        )


if __name__ == "__main__":
    unittest.main()
