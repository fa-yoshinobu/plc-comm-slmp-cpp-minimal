# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

**Entry labels**

- `Release`: Package/version metadata and publishing preparation.
- `Library`: Runtime behavior, public API, protocol handling, or validation in the distributed library.
- `Docs`: README, user guides, generated API docs, or other documentation-only changes.
- `Samples`: Examples, sample flows, sample scripts, or sample applications.
- `Tests`: Test suites, test fixtures, golden vectors, or verification data.
- `Tooling`: Developer/operator command-line tools and helper utilities.
- `CI`: Release checks, workflow scripts, or automation-only changes.

## [Unreleased]

## [5.2.0] - 2026-09-03

- Release: Bumped Arduino and PlatformIO package metadata to `5.2.0` for the approved high-level API overhaul.
- Library: Added canonical `parseDeviceAddress`, `formatDeviceAddress`, and `normalizeDeviceAddress` utilities for unqualified direct devices such as `D100` and `X10`; typed/bit expressions remain exclusively in the existing `AddressSpec` utilities, and qualified routes remain `ExtendedDeviceSpec` values.
- Library: Added semantic `readWordsExtended`, `writeWordsExtended`, `readBitsExtended`, and `writeBitsExtended` synchronous/asynchronous APIs for typed module-buffer and link-direct `ExtendedDeviceSpec` routes, plus `writeBitInWordExtended` and `BitInWordWriteOperation::beginExtended`.
- Library: Made `ExtendedDeviceSpec` and the four `...Extended` random/monitor method pairs canonical. `ExtDeviceSpec` remains the same-type migration alias, and the former `...Ext` method pairs directly delegate without changing validation, results, or wire behavior.
- Library: Added `SlmpClient::readLatestSelfDiagnosisErrorCode(uint16_t&)`, which returns the raw unsigned `SD0` Word from exactly one ordinary Direct Read request.
- Tests: Added semantic qualified-route, canonical/migration frame parity, unit-mismatch pre-send rejection, and `SD0` one-request coverage.
- Docs: Updated qualified-route examples and migration guidance to use only the canonical semantic Extended Device API.
- Docs: Corrected qualified CPU-buffer notation in the public header, Usage Guide, and generated API reference: CPU buffer memory uses `U3En\G` and CPU periodic buffer memory uses only `U3En\HG` with `n` from `0` through `3`; `Un\HG` is not a valid general module form.

### BREAKING

- Library: Removed the six raw module-buffer and ten raw link-direct public APIs. Callers now pass one `ExtendedDeviceSpec` to the corresponding Extended Word, Bit, or bit-in-word entry; no raw route-field compatibility aliases remain.
- Library: Removed the fourteen unused Memory / Extend Unit public methods for commands `0x0601`, `0x0613`, `0x1601`, and `0x1613` without aliases or replacements.

## [5.1.0] - 2026-08-27

- Release: Bumped the Arduino and PlatformIO package metadata to `5.1.0` for the additive high-level API and profile-limit release.
- Library: Added typed `slmp::profileLimit`, `ProfileLimitKey`, and `ProfileLimit`, exposing operational point and weighted limits from the same canonical capability table used by request validation.
- Library: Added canonical high-level `readWordsSingleRequest`, `writeWordsSingleRequest`, `readBitsSingleRequest`, and `writeBitsSingleRequest` helpers. Each delegates to one validated Direct command without splitting, fallback, or retry; low-level `SlmpClient` command APIs remain unchanged.

## [5.0.0] - 2026-08-07

- Library: Every request builder now writes payload bytes directly at the final 3E/4E header offset in the caller-owned TX buffer; request start no longer shifts the complete payload with `memmove`.
- Library: `highlevel::Poller` now retains one validated Random Read payload, compact result indexes, and reusable value storage. Each cycle copies the prepared payload once while retaining fresh serial, monitoring timer, timeout, lifecycle, response checks, and exact client/profile/frame/compatibility binding.
- Tests: Added repeated Poller payload identity, dynamic monitoring-timer, and cross-client rejection coverage; the complete request-vector suite also verifies direct final-offset encoding.
- Library: Synchronous no-progress waiting is now yield-first: the first observation uses a 0 ms
  scheduler yield, consecutive no-progress uses at most 1 ms, and observed progress resets the
  phase. The absolute transaction deadline remains unchanged.
- Library: High-level read-plan and device-range construction now reserves exact known capacity,
  rejects the batch limit during construction, and moves completed candidate storage into the
  caller instead of copying it.
- Samples: Made module-buffer, single/named write, monitor/Clear Error, and remote-password examples preserve or explicitly reconcile state and report outcome-unknown restoration or re-lock results.
- CI: Added C++17 documentation-fence checks and made the maintained W6300 environment exclude the incompatible `lwIP_ESPHost` backend while participating in the PlatformIO sample build gate.
- Release: Aligned artifact roles so the registry package contains consumer runtime, native API metadata, license, README, and ecosystem-native examples where applicable while excluding repository tests and maintainer tooling; the GitHub source archive retains tracked non-hardware validation and maintainer inputs.
### BREAKING

- Library: `writeBitInWord`, new `writeBitInWordModuleBuf` / `writeBitInWordLinkDirect`, and their asynchronous operation routes now cover every exposed Direct, U-qualified module-buffer, and J-qualified link-direct complete-word path. They prevalidate the immutable route, hold one uninterrupted local client turn, and use one absolute deadline for the mandatory read followed by write. The write is still sent when the bit is unchanged; the pair is not PLC-atomic, never retries, and a possibly transmitted unconfirmed write reports `OutcomeUnknown`.
- Library: Device requests now reject a contiguous range that crosses the selected wire-format address ceiling before request construction. Legacy/Q-L device specifications are limited to `0xFFFFFF` and iQ-R specifications to `0xFFFFFFFF`; the check uses each route's actual device consumption, including packed bit-word access, ordinary and native DWords, long-current blocks, and packed bit blocks.
- Library: High-level bit-in-word read-modify-write now preflights both the read and write requests, including route, wire span, write policy, and buffer capacity, before the initial read can reach transport.
- Library: `ArduinoClientTransport` now requires an explicit non-blocking transmit policy in addition to the keepalive configurator. ESP32 uses one `MSG_DONTWAIT` socket send attempt; generic clients may use the readiness policy only when `availableForWrite()` reliably reports immediate capacity. There is no direct blocking `Client::write()` fallback.
- Library: Semantic bit APIs now reject every word-addressable device family before request construction, while typed/named numeric values reject bit-device families. Explicit low-level word access to packed bit devices remains supported, and word-device bit access remains explicit through `.n` or `writeBitInWord`.
- Library: Removed `beginReadBitsModuleBuf`, `readBitsModuleBuf`, `beginWriteBitsModuleBuf`, and `writeBitsModuleBuf`; module-buffer `G/HG` routes are word-addressable and use the retained word methods.
- Library: `compileReadPlan` and `Poller::compile` now reject Direct long-timer/state routes, other formerly retained `BatchKind::None` entries, and collections above the selected profile's canonical/default Random Read limit. Random-DWord `LCN` and `LZ` remain valid named entries. Failed compilation leaves the caller's previous valid plan unchanged; `readNamed` separately revalidates a manually overridden effective compatibility mode before transport.
- Library: Ordinary and embedded module-buffer device address width now follows the active `CompatibilityMode`, including a mode selected through `setManualProfile`. Legacy overflow returns `InvalidArgument` rather than being misreported as `BufferTooSmall`; link-direct addresses remain fixed at 24 bits.
- Library: Every custom `ITransport` must now implement `cooperativeWait(maximum_wait_ms)`. Synchronous operations use one library-owned driver that invokes this hook only when an active request made no progress and bounds it by the remaining absolute deadline; asynchronous `begin*`/`update()` operation never invokes it.
- Library: Added dedicated `Error::Timeout`, `Error::Closed`, and `Error::OutcomeUnknown` classifications. A state-changing request that may have been transmitted but cannot be confirmed returns `OutcomeUnknown`, with `lastOutcomeUnknownReason()` retaining the timeout, close, transport, protocol, or buffer cause; callers must inspect PLC state and must not retry automatically.
- Library: `connect()` now rejects an active client without closing or replacing its in-flight request, and a concurrent `begin*` rejection leaves the active request's public error state unchanged.
- Library: The core rejects IPv6 literals before transport connection, and supplied Arduino TCP/UDP transports require numeric IPv4 literals. The `ITransport` contract is IPv4-only; hostname-capable custom transports must resolve and connect only to IPv4.
- Library: Array label lengths now use the SLMP bit/byte logical-length contract and two-byte wire padding. Zero logical lengths, non-exact array write buffers, and zero or odd random-label write buffers are rejected before transport.
- Library: Requests that exceed the 16-bit SLMP data-length field or the transport's complete-frame ceiling are rejected before send and 4E serial allocation. Every `ITransport` implementation must now declare its complete-frame ceiling through `maximumRequestFrameSize()`; the supplied Arduino UDP adapter reports the IPv4 datagram ceiling.
- Library: Every fixed-capacity request now preflights the complete TX frame, maximum success-or-PLC-error RX frame, and independent caller output capacity before encoding or request-state mutation. `readRandomLabels` now requires `maximum_response_data_bytes`; `runMonitorCycle` now requires word and DWord output capacities.
- Library: The transaction deadline now begins immediately before the first transport write attempt, so admission-to-first-update delay no longer consumes it. The same absolute deadline still covers every partial TX/RX, correlation, and decode phase and retires the transport on expiry.
- Library: `setTimeoutMs()` is now idle-only and returns `Error::Busy` before validating its argument while a request is active. Each request snapshots its timeout at the first transport write attempt, so rejected configuration calls cannot extend or shorten the active absolute deadline.
- Library: Structured PLC error information is now correlated with the active route, command, and subcommand for both 3E and 4E. A mismatch is `ProtocolError` for reads or `OutcomeUnknown` with a `ProtocolError` cause for possibly transmitted state changes, and closes the transport generation. Matching blocks may contain trailing data beyond the structured nine bytes.
- Library: Communicating high-level helpers now reject an already-active client with `Error::Busy` before parsing or modifying caller output. Same-client cross-thread use is unsupported; independent clients remain independent.
- Library: The explicit read-only device-range evidence aggregate now prevalidates its complete profile/rule/bounded-probe plan, preserves declared catalog order, propagates intermediate non-PLC errors, and publishes the catalog only after complete success. Expected PLC NG probe responses continue to delimit readable ranges.
- Library: Public device requests now reject undefined `DeviceCode` enum values before transport instead of allowing their numeric value to be truncated into a legacy device specification.

### Contract audit

- Tooling: Added a strict ISO C++17 CMake contract with extensions disabled, standalone compilation for every public header, pedantic host evidence, and one effective `-std=c++17` selection across PlatformIO metadata.
- CI: Host sources, tests, public headers, examples, CMake consumers, and supported PlatformIO environments now compile against the same C++17 contract.
- Library: Audited every profile-bound device API and the explicit-profile live catalog assertion: exact canonical identity, including unit-specific profiles, must equal the client profile before request construction or transport activity.
- Tests: Added explicit-profile catalog mismatch coverage proving rejection without transport writes or unit-to-base profile reduction.
- Library: Audited every direct, extended, random, named, typed, and bit-in-word write entry: individual bit values remain C++ `bool` values with no numeric, string, or compatibility overload. Packed bit-block words remain a separate `uint16_t` wire-level API.
- Documentation: The generated API reference now includes Doxygen API groups and their public high-level free functions, and distinguishes single-request operations, the read-only device-range aggregate, and both entries to the two-request non-atomic bit-in-word update behavior.
- Docs: Corrected `blockWrite` documentation to state that each bit-block point is an unchanged packed `uint16_t` for 16 consecutive bit devices, not a `0`/`1` scalar.
- Tests: Added API-generator regression coverage for Doxygen group rendering, required high-level symbols, and their request-count and atomicity classifications.
- CI: Hardened the PlatformIO artifact gate to require every public header/source and all five ecosystem examples, reject repository/build/credential material, and compile from the actual packed tarball. Recursive manifest exclusions now prevent local CMake/MSVC `build/` outputs from entering the package.

### Changed

- Docs: PlatformIO installation examples no longer pin a library release and therefore install the latest available package.
- Docs: README documentation links now include the shared Performance and Choosing a Language pages, and package registry metadata was expanded for discoverability. No functional change.

### Fixed

- Library: Random, Extended Random, and Block write-overlap checks now use the same route-specific device widths as span validation, detecting packed-bit overlap without falsely overlapping adjacent native DWord devices.
- Library: Long-timer and long-retentive-timer point limits are validated before converting points to word and response-byte counts, with wide intermediate arithmetic that cannot wrap on a 16-bit `size_t` target.
- Library: `ExtDeviceSpec` now uses named union payload types so the public header compiles as strict ISO C++17 under Clang without language extensions.
- Library: Array label reads now accept the documented six-bit/two-byte response shape and reject count, unit, logical-length, truncation, and trailing-data mismatches. Random label reads reject zero or odd result lengths while preserving unknown data type IDs and spare values.
- Library: Enforced command-payload limits of 65,529 bytes for stream transports, 65,492 bytes for Arduino UDP 3E, and 65,488 bytes for Arduino UDP 4E without truncation or automatic splitting.
- Library: Named-address parsing now rejects decimal, hexadecimal, and iQ-F octal values above `uint32_t` instead of wrapping them during accumulation.
- Library: Direct and module-access bit reads now require the exact packed-byte count and reject any used nibble other than `0` or `1`.
- Library: Type-name responses shorter than the fixed 16-byte model field and long-timer responses with trailing data are now rejected without mutating caller output.
- Library: Multi-point long-timer coil/contact projections now decode directly from the response instead of reusing the receive buffer as a `LongTimerResult` array, which could overwrite later response points.

### Tests

- Tests: Added compile-time custom-transport enforcement and synchronous wait-driver coverage for immediate and repeated progress states, partial I/O, timeout bounds, read/state-changing success and failure, async exclusion, deadline wraparound, and Arduino scheduler yielding.
- Tests: POSIX socket fixtures now distinguish `recv()` EOF from negative would-block errors, and the mock PLC performs an explicit socket shutdown so disconnect scenarios deterministically report transport failure instead of timing out.
- Tests: Added pre-send versus post-send timeout, read versus state-changing outcome, local-close, concurrent admission, and MSVC Release CMake regressions for the machine-readable error contract.
- Tests: Added core and Arduino transport rejection for IPv6, IPv4 hostname delegation, and IPv4-only socket resolver coverage.
- Tests: Added host-side bit and byte boundary vectors, pre-transport validation checks, and malformed label-response coverage.
- Tests: Added stream/UDP 3E/4E payload boundaries, frame/serial preservation on rejection, and aggregate limits for all four label request builders.
- Tests: Added host regressions for address overflow, undefined device codes, exact packed-bit decoding, fixed type-name length, and fixed long-timer response length.
- Tests: Added exact-capacity and one-byte-short TX/RX boundaries, maximum-point response decoding, random-label response bounds, Busy-first high-level output preservation, independent-client progress, delayed first-write deadlines, and multi-point long-timer projection regressions.
- Tests: Added device-range aggregate request-order and intermediate transport-failure coverage proving all-or-error output with no partial catalog publication.

## [4.0.1] - 2026-07-29

- Release: Bumped PlatformIO and Arduino library metadata to `4.0.1`.
- Release: GitHub Release drafts now prepend this version's changelog section to generated notes and repair a missing section on workflow reruns.

### Fixed

- Library: Arduino transports now reject zero-length and oversized reads, drain over-read TCP data correctly, and preserve request state when a concurrent operation returns `Busy`.
- Library: Legacy device specifications and public payload builders now reject values that cannot be represented on the selected wire format instead of truncating them.
- Library: J link-direct extended random read/write and monitor registration select Q/L subcommands and 11-byte entries; mixed Q/L and iQ-R layouts are rejected before transport.
- Library: Direct and aggregate J link-direct routes reject device numbers wider than 24 bits, and long-timer helpers apply device-family and selected wire-width validation before transport.
- Library: Profile device-range upper bounds are no longer transport send guards; supported-family, syntax, command-limit, and wire-width validation remain enforced.
- Tests: Added host, Arduino, transport-framing, busy-state, payload-size, and address-width regression coverage.

## [4.0.0] - 2026-07-17

- Release: Bumped PlatformIO and Arduino library metadata and version-pinned install examples to `4.0.0`.

- Library: Added immutable lifetime traffic snapshots through `SlmpClient::trafficStats()`.
- Library: Added the `melsec:mx-r:rj71en71` connection profile and `PlcProfile::MxRRj71En71` selector.
- Library: Added the required `ITransport::currentDatagramBytesRemaining` transport-framing contract; the Arduino UDP adapter reports its packet boundary so declared SLMP lengths cannot consume bytes from a later datagram.
- Tooling: Pinned canonical SLMP profile synchronization to `v2.1.0` and refreshed the matching fixtures and range-parity coverage.

### BREAKING

- Library: Custom `ITransport` implementations must explicitly report whether a current datagram boundary is available through `currentDatagramBytesRemaining` (stream transports return `false`).
- Library: Responses now have to match all four request-route fields; well-formed foreign-route frames, including frames larger than the receive buffer, are drained in bounded chunks while the request remains pending.
- Library: A UDP response that ends before its SLMP prefix or whose declared length differs from its datagram boundary now returns `ProtocolError`, invalidates the transport, and cannot be completed with bytes from a later datagram.
- Library: The request timeout is now one absolute send-to-matching-response deadline, and well-formed 4E responses with another serial are discarded without restarting it.

## [3.1.0] - 2026-07-13

- Library: Self-test loopback now rejects declared-length, actual-length, trailing-data, and echo mismatches for synchronous and asynchronous calls.
- Library: Monitor cycle expected counts must total at least one and stay within the selected profile's monitor-registration limit.
- Docs: Clarified explicit monitor counts and that `U3En\HG` never changes or retries the fixed user-selected request target.

### BREAKING
- Library: Removed independent `setFrameType` and `setCompatibilityMode` controls. Normal clients derive both values from the required concrete PLC profile; controlled verification must use `setManualProfile(profile, frame, compatibility)` so manual wire selection cannot discard the profile.
- Library: Removed high-level read/write overloads that accepted a second request-time `PlcProfile`. Typed, named, and bit-in-word operations now derive their only execution profile from the client; offline read-plan compilation remains explicitly profile-bound and execution rejects client/plan mismatch.
- Library: Profile changes are rejected while an asynchronous request is active, and manual profile selection rejects unknown frame or compatibility enum values without altering the current decoder state.
- Library: Every asynchronous `begin*` call now rejects Busy before touching the active frame or decode destination; close/reconnect discards in-flight state, and Remote RESET closes transport after transmission.
- Library: `readNamed`, `Poller::readOnce`, and `writeNamed` now emit one random request or reject the complete operation before transport; fallback named reads, mixed write families, and bit-in-word read-modify-write are not hidden inside the helper.

- Library: `SlmpClient` construction now requires a concrete `PlcProfile` and a complete `TargetAddress`; the route is fixed for the client lifetime.
- Library: `DeviceAddress` and all `slmp::dev` factories now require and retain a concrete PLC profile. Its profile, device code, and wire number are private immutable state exposed through read-only accessors; passing an address to a client with a different profile is rejected before transport.
- Library: Removed profileless `parseAddressSpec`, `formatAddressSpec`, `normalizeAddress`, and `compileReadPlan` overloads, the `plcProfileLabel` alias, and `configureClientForPlcProfile`.
- Library: Removed `BlockWriteOptions` and `split_mixed_blocks`. Mixed block operations always use one protocol request.
- Library: Remote RUN and PAUSE now require typed mode arguments; Remote RUN also requires `RemoteClearMode`. Remote RESET exposes no wire-level options, completes after transmission without waiting for a response, and closes the transport before another request.
- Library: Removed `CpuModule` and all `readCpuBuffer*`/`writeCpuBuffer*` aliases. Live R120PCPU cross-writes proved that Extend Unit `0x0601/0x1601` and qualified `U3E0\HG` access different physical areas. Use `readExtendUnit*`/`writeExtendUnit*` for Extend Unit commands and qualified Extended Device APIs for HG.
- Library: Long-timer and long-retentive-timer helpers reject negative heads, zero counts, one-request-limit overflow, and point-count truncation before transport.
- Library: `ArduinoClientTransport` now requires a platform keepalive configurator and fails connection when the fixed 30-second TCP keepalive idle cannot be applied.
- Library: Removed localized end-code message compatibility hooks and language selection. Numeric end codes and stable `slmp_end_code_xxxx` keys remain.

### Added
- Library: Added `PlcProfileDescriptor` and `slmp::highlevel::plcProfileDescriptors()` for canonical SLMP profile metadata.

### Changed
- Tests: Removed the external cross-repository vector generator, copied generated header, and helper entry point. Cross-implementation verification is owned and executed independently of this library repository.
- Library: Communication timeout remains omittable with a 3000 ms default; explicitly setting zero is rejected.
- Library: Monitoring timer remains omittable with a four-second (`0x0010`) default.
- Library: Named/random snapshot helpers reject oversized plans instead of splitting them into multiple requests.
- Library: Arduino UDP local port zero now requests platform ephemeral-port assignment and is never replaced with the PLC remote port. Incoming datagrams are accepted only from the configured numeric remote IP address and port.
- Library: `ReconnectHelper` rejects a zero retry interval and retains the 3000 ms default when options are omitted.
- Library: Random/block writes reject duplicate or overlapping destinations, including Extended Device route-aware spans, and label operations validate abbreviation pointers and encoded data shape before transport.
- Library: Float32 direct APIs enforce the same profile-bound address guard as DWord APIs; Extended random APIs check the count-prefix buffer before writing; inconsistent hand-built read plans fail instead of synthesizing zero.
- Docs: Updated examples, user guides, API reference, protocol notes, and migration guidance for the overhaul contract.
- Tooling: The GXSIM3 validation executable now requires explicit host and port and rejects ports outside `1..65535` before creating its transport.
- Tooling: The write-capable 3E/4E matrix validator now also requires explicit host and a strict decimal port in `1..65535`; it no longer selects a localhost endpoint when arguments are omitted.


- Release: Bumped `library.json` and synchronized `library.properties` metadata to `3.1.0`.
- Tooling: Pinned canonical SLMP profile imports to published profile tag `v2.0.0`.
- Samples: Replaced deprecated `plcProfileLabel()` use with `plcProfileCanonicalName()` in the ESP32 high-level example.
- Docs: Updated the API stability and PlatformIO publishing policies for the stable 3.x release workflow, corrected the shared PLC setup link, and removed hand-maintained page navigation from `GETTING_STARTED.md`.

## [3.0.1] - 2026-07-10

### Changed
- Release: Bumped `library.json` and synchronized `library.properties` metadata to `3.0.1`.
- Library: Marked the unchanged `plcProfileLabel` alias deprecated in favor of `plcProfileCanonicalName`.
- Release: The release workflow now checks the PlatformIO registry before publishing so an existing version cannot be republished.

## [3.0.0] - 2026-07-10

### Changed
- Release: Bumped `library.json` and synchronized `library.properties` metadata to `3.0.0`.

### BREAKING
- Library: Breaking: `SlmpClient::setPlcProfile`, `setManualProfile`, and `highlevel::configureClientForPlcProfile` now return `Error` so invalid profiles are reported without silently resetting state.
- Migration: Check for `Error::Ok` after each profile-setting call. Invalid profiles leave the prior client configuration unchanged; callers must handle `Error::InvalidArgument` before starting communication.

### Added
- Library: Added `plcProfileCanonicalName`, `parsePlcProfile`, and `availablePlcProfiles` to the high-level profile API.

### Docs
- Docs: Clarified canonical profile names, display names, device-range labels, and connection-selectable profiles.

## [2.0.0] - 2026-07-06

### BREAKING
- Library: Removed short `slmp::module_io` aliases in favor of the canonical module I/O vocabulary.

| Removed name | Use instead |
| --- | --- |
| `ControlCpu`, `ConnectedCpu`, `Default` | `OwnStation` |
| `ActiveCpu` | `ControlSystemCpu` |
| `StandbyCpu` | `StandbySystemCpu` |
| `TypeACpu` | `SystemACpu` |
| `TypeBCpu` | `SystemBCpu` |
| `Cpu1` to `Cpu4` | `MultipleCpu1` to `MultipleCpu4` |

### Changed
- Release: Bumped PlatformIO and Arduino metadata to `2.0.0`; the PlatformIO package name remains `fa-yoshinobu/slmp-connect-cpp-minimal` because it is already published under that name.
- Library: Added `slmp::module_io` named constants for multi-CPU target routing while keeping `TargetAddress{}` on the default own station.
- Library: Synced the embedded SLMP capability fixture to `plc-comm-slmp-profiles` `v1.2.2`.
- Docs: Added the plc-comm family package matrix link to the README and updated PlatformIO install examples to `@^2.0.0`.
- Tooling: Changed the canonical profile update script default ref to `v1.2.2`.

## [1.2.1] - 2026-07-05

### Changed
- Release: Bumped package metadata to `1.2.1`.
- Tooling: Added release metadata synchronization from `library.json` so mirrored Arduino metadata stays aligned before release checks.
- CI: Added PlatformIO package packing and content checks to prevent development files or build outputs from entering published packages.
- CI: Added an optional PlatformIO registry publish path for release workflow dispatches using `PLATFORMIO_AUTH_TOKEN`.

## [1.2.0] - 2026-07-05

### Changed
- Release: Bumped package metadata to `1.2.0`.
- Tooling: Normalized line-ending handling in the canonical profile JSON update script so `-SourceRoot` runs no longer report false changes.
- Library: Synced the embedded SLMP capability fixture to `plc-comm-slmp-profiles` `v1.2.1`, including `display_name` labels and Ethernet unit profiles for RJ71EN71, LJ71E71-100, and QJ71E71-100 variants.
- Library: Added Ethernet-unit `PlcProfile` enum values and `slmp::highlevel::plcProfileDisplayName(profile)` for UI labels while keeping stored PLC profile values canonical.
- Docs: Documented the profile display-name helper and canonical-ID storage guidance.
- Tests: Added canonical fixture parity coverage for profile `display_name` values.
- Library: Added non-breaking SLMP specification-audit updates for point-limit guards and PLC error diagnostics.
- Library: Exposed structured PLC error information through `hasLastErrorInfo()` and `lastErrorInfo()` when a non-zero end-code response carries the 9-byte error information block.
- Library: Embedded the `plc-comm-slmp-profiles` `v1.1.0` built-in Ethernet capability table as static arrays and added strict profile guards to implemented high-level feature routes.
- Library: Added `Error::ProfileFeatureBlocked`, `setStrictProfile()`, `strictProfile()`, `hasLastProfileFeatureErrorInfo()`, and `lastProfileFeatureErrorInfo()` for profile guard diagnostics without using PLC end-code errors.
- Library: Enforced documented point limits before transport: iQ-F direct bit access is limited to 3584 points, and 008x extended random/monitor routes use the 96-point / weighted-960 / 94-bit limits.
- Library: Replaced series-only direct/random/monitor point limits with profile capability limits where available; limits remain enforced when strict profile is disabled.
- Library: Added canonical weighted random-word write limits for `melsec:iq-l` and `melsec:iq-f`, so mixed word/dword random writes are guarded before transport.
- Library: Added SLMP `S` step relay device-code support for reads and profile-specific write policy enforcement.
- Library: Enforced capability write policies independently of strict profile; `S` is read-only on iQ-R/iQ-L/MX/Q/L profiles and read-write on iQ-F.
- Library: Rejected profile-unsupported device families before transport while leaving device address upper-bound checks to application/live-probe code.
- Tooling: Changed the canonical profile update script default ref from `v1.0.0` to `v1.1.0`.
- Library: Rejected `G/HG` extended random bit writes; callers should use U-qualified word access for buffer-memory devices.
- Library: Aligned high-level long counter state metadata so `LCS/LCC` remain long-helper entries while using their direct bit-read route internally.
- Library: Applied the same read-only and qualified-only device guards to low-level link-direct writes.
- Library: Moved PLC profile selection into the core `SlmpClient` and moved Q/L profile block rejection to strict profile feature guards for all canonical Q/L profiles.
- Library: Rejected all transport sends when `SlmpClient` remains on `PlcProfile::Unspecified`; callers must select a canonical PLC profile before communication.
- Library: Made high-level communication overloads without an explicit profile use `client.plcProfile()` and reject unspecified clients before address parsing.
- Library: Made profile-less high-level read-plan compile overloads return `Error::InvalidArgument`; callers must compile plans with an explicit PLC profile.
- Library: Treat invalid `PlcProfile` enum values as unspecified instead of falling back to QnUDV defaults.
- Library: Batched named plain-bit reads through random word-read only for `SM/X/Y/M/L/F/V/B/SB`; `TS/TC/STS/STC/CS/CC/DX/DY` stay on direct bit reads.
- Docs: Documented profile-specific `S` write policy in supported-register, gotcha, and audit-reflection notes.
- Docs: Documented strict profile behavior, applied feature keys, and APIs intentionally outside the capability-feature guard.
- Docs: Removed the duplicated SLMP supported-register user page and linked users to the shared SLMP Profile Reference.
- Docs: Added a Usage Guide example showing how to read `lastEndCode()` and structured `lastErrorInfo()`.
- Docs: Added Usage Guide examples for `U...` module access, `U...HG` CPU-buffer access, and `J...` link direct extended devices.
- Docs: Removed the manual page-navigation block from Getting Started and rely on site navigation instead.
- Docs: Moved shared SLMP gotcha items to the common troubleshooting page and kept Gotchas focused on C++ minimal-specific behavior.
- Docs: Slimmed Gotchas to library-specific items and moved shared setup/end-code symptoms to the PLC Setup Guide.
- Docs: Standardized the Gotchas page structure with KV Host Link so library-specific caveats have the same destination across protocols.
- Docs: Clarified the ESP32/RP2040-class target focus while retaining Arduino-compatible transport naming for those cores.
- Docs: Added generated Doxygen-based API reference for the public C++ headers, with CI freshness validation.
- Docs: Fixed PowerShell placeholder text in maintainer publishing notes.
- Docs: Cleaned up maintainer notes and normalized the root TODO.
- Samples: Updated the low-level ESP32 sample to select `slmp::PlcProfile::IqR` instead of manually pairing frame type and compatibility mode.
- Tooling: Removed local absolute fallback tool paths from `run_ci.bat`.
- Tooling: Changed the canonical profile update script default ref from `main` to fixed tag `v1.0.0`; `SLMP_PROFILES_REF` can still override it.
- Tests: Added guard coverage for `S` read-only writes, high-level `S10:BIT` parsing, `G/HG` random bit write rejection, and low-level link-direct write rejection.
- Tests: Updated low-level C++ tests and socket integration tests to use canonical PLC profiles instead of manual frame/compatibility send paths.
- Tests: Added canonical capability fixture snapshot and capability profile guard coverage for block, type-name, monitor, link-direct, HG CPU-buffer, point-limit, and write-policy behavior.
- Tests: Added high-level unspecified-profile regression coverage for typed read/write, named read/write, and poller compile paths.
- Tests: Added invalid profile enum regression coverage for low-level sends and high-level defaults/configuration.
- Tests: Added named-read planning coverage for random-word-safe plain bit families versus the direct-bit-only families seen on R-series hardware.

## [1.1.1] - 2026-06-29

### Changed
- Release: Bumped PlatformIO and Arduino library metadata to `1.1.1`.
- Docs: Documented explicit address-string value-type requirements in user docs and public header comments.
- Samples: Updated high-level examples to use explicit value-type suffixes.

## [1.1.0] - 2026-06-29

### Fixed
- Library: Avoid overwriting the immediately previous `endCodeString()` result on consecutive calls, and add `formatEndCodeString()` for caller-owned output buffers.

### Changed
- Release: Bumped PlatformIO and Arduino library metadata to `1.1.0`.
- Library: Made high-level address parsing require explicit value type suffixes such as `:U`, `:S`, `:D`, `:L`, `:F`, or `:BIT`; bare devices no longer default to unsigned word, bit, or long-timer dword interpretations.
- Library: Removed embedded localized SLMP end-code message text; end-code helpers now return stable code-derived keys while message lookup hooks return `nullptr`.
- Docs: Updated maintainer notes and build configuration for the end-code key helper contract.

### Tests
- Tests: Updated high-level tests for explicit dtype requirements.
- Tests: Updated SLMP end-code helper coverage for code-derived keys and non-embedded messages.

## [1.0.0] - 2026-06-24

### Added
- Tests: Added RD device encoding coverage for `RD0` and `RD524287` in iQ-R and legacy modes.
- Tests: Added an iQ-R `read_words` frame case for `RD524286` with two points.

### Changed
- Release: Bumped PlatformIO and Arduino library metadata to `1.0.0` for the first stable release line.

### Fixed
- Tests: Fixed `testSharedGoldenFrames` dispatch in `tests/slmp_minimal_tests.cpp` to use `RD(524286)` for the new frame case instead of hardcoded `D(100)`.
