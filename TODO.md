# TODO

Current active TODOs only.

## Current Status

### SLMP-CPP-TODO-1: Remove raw Module Buffer route APIs from the public surface

Status: `completed` (2026-09-03).

- [x] Remove the following public APIs without compatibility aliases or deprecated wrappers.
  - `slmp::SlmpClient::readWordsModuleBuf`
  - `slmp::SlmpClient::beginReadWordsModuleBuf`
  - `slmp::SlmpClient::writeWordsModuleBuf`
  - `slmp::SlmpClient::beginWriteWordsModuleBuf`
  - `slmp::highlevel::writeBitInWordModuleBuf`
  - `slmp::highlevel::BitInWordWriteOperation::beginModuleBuf`
- [x] Keep only the required encoder, decoder, validation, and compound-operation logic private/internal for the approved Extended APIs.
- [x] Migrate documentation and examples to the approved `ExtendedDeviceSpec` APIs for `Un\G`, `U3En\G`, and `U3En\HG`.
- [x] Update tests, public API baseline, generated API reference, migration notes, and changelog.

### SLMP-CPP-TODO-2: Remove raw Link Direct route APIs from the public surface

Status: `completed` (2026-09-03).

- [x] Remove the following public APIs without compatibility aliases or deprecated wrappers.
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
- [x] Keep only the required encoder, decoder, validation, and compound-operation logic private/internal for the approved Extended APIs.
- [x] Migrate documentation and examples to the approved `ExtendedDeviceSpec` APIs for `Jn\device` routes.
- [x] Update tests, public API baseline, generated API reference, migration notes, and changelog.

### SLMP-CPP-TODO-3: Remove unused Memory / Extend Unit functions from the public API

Status: `completed` (2026-09-03). There are no users of these methods, so no compatibility alias or migration path is required.

- [x] Remove these 14 public methods:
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
- [x] Do not retain public compatibility aliases or deprecated wrappers for commands `0x0601`, `0x0613`, `0x1601`, or `0x1613`.
- [x] Keep command encoding/decoding private only if another internal path requires it; otherwise remove it.
- [x] Update the public API baseline, tests, generated API reference, and changelog, then run the repository release gate and self-review.

The cross-library comparison and the remaining one-at-a-time decisions are recorded in [SLMP library next-improvement GOAL](https://github.com/fa-yoshinobu/plc-comm-publish/blob/main/slmp_library_next_improvement_goal_20260830.md).

### SLMP-CPP-TODO-4: Use Extended in canonical public API names

Status: `completed` (2026-09-03).

- [x] Rename canonical `ExtDeviceSpec` to `ExtendedDeviceSpec`.
- [x] Rename `readRandomExt`, `writeRandomWordsExt`, `writeRandomBitsExt`, `registerMonitorDevicesExt`, and their four `begin...Ext` counterparts to corresponding `Extended` names.
- [x] Keep `ExtDeviceSpec` as an alias of the same type and keep old method names temporarily as direct delegates under the approved migration policy.
- [x] Preserve signatures, results, validation, errors, command/subcommand, and wire behavior.
- [x] Update tests, public API baseline, generated API reference, migration notes, examples, and changelog.

### SLMP-CPP-TODO-5: Add semantic Module Buffer Extended APIs

Status: `completed` (2026-09-03).

- [x] Add `readWordsExtended` / `beginReadWordsExtended` and `writeWordsExtended` / `beginWriteWordsExtended` using one `ExtendedDeviceSpec` argument.
- [x] Add `highlevel::writeBitInWordExtended` and `BitInWordWriteOperation::beginExtended` for Module Buffer word routes.
- [x] Support `Un\G`, `U3En\G`, and only `U3E0\HG` through `U3E3\HG`.
- [x] Do not add Module Buffer continuous-bit APIs, another public address type, or a string parser under this item.
- [x] Preserve existing wire, validation, timeout, no-retry, and outcome-unknown behavior.
- [x] Resolve raw Module Buffer removal under TODO-1 and Link Direct support/removal under TODO-2 and TODO-6.
- [x] Update tests, public API baseline, generated API reference, examples, and changelog.

### SLMP-CPP-TODO-6: Add semantic Link Direct Extended APIs

Status: `completed` (2026-09-03).

- [x] Make the six approved Extended Word and bit-in-word entries accept `ExtendedDeviceSpec::linkDirect`.
- [x] Add `readBitsExtended` / `beginReadBitsExtended` and `writeBitsExtended` / `beginWriteBitsExtended`.
- [x] Support typed `Jn\device` routes such as `J1\W10` and `J1\X10` without adding another public address type or string parser.
- [x] Reject unit mismatch, invalid network/address/count, and mixed route before transport.
- [x] Preserve existing Link Direct wire, validation, timeout, no-retry, and outcome-unknown behavior.
- [x] Resolve raw Link Direct removal under TODO-2.
- [x] Update tests, public API baseline, generated API reference, examples, and changelog.

### SLMP-CPP-TODO-7: Add latest self-diagnosis error-code read

Status: `completed` (2026-09-03).

- [x] Add `SlmpClient::readLatestSelfDiagnosisErrorCode(uint16_t& out)`.
- [x] Read exactly one word from `SD0` in one Direct Read request and return the raw value through `out`.
- [x] Reuse existing profile, timeout, and error behavior without retries, fallback, classification, or writes.
- [x] Do not add a duplicate top-level helper or a separate state machine for this single synchronous helper.
- [x] Update tests, public API baseline, generated API reference, examples, and changelog.
