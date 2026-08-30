# TODO

Current active TODOs only.

## Current Status

### SLMP-CPP-TODO-1: Decide the public module-buffer route contract

Status: `decision_pending`. The current APIs require callers to pass the route fields `slot`, `use_hg`, and `dev_no` directly. The user requested that this public high-level API concern be recorded for the next library-improvement discussion; removal and replacement behavior have not been approved.

- [ ] Decide whether each of the following public APIs should be removed, internalized, or retained.
  - `slmp::SlmpClient::readWordsModuleBuf`
  - `slmp::SlmpClient::beginReadWordsModuleBuf`
  - `slmp::SlmpClient::writeWordsModuleBuf`
  - `slmp::SlmpClient::beginWriteWordsModuleBuf`
  - `slmp::highlevel::writeBitInWordModuleBuf`
  - `slmp::highlevel::BitInWordWriteOperation::beginModuleBuf`
- [ ] Decide the required high-level address forms and scope, including `Un\G`, `U3En\G`, and `U3En\HG`.
- [ ] After approval, define machine-verifiable acceptance criteria for implementation, tests, documentation, and any required migration.

### SLMP-CPP-TODO-2: Decide the public link-device route contract

Status: `decision_pending`. The current APIs require callers to pass `j_net`, `device_code`, and `dev_no` directly instead of a MELSEC `Jn\device` address. The user requested that this public high-level API concern be recorded for the next library-improvement discussion; removal and replacement behavior have not been approved.

- [ ] Decide whether each of the following public APIs should be removed, internalized, or retained.
  - `slmp::SlmpClient::readWordsLinkDirect`
  - `slmp::SlmpClient::beginReadWordsLinkDirect`
  - `slmp::SlmpClient::writeWordsLinkDirect`
  - `slmp::SlmpClient::beginWriteWordsLinkDirect`
  - `slmp::SlmpClient::readBitsLinkDirect`
  - `slmp::SlmpClient::beginReadBitsLinkDirect`
  - `slmp::SlmpClient::writeBitsLinkDirect`
  - `slmp::SlmpClient::beginWriteBitsLinkDirect`
  - `slmp::highlevel::writeBitInWordLinkDirect`
  - `slmp::highlevel::BitInWordWriteOperation::beginLinkDirect`
- [ ] Decide whether the public high-level representation should accept MELSEC notation such as `J1\X10` and `J1\W10`, or use another semantic qualified-address type.
- [ ] After approval, define machine-verifiable acceptance criteria for implementation, tests, documentation, and any required migration.

### SLMP-CPP-TODO-3: Remove unused Memory / Extend Unit functions from the public API

Status: `approved`. Complete this public API cleanup in the next release. There are no users of these methods, so no compatibility alias or migration path is required.

- [ ] Remove these 14 public methods:
  - `readMemoryWords`
  - `beginReadMemoryWords`
  - `writeMemoryWords`
  - `beginWriteMemoryWords`
  - `readExtendUnitBytes`
  - `beginReadExtendUnitBytes`
  - `readExtendUnitWords`
  - `readExtendUnitWord`
  - `readExtendUnitDWord`
  - `writeExtendUnitBytes`
  - `beginWriteExtendUnitBytes`
  - `writeExtendUnitWords`
  - `writeExtendUnitWord`
  - `writeExtendUnitDWord`
- [ ] Do not retain public compatibility aliases or deprecated wrappers for commands `0x0601`, `0x0613`, `0x1601`, or `0x1613`.
- [ ] Keep command encoding/decoding private only if another internal path requires it; otherwise remove it.
- [ ] Update the public API baseline, tests, generated API reference, and changelog, then run the repository release gate and self-review.

The cross-library comparison and the remaining one-at-a-time decisions are recorded in [SLMP library next-improvement GOAL](https://github.com/fa-yoshinobu/plc-comm-publish/blob/main/slmp_library_next_improvement_goal_20260830.md).
