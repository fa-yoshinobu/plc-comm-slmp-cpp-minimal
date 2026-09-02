# SLMP C++ Minimal Quality Overhaul

This record preserves the approved target contract and verification state for the breaking quality overhaul. User documentation describes only the resulting supported behavior.

## DECISION-SLMP-ADDRESS-NAMING-001 — Separate direct devices from address specifications

Scope: public direct-device and typed/bit address parsing, formatting,
normalization, tests, generated API reference, and migration guidance.

Target contract: `DeviceAddress` represents only an unqualified device code and
number such as `D100` or `X10`. `parseDeviceAddress`, `formatDeviceAddress`, and
`normalizeDeviceAddress` are the canonical direct-device utilities.
`AddressSpec`, `parseAddressSpec`, `formatAddressSpec`, and `normalizeAddress`
remain the canonical typed/bit-expression utilities for forms such as
`D100:U` and `D50.A`. Qualified routes remain `ExtendedDeviceSpec` values and
are rejected by the direct-device parser.

Compatibility impact: the existing types and AddressSpec utilities retain
their names and signatures. The direct-device utilities are additive; no
synonym type, parser, formatter, or compatibility alias is introduced.

Acceptance criteria:

1. `D100` and `X10` round-trip through the direct-device APIs with the selected
   profile's numbering rules.
2. `D100:U` and `D50.A` round-trip only through the AddressSpec APIs and are
   rejected by the direct-device parser.
3. `J1\X10` and `U0\G100` are rejected by the direct-device parser.
4. Parsing and formatting do not construct requests or alter device code,
   address, route, or wire behavior.
5. Public headers and generated API reference contain only the two existing
   address types and their uniquely named canonical utilities.

Live PLC disposition: no live PLC verification is required. These pure
address-text utilities do not send requests, and all existing request paths
and wire codecs are unchanged.

- [x] Implementation completed without duplicate address types or aliases.
- [x] Acceptance tests and relevant repository checks passed.
- [x] Codex self-review completed against the approved contract and actual diff.
- [x] Wire-preserving live PLC disposition recorded.
- [x] User guide, migration note, changelog, and generated API reference agree.
- [x] Final acceptance criteria verified.

## SLMP-CPP-EXTENDED-20260903 — Semantic Extended Device surface

Scope: `SL-NAME-001`, `SL-API-001`, `SL-API-006`, `SL-API-007`,
`SL-API-008`, `SL-CONVENIENCE-001`, and the C++ portion of
`DECISION-SLMP-PUBLIC-API-001`.

Target contract: `ExtendedDeviceSpec` is the canonical qualified-address type.
`readWordsExtended` / `writeWordsExtended` accept module-buffer `Un\G`,
`U3En\G`, and `U3E0\HG` through `U3E3\HG`, plus link-direct Word devices.
`readBitsExtended` / `writeBitsExtended` accept link-direct bit devices only.
`writeBitInWordExtended` and `BitInWordWriteOperation::beginExtended` preserve
the established mandatory read/write order, one absolute deadline, no retry,
and outcome-unknown behavior. `readLatestSelfDiagnosisErrorCode` reads exactly
one raw Word from `SD0` in one ordinary Direct Read request.

Compatibility impact: the six raw module-buffer and ten raw link-direct public
entries are removed without aliases; callers pass one `ExtendedDeviceSpec`
instead. The fourteen Memory / Extend Unit public methods for commands
`0x0601`, `0x0613`, `0x1601`, and `0x1613` are removed without replacement or
compatibility wrappers. `ExtDeviceSpec` remains an alias of the same canonical
type, and the four old `...Ext` random/monitor names plus their four `begin...`
counterparts delegate directly to the corresponding `...Extended` methods.

Acceptance criteria: the public headers and generated reference contain no raw
route-field or removed Memory / Extend Unit entries; valid semantic routes
retain the established command, subcommand, payload, validation, timeout, and
error behavior; invalid unit, HG selector, address span, count, and mixed route
are rejected before transport; canonical and migration names produce identical
frames and errors; tests cover the synchronous and asynchronous routes and the
one-request `SD0` helper.

Live PLC disposition: no new live communication is required. The semantic entries
reuse the already-covered route codecs without changing command, subcommand, or
payload encoding; the other changes remove public entry points or expose `SD0`
through the established single Direct Read path.

- [x] Implementation and public-surface cleanup completed.
- [x] Acceptance tests, public-header conformance, and repository checks passed.
- [x] Codex self-review completed against the approved contract and actual diff.
- [x] Live PLC verification disposition recorded for the wire-preserving changes.
- [x] User guide, migration note, changelog, and generated API reference agree.
- [x] Final acceptance criteria verified.

## SLMP-BIT-RMW-20260807 — Complete-route bit-in-word contract

Scope: direct, U-qualified module-buffer, and J-qualified link-direct complete-word routes; synchronous and non-blocking high-level APIs.

Target contract: `writeBitInWord` and `writeBitInWordExtended` prevalidate their complete immutable route and both requests, own one local client turn, and use one absolute deadline after admission. A successful read always produces exactly one write even when unchanged. The pair is not PLC-atomic, never retries, and an unconfirmed possibly transmitted write is `OutcomeUnknown`. `BitInWordWriteOperation` exposes Direct and semantic Extended routes under the same contract.

Compatibility impact: qualified complete-word routes no longer require callers to recreate the RMW sequence, and the compound timeout no longer restarts between read and write.

Acceptance criteria: every supported complete-word device route has sync and non-blocking coverage; invalid routes send zero requests; valid routes preserve their exact qualification across one read and one write.

- [x] Implementation completed for Direct, module-buffer, and link-direct routes.
- [x] Targeted route and API tests completed.
- [x] Full repository release gate completed.
- [x] User, generated API, changelog, and migration sources updated.

Release-gate evidence (2026-08-07): `release_check.bat --with-platformio` passed the host,
socket-integration, documentation, source-package, registry-duplicate, and maintained ESP32
PlatformIO build checks for candidate `5.0.0`.

## CPP-OH-001 — Required connection identity

Scope: `SlmpClient`, `TargetAddress`, connection setup, examples, and generated API documentation.

Target contract: construction requires one concrete PLC profile and all four target-route fields. The target is fixed for the client lifetime. Port remains required by `connect`; zero, empty host, invalid profile, and unusable buffers fail before transport.

Compatibility impact: the former five-argument constructor, post-construction target setter, and independent `setFrameType`／`setCompatibilityMode` controls are removed. Controlled manual frame selection uses `setManualProfile(profile, frame, compatibility)` so the concrete profile is never discarded.

Acceptance criteria:

1. Constructing a client without profile or target is a compile-time error.
2. `PlcProfile::Unspecified`, empty host, and port zero cannot reach transport connection or request transmission.
3. Generated API documentation contains the required constructor arguments and no target setter.
4. Runnable socket validation, including the write-capable matrix tool, requires explicit host and port and rejects a missing/out-of-range port before connection.
5. Normal profile selection derives frame/compatibility, while manual selection requires the concrete profile in the same call; no public per-axis setter can create an `Unspecified` client.
6. Unknown manual frame/compatibility enum values and all profile changes during an active request are rejected without changing profile, frame, or compatibility state.

## CPP-OH-002 — Profile-bound semantic addresses

Scope: `DeviceAddress`, `AddressSpec`, device factories, standalone address utilities, read plans, and every direct-device send path.

Target contract: semantic addresses immutably retain their canonical PLC profile, device code, and wire number. Read-only `profile()`, `code()`, and `number()` accessors expose those values. Standalone parsing, formatting, normalization, and plan compilation require a profile. A client/address or client/plan profile mismatch returns `InvalidArgument` before transport.

Compatibility impact: profileless device factories and standalone address overloads are removed. Public field reads migrate to the accessors; direct field mutation is removed, so changing any component requires constructing a new semantic address.

Acceptance criteria:

1. `X10` parsed for iQ-R retains numeric 16; the iQ-F parse retains numeric 8.
2. Formatting an address with a different profile is rejected.
3. Direct, random, block, monitor, high-level named, and compiled-plan paths reject profile mismatch without sending.
4. Generated API documentation exposes only the required constructor and read-only accessors; no public mutable profile, code, or number field exists.

## CPP-OH-003 — One call, one request

Scope: named/random reads and writes, continuous operations, and mixed block writes.

Target contract: no public chunked API, hidden chunk loop, split option, split fallback, or automatic retry may convert one library call into multiple SLMP requests. Oversized input is rejected before transport.

Compatibility impact: chunked helpers, `BlockWriteOptions`, and `split_mixed_blocks` are removed.

Acceptance criteria:

1. A mixed word/bit block write produces exactly one `1406` request.
2. Named read/write emits one random request or rejects the complete operation before transport.
3. An oversized or fallback named/random plan produces zero requests and returns `InvalidArgument`.
4. Source and user documentation contain no split or chunk API recommendation.

## CPP-OH-004 — Explicit remote-control intent

Scope: synchronous and asynchronous Remote RUN, PAUSE, and RESET APIs.

Target contract: RUN requires `RemoteMode` and `RemoteClearMode`; PAUSE requires `RemoteMode`; unknown enum values fail before transport. RESET fixes command `1006`, subcommand `0000`, request data `0001`, and completes after transmission without waiting for a response.

Compatibility impact: Boolean/default/magic-number remote arguments and RESET response options are removed.

Acceptance criteria:

1. All three clear modes and both operation modes encode their documented wire values.
2. Undefined enum values produce zero transport writes.
3. RESET sends the fixed frame and does not turn the specified no-response behavior into a timeout.

## CPP-OH-005 — Timing, UDP, reconnect, and end-code surface

Scope: timeout, monitoring timer, Arduino TCP keepalive, UDP binding, reconnect helper, and optional end-code helpers.

Target contract: omitted communication timeout is 3000 ms; omitted monitoring timer is `0x0010`; timeout zero and reconnect interval zero are invalid. TCP connection requires successful application of a 30-second keepalive idle through the platform adapter. UDP local port zero is passed to the UDP stack for ephemeral assignment. Localized message/language hooks are absent while numeric code and stable key remain.

Compatibility impact: end-code compatibility hooks are removed; explicit zero reconnect/timeout configurations are rejected.

Acceptance criteria:

1. Default and zero-value timing/reconnect cases are host-tested.
2. ESP32 builds compile the supplied WiFiClient keepalive configurator, and a missing or failed configurator cannot leave an open TCP connection.
3. Arduino UDP source inspection and adapter tests show remote port is never substituted for local zero.
4. API-reference generation contains stable end-code helpers and no language/message hooks.

## CPP-OH-006 — Explicit write targets

Scope: random writes, block writes, and label abbreviation inputs.

Target contract: random/block writes reject duplicate or overlapping destinations before transport. Label and abbreviation counts, pointers, names, units, lengths, and data sizes are validated before encoding.

Compatibility impact: previously tolerated malformed label inputs and overlapping writes are rejected.

Acceptance criteria:

1. Word/DWord random overlap, duplicate bit writes, and overlapping block ranges produce zero requests.
2. A non-zero abbreviation count with a null pointer and an empty label are rejected without dereference or transport.

## CPP-OH-006A — Required long-timer range

Scope: blocking and asynchronous long-timer/long-retentive-timer helpers and their coil/contact projections.

Target contract: every call explicitly supplies the head number and multi-point count. The head must be non-negative, the count must be positive, and four words per timer must fit the active profile's one-request direct-word limit without integer truncation.

Compatibility impact: omitted head/count values remain compile errors; calls above the one-request limit are rejected instead of emitting a wrapped or oversized request.

Acceptance criteria:

1. Negative heads, zero counts, 241 timers, and values that previously truncated through `uint16_t` produce zero requests.
2. Explicit LTN10 and LSTN0 single-point calls encode heads 10 and 0, the correct device family, and exactly four word points.
3. Blocking and begin/state projection helpers share the same validation.

## CPP-OH-007 — Client-bound high-level execution profile

Scope: typed read/write, named read/write, bit-in-word write, examples, and generated API documentation.

Target contract: every high-level operation that can communicate derives its profile, frame, compatibility, device layout, and subcommand family from the client profile. No communicating overload accepts a second `PlcProfile`. Offline address normalization and read-plan compilation remain explicitly profile-bound because they do not own a client; executing a compiled plan requires an exact client/plan profile match.

Compatibility impact: remove the `readTyped`, `writeTyped`, `writeBitInWord`, `readNamed`, and `writeNamed` overloads that accepted both a client and a separate profile. Callers remove the profile argument after constructing the client with the intended canonical profile.

Acceptance criteria:

1. The public header and generated API reference expose no communicating high-level overload with both `SlmpClient&` and `PlcProfile`.
2. Examples invoke typed and named operations through client-derived overloads only.
3. Offline plans retain their profile and `readNamed(client, plan, ...)` rejects a mismatch before transport.
4. Host, Arduino, socket-integration, example, and generated-API gates pass.

## CPP-SERIAL-001 — Complete fixed-capacity preflight

Scope: every synchronous/asynchronous SLMP request builder, 3E/4E framing,
stream/UDP transport ceilings, response framing, label operations, monitor
output, and caller-owned result storage.

Target contract: before request encoding, 4E serial allocation, request-state
publication, or transport activity, the client proves the effective minimum of
the profile point limit, protocol field limit, transport complete-frame limit,
TX capacity, RX capacity, and caller output capacity. SLMP Ethernet has no
byte-stuffing expansion. RX reserves the larger of the maximum success data or
the nine-byte PLC error-information area.

Compatibility impact: buffers that could encode only a command payload but not
the complete frame now fail with `BufferTooSmall`. `readRandomLabels` requires
an explicit maximum encoded response-data bound, and `runMonitorCycle` requires
independent word/DWord output capacities. Oversized operations are not split.

Acceptance criteria:

1. Exact 3E/4E complete-frame and maximum-response capacities are accepted;
   one byte less is rejected before any frame, serial, state, output, or send
   mutation.
2. Every read reserves success data or the complete PLC error-information
   shape, whichever is larger.
3. Exact maximum profile point counts decode successfully when buffers fit;
   one point beyond the profile/protocol limit returns `InvalidArgument` with
   zero new requests.
4. Variable label results cannot exceed the caller-declared response-data
   bound, and all caller output capacities are checked independently.

- [x] Implementation completed in this repository.
- [x] Tests added or updated for every acceptance criterion.
- [x] Static, unit, socket integration, generated API, example, and package/build checks passed.
- [x] Codex self-review completed against the approved contract and cross-language consistency requirements.
- [x] Live PLC checks are not required; all capacity behavior is deterministic and transport-mocked.
- [x] Documentation, migration notes, changelog, and generated API reference agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

## CPP-SERIAL-002 — One absolute transaction deadline

Scope: asynchronous core state machine, synchronous wrappers, partial TX/RX,
3E/4E response framing and correlation, foreign-frame discard, response decode,
timeout closure, and explicit connection behavior.

Target contract: one monotonic deadline begins immediately before the first
transport write attempt. It is never restarted by progress or an unrelated
response and covers the request through complete decoding. Expiry closes the
transport generation and never retries. Explicit `connect()` is outside a
transaction; its blocking bound belongs to the selected `ITransport`, while
`setTimeoutMs()` configures the SLMP transaction deadline.

Compatibility impact: delay between `begin*` admission and the first
`update()` no longer consumes the transaction budget. Trickle progress and
foreign-response floods cannot extend the configured deadline, and timed-out
connections cannot be reused without reconnecting.

Acceptance criteria:

1. A delayed first `update()` starts, rather than expires, the deadline.
2. Zero/partial write, partial prefix/body read, and foreign frame progress do
   not extend the deadline.
3. Timeout closes the transport, performs no automatic retry, and leaves the
   client idle for an explicit reconnect.
4. State-changing operations that may have sent a byte retain Timeout as the
   structured reason of `OutcomeUnknown`.

- [x] Implementation completed in this repository.
- [x] Tests added or updated for every acceptance criterion.
- [x] Static, unit, socket integration, generated API, example, and package/build checks passed.
- [x] Codex self-review completed against the approved contract and cross-language consistency requirements.
- [x] Live PLC checks are not required; deadline and closure behavior is deterministic and transport-mocked.
- [x] Documentation, migration notes, changelog, and generated API reference agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

## GOAL-SLMP-CPP-SYNC-WAIT-001 — Cooperative synchronous waiting

Implementation scope: `SlmpClient` synchronous wrappers and private wait
driver, the required `ITransport` surface, supplied Arduino TCP/UDP adapters,
repository socket/fake transports, host and Arduino regressions, user
documentation, generated API reference, and changelog.

Target contract: every synchronous request is completed through one private
driver. Each cycle calls `update()` first. If the operation is still active and
that cycle made no protocol or transport progress, the driver calls the
required `ITransport::cooperativeWait(maximum_wait_ms)` exactly once. Under the
later PERF-006 decision, the first no-progress observation passes `0` for a
scheduler yield, consecutive no-progress passes at most `1`, and any progress
resets the phase to yield-first. Positive bounds never exceed the remaining
wrap-safe absolute transaction deadline. No wait occurs after completion,
failure, disconnect, or deadline expiry. The wait does not send, receive,
retry, replay, complete, or mutate an SLMP request. Asynchronous
`begin*`/`update()` remains caller-driven and never invokes the wait hook.
Request admission does not consume timeout; the deadline starts immediately
before the first transport write attempt.

Compatibility impact: this is a source-breaking interface change. Every
custom `ITransport` must add `cooperativeWait(uint32_t)`. Host adapters should
yield or use bounded readiness waiting. Embedded adapters should service their
scheduler/network stack without a long uninterruptible delay. An empty no-op
that permits unbounded synchronous spinning is nonconforming.

Acceptance criteria:

1. Omitting `cooperativeWait` leaves a custom transport abstract; every
   supplied, test, tool, and documented transport implements it explicitly.
2. Immediate send/read progress and completion/failure invoke no wait;
   repeated no-progress cycles invoke exactly one wait per cycle.
3. First no-progress uses bound `0`; a consecutive no-progress observation uses
   at most `1`; positive bounds do not exceed the remaining absolute deadline,
   and timeout behavior remains correct across `uint32_t` wrap.
4. Partial send/receive progress does not wait. Read-only and state-changing
   success/failure preserve the established error and outcome contracts.
5. The wait hook itself performs no send, receive, state transition, retry, or
   replay. Supplied Arduino TCP/UDP adapters yield to the platform for at most
   one millisecond per call.
6. Asynchronous callers never enter the synchronous wait hook, including a
   no-progress update cycle.
7. User documentation, generated API, migration guidance, and changelog state
   the required custom-transport migration and synchronous/asynchronous split.

- [x] Implementation completed in this repository.
- [x] Tests added or updated for every acceptance criterion.
- [x] Relevant static, unit, socket integration, generated API, example, PlatformIO, and package/build checks passed on this source state.
- [x] Codex self-review completed against the approved contract and cross-language consistency requirements.
- [x] Live PLC checks are not required; wait scheduling and deadline bounds are deterministic transport concerns with no protocol/hardware behavior change.
- [x] Documentation, migration notes, changelog, and generated API reference agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

Self-review disposition:

- Accepted and corrected: progress inference now includes state, partial-byte
  offset, and complete TX/RX counters, so a consumed foreign response is never
  mistaken for a no-progress cycle merely because request reception continues.
- Accepted: a disconnected transport skips the wait hook; the next update
  applies the existing transport-failure/outcome classification and retires
  the request without delaying or retrying it.
- Rejected: calling the wait hook after every active update would add latency
  after partial send/read progress and violate the approved one-call-only-on-
  no-progress contract.
- No finding was deferred. The consolidated verification passed the GCC and
  MSVC host builds, host/Arduino/socket tests, generated API freshness, both
  ESP32 builds, six PlatformIO static-analysis environments, native packed-
  artifact consumer, and worktree source-archive contract.

## CPP-SERIAL-006 — Busy-first ownership and independent instances

Scope: all low-level `begin*` operations, synchronous state-projection helpers,
communicating high-level helpers, `connect()`, request/output state, and
multiple `SlmpClient` instances.

Target contract: an invocation against an active client returns `Busy` before
argument parsing, request/output mutation, serial allocation, connection
replacement, or transport activity. A client is not cross-thread safe;
independent clients with independent transports and buffers progress
independently.

Compatibility impact: invalid arguments submitted while another request is
active are not diagnosed until the active operation finishes. Applications
must serialize each instance or allocate one complete instance per task.

Acceptance criteria:

1. Busy rejection preserves the active frame, serial, decode destination,
   caller outputs, counters, transport, and eventual original result.
2. High-level helpers return Busy before parsing and do not clear snapshots.
3. `connect()` while busy returns false/Busy without transport connection or
   close activity.
4. Two independent clients can be active and complete without shared state.

- [x] Implementation completed in this repository.
- [x] Tests added or updated for every acceptance criterion.
- [x] Static, unit, socket integration, generated API, example, and package/build checks passed.
- [x] Codex self-review completed against the approved contract and cross-language consistency requirements.
- [x] Live PLC checks are not required; admission and ownership behavior is deterministic and transport-mocked.
- [x] Documentation, migration notes, changelog, and generated API reference agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

## CPP-ERROR-001 — Stable timeout and outcome classifications

Scope: public `Error` values, `lastError()`, `lastOutcomeUnknownReason()`,
transport retirement, synchronous/asynchronous results, and retry guidance.

Target contract: Timeout, Closed, NotConnected, TransportError, ProtocolError,
PlcError, Busy, and OutcomeUnknown are machine-readable and distinct. A read
timeout remains Timeout. If a state-changing request may have sent a byte, a
later timeout/close/transport/protocol failure returns OutcomeUnknown and
retains the originating reason. No automatic resend occurs.

Compatibility impact: callers must branch on enum values rather than messages,
reconnect after transport retirement, and never automatically retry
OutcomeUnknown.

Acceptance criteria:

1. All listed public conditions are pairwise distinguishable without message
   matching.
2. Pre-send timeout sends no bytes; a read timeout after send remains Timeout;
   a possibly sent state change reports OutcomeUnknown with reason Timeout.
3. Timeout/close retires the active transport generation and never resends.
4. User documentation gives explicit safe-retry guidance and describes the
   transport-owned explicit-connect bound.

- [x] Implementation completed in this repository.
- [x] Tests added or updated for every acceptance criterion.
- [x] Static, unit, socket integration, generated API, example, and package/build checks passed.
- [x] Codex self-review completed against the approved contract and cross-language consistency requirements.
- [x] Live PLC checks are not required; error classification is deterministic and transport-mocked.
- [x] Documentation, migration notes, changelog, and generated API reference agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

## CPP-AGGREGATE-001 — Single-request API boundary

Scope: low-level reads/writes, block/random/label/monitor methods, high-level
named operations, the device-range evidence aggregate, the explicit
`writeBitInWord` and address-form `writeTyped(... .bit ...)` bit-in-word
read-modify-write entries, and oversized plans.

Target contract: low-level and named collection APIs emit exactly one request
or reject before transport; they never split, retry, or expose a partial
aggregate result. `readDeviceRangeCatalogForPlcProfile` is the one explicit
read-only evidence aggregate: it prevalidates the complete profile/rule/bounded
probe decision plan, owns one synchronous client turn, preserves declared row
order, stops on the first non-PLC-NG error, and publishes no partial catalog.
Its multiple live reads are explicitly non-atomic. `writeBitInWord` is a
separately named, documented two-request read-modify-write helper rather than a
collection splitter. Address-form `writeTyped` uses that same behavior only for
`.bit` addresses. Both entry points are explicitly non-atomic and never retry
automatically; ordinary typed writes remain single-request.

Compatibility impact: callers needing several requests must issue, order, and
account for them explicitly, including each operation's possible
OutcomeUnknown result. Oversized named/ordinary collections are rejected.

Acceptance criteria:

1. Every low-level and named collection call emits at most one wire request.
2. Invalid or oversized complete plans produce zero requests and do not expose
   partial results.
3. State-changing collections that cannot fit one request fail before
   transport; no automatic write splitting exists.
4. Documentation classifies `writeBitInWord` and address-form `writeTyped`
   with `.bit` as explicit non-atomic reads followed by writes, while ordinary
   typed writes remain single-request; neither is described as an aggregate
   transaction.
5. The device-range evidence aggregate prevalidates its complete bounded plan,
   owns an uninterrupted supported-use client turn, preserves catalog row and
   deterministic probe order, propagates intermediate timeout/transport/
   protocol/lifecycle/local errors, and leaves caller output unchanged unless
   all reads complete.

- [x] Implementation completed in this repository; the one read-only evidence aggregate is explicit and all other collection APIs are single-request.
- [x] Tests added or updated for every acceptance criterion.
- [x] Static, unit, socket integration, generated API, example, and package/build checks passed.
- [x] Codex self-review completed against the approved contract and cross-language consistency requirements.
- [x] Live PLC checks are not required; request count and pre-send rejection are deterministic and transport-mocked.
- [x] Documentation, migration notes, changelog, and generated API reference agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

## CPP-DOC-001 — Generated high-level API coverage

Scope: Doxygen XML ingestion, the generated `API_REFERENCE.md`, high-level
public source comments, documentation freshness, and generator regression
coverage.

Target contract: the generated reference renders public members assigned to a
Doxygen API group, including every public high-level free function. It clearly
distinguishes one-request named and ordinary typed operations, the explicit
read-only non-atomic device-range aggregate, and both public entries to the
two-request non-atomic bit-in-word read-modify-write behavior.

Compatibility impact: none. This corrects incomplete and ambiguous generated
documentation without changing runtime behavior or the public C++ API.

Acceptance criteria:

1. Doxygen `group` compounds render as stable API-group sections instead of
   being silently discarded.
2. The generated reference contains `readNamed`, `writeNamed`, `readTyped`,
   `writeTyped`, `writeBitInWord`, and
   `readDeviceRangeCatalogForPlcProfile` with their public signatures.
3. The generated descriptions classify request count, aggregation, atomicity,
   retry, and partial-result behavior accurately for those entry points.
4. A generator regression test fails if group rendering, required high-level
   symbols, or the required contract classifications disappear.

Self-review finding disposition: accepted. The generator filtered out
Doxygen `group` compounds, and the high-level overview mentioned only the
explicitly named `writeBitInWord` entry even though address-form `writeTyped`
with `.bit` intentionally selects the same runtime read-modify-write path.

Verification evidence (2026-08-01): the generator regression and freshness
checks passed; the Doxygen/public-reference comparison found all 20 high-level
function declarations from the 26-member `SLMP_HighLevel` group and no missing
entry. Host/Arduino tests, socket integration, MSVC Release CMake/CTest,
PlatformIO package inspection plus its native consumer build, worktree source
archive reconstruction plus extracted-source validation, Python compilation,
and `git diff --check` passed. Final diff review confirmed no runtime source or
public signature change for this item.

- [x] Implementation completed in this repository; runtime code is unchanged.
- [x] Tests added or updated for every acceptance criterion.
- [x] Relevant static, unit, integration, generated-document, build, package, and source checks passed.
- [x] Codex self-review completed against the corrected generated public surface and cross-document consistency.
- [x] Live PLC checks are not required; this is deterministic documentation-generation behavior with no runtime change.
- [x] Source comments, user documentation, migration notes, and changelog agree with the target contract.
- [x] Final acceptance criteria verified and the item marked complete.

## CPP-DOC-002 — Packed bit-block write documentation

Scope: `DeviceBlockWrite`, `slmp::dev::blockWrite`, generated API reference,
and the existing block-write wire vector.

Target contract: one `bit_blocks` point is one packed `uint16_t` containing the
states of 16 consecutive bit devices. Every pattern from `0x0000` through
`0xFFFF` is valid and is serialized little-endian without normalization. This
wire-level block API remains distinct from direct and random bit-write APIs,
which accept one C++ `bool` value per device.

Compatibility impact: none. The implementation already writes every bit-block
element unchanged; this removes a generated documentation restriction that
incorrectly described each packed element as limited to `0` or `1`.

Acceptance criteria:

1. Public source comments and generated API documentation define a bit-block
   element as one packed 16-device point with the full `uint16_t` pattern range.
2. Documentation distinguishes packed block elements from one-`bool`-per-device
   direct and random writes and contains no `0`/`1`-only instruction for block
   elements.
3. The API-generator regression checks both the required packed-word wording
   and removal of the incorrect restriction.
4. The existing host block-write vector continues to encode the non-boolean
   pattern `0x0005` unchanged as wire bytes `05 00`.

Self-review finding disposition: accepted. The `blockWrite` Doxygen comment
contradicted the approved packed-word contract, the actual encoder, the host
wire vector, and the changelog.

Verification evidence (2026-08-01): source review confirmed
`beginWriteBlock` passes each `bit_blocks[i].values[j]` directly to
little-endian `writeLe16`. The host suite passed its non-boolean `0x0005`
bit-block vector and exact `05 00` payload comparison. API-generator tests and
freshness, the complete host/Arduino/socket gate, PlatformIO package inspection
and native consumer build, worktree source-archive reconstruction and
extracted-source validation, and final whitespace review passed.

- [x] Implementation completed in this repository; runtime code is unchanged.
- [x] Tests added or updated for every acceptance criterion.
- [x] Relevant block-write vector, host, generated-document, package, and source checks passed.
- [x] Codex self-review completed against the approved packed bit-block contract.
- [x] Live PLC checks are not required; the correction describes deterministic existing wire encoding.
- [x] Source comments, generated API reference, maintainer record, and changelog agree with the target contract.
- [x] Final acceptance criteria verified and the item marked complete.

## Claude finding remediation

### SLMP-C06 — Send-only RESET invalidates transport

- Scope: synchronous/asynchronous Remote RESET.
- Target: close transport immediately after the fixed frame is fully transmitted so a delayed 3E response cannot satisfy another request.
- Compatibility: callers reconnect explicitly before another operation.
- Acceptance: RESET sends once, becomes Idle/Ok, reports disconnected, and a following begin call returns `NotConnected` without another write.
- [x] Implementation completed.
- [x] Regression test completed.
- [x] Full release gate and generated documentation completed.

### SLMP-C09 — Close/reconnect discards in-flight state

- Scope: `close`, `connect`, reconnect helper interaction, asynchronous state.
- Target: reset state, transferred-byte offset, and decode context; an interrupted operation records `TransportError`.
- Compatibility: reconnect never resumes an old request on a new connection.
- Acceptance: partial send followed by close/connect is not Busy, sends no old tail, and the next complete request succeeds.
- [x] Implementation completed.
- [x] Partial-send regression test completed.
- [x] Full release gate and generated documentation completed.

### SLMP-C10 — Busy rejection preserves active request ownership

- Scope: every public `begin*` operation.
- Target: return `Busy` before modifying `tx_buffer_` or `async_ctx_` while another request is Sending or Receiving.
- Compatibility: invalid second-call arguments are not evaluated until the active operation is complete.
- Acceptance: second begin calls during Sending and Receiving leave the frame/serial/output destination unchanged and the original exchange completes normally.
- [x] Implementation completed through the common feature guard and explicit non-feature guards.
- [x] Sending/Receiving regression test completed.
- [x] Full release gate and generated documentation completed.

### SLMP-C12 — Extended random writes reject overlap

- Scope: Extended Device random word/DWord/bit writes.
- Target: route identity plus device span determines duplicates and overlap; distinct module/link routes remain independent.
- Compatibility: ambiguous last-writer-wins Extended requests are rejected.
- Acceptance: duplicate word, word/DWord overlap, and duplicate bit destinations fail before write; equal device numbers on distinct routes remain valid.
- [x] Implementation completed.
- [x] Regression tests completed.
- [x] Full release gate and generated documentation completed.

### SLMP-C17 — Float32 paths enforce profile-bound addresses

- Scope: `beginReadFloat32s` and `beginWriteFloat32s`.
- Target: reuse the same read/write validation as DWord access, including profile equality and device policy.
- Compatibility: a float address constructed for another profile is rejected before transport.
- Acceptance: mismatched float read/write returns `InvalidArgument` and writes zero frames.
- [x] Implementation completed.
- [x] Regression test completed.
- [x] Full release gate and generated documentation completed.

### SLMP-C18 — Arduino UDP validates response source

- Scope: `ArduinoUdpTransport::available` and numeric UDP endpoint selection.
- Target: expose only datagrams from the configured remote IP and port; drain all others.
- Compatibility: Arduino UDP host input must be a numeric IP address so source equality is deterministic.
- Acceptance: wrong IP and wrong port packets return unavailable; the matching source is accepted.
- [x] Implementation completed.
- [x] Fake-UDP source tests completed.
- [x] Full release gate and generated documentation completed.

### SLMP-C34 — Extended random prefix buffer is bounds checked

- Scope: Extended random read, word/DWord write, and bit write begin paths.
- Target: require at least two TX bytes before writing count fields and before any capacity subtraction.
- Compatibility: undersized caller buffers return `BufferTooSmall` without mutation.
- Acceptance: a one-byte TX buffer returns `BufferTooSmall` for all three paths and retains its sentinel byte.
- [x] Implementation completed.
- [x] Regression test completed.
- [x] Full release gate and generated documentation completed.

### SLMP-C35 — Read plans cannot synthesize missing values

- Scope: `highlevel::readNamed(client, plan, out)`.
- Target: use checked map lookup for every plan entry and return `InvalidArgument` when its batch omitted the device.
- Compatibility: malformed hand-built public plans no longer produce fabricated zero values.
- Acceptance: an entry absent from its batch vector returns `InvalidArgument` with an empty snapshot and zero transport writes.
- [x] Implementation completed.
- [x] Regression test completed.
- [x] Full release gate and generated documentation completed.

### SLMP-C36 — UDP bind failure is pinned fail-closed

- Scope: Arduino UDP connection tests.
- Target: a failed `UDP::begin` leaves the transport disconnected and prevents sending.
- Compatibility: none; this fixes missing evidence for existing behavior.
- Acceptance: fake `begin_result=0` makes connect false and `writeAll` false.
- [x] Existing implementation confirmed.
- [x] Regression test added.
- [x] Full release gate and generated documentation completed.

## Verification checklist

- [x] Implementation completed for CPP-OH-001 through CPP-OH-007 in this repository.
- [x] Tests added or updated for the machine-verifiable host acceptance criteria.
- [x] Host unit tests, Arduino transport tests, socket integration scenarios, generated API check, device-range parity, compile-only tools, and snapshot example passed.
- [x] ESP32 low-level, high-level, and polling/reconnect builds passed; PlatformIO package archive creation and content inspection passed.
- [x] PlatformIO static analysis completed — every environment has an explicit owner-source `check_src_filters` list, dependency packages are excluded, and all six environments passed Cppcheck with zero medium/high defects.
- [x] WIZnet W6300 Pico2 build completed — the configured PlatformIO environment built successfully and was uploaded through COM6 on 2026-07-12.
- [x] Codex self-review completed against the approved contract and cross-language consistency requirements.
- [x] Claude source review completed and findings preserved in the archived workspace record `CLAUDE_SLMP_RESULT.txt` and the workspace disposition record.
- [x] Codex accepted and resolved C++ findings 6/9/10/12/17/18/34/35/36 and reran the full release gate.
- [x] Required live-PLC checks passed — W6300 UDP and the ESP32 TCP keepalive and UDP ephemeral-binding checks passed; the earlier ESP32-only `unverified` release disposition was superseded by the 2026-07-17 StampPLC evidence below.
- [x] Documentation, migration notes, changelog, examples, and generated API reference agree with implementation.
- [x] Final acceptance criteria verified and the item marked complete.

## CPP-LABEL-001 — Deterministic label-command wire contract

Scope: blocking and asynchronous array/random label read and write APIs.

Target contract: implement `GOAL-SLMP-LABEL-001` from the workspace decision record. Unit `0` is a
logical bit count padded per 16 bits, unit `1` is a logical byte count padded per two bytes, caller
write buffers are exact and even, and response count/metadata/length/trailing data are validated.

Compatibility impact: zero lengths, odd random-label data, unpadded array data, and malformed or
uncorrelated responses that were previously tolerated now return `InvalidArgument` before transport
or `ProtocolError` during response validation.

Acceptance criteria:

1. The shared bit and byte boundary vectors produce the approved padded wire lengths.
2. Invalid caller data produces no transport write.
3. Response count, array metadata, positive/even length, truncation, and full consumption are checked.
4. Unknown data type IDs and random spare values remain observable.

- [x] Implementation completed in this repository.
- [x] Tests added for every local acceptance criterion.
- [x] Host, Arduino, socket integration, generated API, PlatformIO, and package checks passed.
- [x] Codex self-review completed and accepted findings corrected.
- [x] Live PLC verification is not required for deterministic arithmetic and injected response vectors.
- [x] Documentation, migration note, changelog, and generated API reference agree.
- [x] Final acceptance verified.

Verification evidence:

- The full `run_ci.bat --with-platformio` gate passed host tests, Arduino transport tests, eight
  socket scenarios, generated API freshness, ESP32 builds, and all six PlatformIO Cppcheck
  environments with zero medium/high defects.
- Host/Arduino/socket/generated-API checks were rerun after the final test additions and passed.
- `pio pkg pack`, the no-auto-publish guard, and `git diff --check` passed.

Self-review disposition:

- Accepted: retaining an asynchronous request-input pointer solely for response correlation would
  add an avoidable lifetime hazard. Request metadata is instead staged in the caller-owned output
  buffer, whose lifetime is already part of the asynchronous API contract.
- Accepted: invalid request-unit and truncated item-header cases were missing from the first test
  draft. Those cases were added and reverified.
- No rejected, duplicate, or deferred finding changes this contract.

## Verification evidence

- `run_ci.bat`: host compile, Arduino keepalive fail-closed tests, live-tool usage smoke, generated API check, unit tests, and five socket scenarios passed.
- `scripts/check_device_range_catalog_parity.py`: passed.
- Compile-only: `high_level_snapshot`, `slmp_live_read_once`, `slmp_matrix_validation`, and `slmp_gxsim3_validation` built with `g++`; no live endpoint was contacted.
- PlatformIO: `esp32-devkitc-low-level`, `esp32-devkitc-high-level`, and `esp32-devkitc-polling-reconnect` passed.
- PlatformIO static analysis: `check_src_filters` mirrors each environment's owned library/example sources and `check_skip_packages = yes`. Bare all-environment `pio check` passed all six environments; the cached isolated-core run completed the analysis in 6.113 seconds with zero medium/high defects. `run_ci.bat --with-platformio` now runs all six checks and passed the complete host, socket, ESP32 build, and PlatformIO analysis gate. The W6300 platform is pinned to verified commit `f2877dd7844f8891231ad9fa69fd99921fe60466` so a clean isolated core resolves the board definition reproducibly instead of depending on a global installation.
- Installed ESP32 Arduino framework source was inspected on 2026-07-12: `WiFiUDP::begin(uint16_t)` delegates to the address overload, stores the supplied port in `sockaddr_in.sin_port`, and calls `bind`; therefore the library's `begin(0)` reaches the BSD socket bind unchanged and requests an ephemeral port. The wrapper does not expose the assigned numeric port, but the 2026-07-17 matching live response below proves that the socket created through `begin(0)` received on its assigned ephemeral binding.
- W6300 EVB Pico2 was built and uploaded through COM6 on 2026-07-12. With the iQ-R endpoint `192.168.250.100:1035` over UDP, local port `0` was assigned nonzero port `61845`; a one-word read of `D100` received the matching response and returned `0`. No write was performed, temporary probe code was removed, and the repository was clean after the test.
- M5Stack StampPLC ESP32-S3 was built from the current sibling worktree and uploaded through COM8 on 2026-07-17. With profile `melsec:iq-r`, TCP endpoint `192.168.250.100:1025`, and read-only device `D100`, the first read returned `0`, the socket reported `SO_KEEPALIVE=8` (lwIP's nonzero `SOF_KEEPALIVE` bit) and `TCP_KEEPIDLE=30`, and the same descriptor `48` returned `D100=0` after 35 seconds idle. The final result recorded two requests, 54 transmitted bytes, and 34 received bytes. The first console run incorrectly required the enabled value to equal `1`; the console predicate was corrected to accept any nonzero value and the identical live check then passed.
- The same StampPLC setup used WiFiUDP with requested local port `0` against `192.168.250.100:1035`. The matching one-word response returned `D100=0` and recorded one request, 27 transmitted bytes, and 17 received bytes. Together with the inspected `begin(0)` to `bind(0)` path, receipt on that socket proves successful ESP32 ephemeral binding even though the Arduino wrapper does not expose the assigned numeric port. Neither StampPLC check sent a PLC write.
- Package: `pio pkg pack` passed; archive contents contain the intended public sources, examples, metadata, license, README, security notice, and changelog.
- `git diff --check`: no whitespace error; Git emitted only repository line-ending conversion warnings.

## Live-verification TODO

- [x] Profile: `melsec:iq-r`; platform: M5Stack StampPLC ESP32-S3 WiFiClient; endpoint: `192.168.250.100:1025`; device: `D100`; intent: read only; result: the initial and post-35-second-idle reads both returned `0`, descriptor `48` remained unchanged, and socket evidence reported nonzero `SO_KEEPALIVE=8` plus `TCP_KEEPIDLE=30`. The corrected console classified the check as PASS on 2026-07-17. Restoration: none because no write was performed.
- [x] Profile: `melsec:iq-r`; platform: M5Stack StampPLC ESP32-S3 WiFiUDP; endpoint: `192.168.250.100:1035`; device: `D100`; intent: read only; result: local port `0` reached the inspected ESP32 `bind(0)` path and the same socket received the matching response with `D100=0`, proving successful ephemeral assignment. The Arduino wrapper does not expose the assigned numeric value. Restoration: none because no write was performed.
- [x] Profile: `melsec:iq-r`; platform: WIZnet W6300 EVB Pico2; endpoint: `192.168.250.100:1035`; device: `D100`; intent: read only; result: PlatformIO build/upload passed, local port `61845` was assigned from `0`, and the matching response returned `D100=0`; restoration: none because no write was performed.

No live PLC communication is authorized by this document.

## Claude review status

`CLAUDE-SLMP-20260712-01` and the post-review delta `CLAUDE-SLMP-20260712-02` were run by the user through Claude CLI. Codex recorded and accepted every finding, corrected the affected implementations and documentation, and reran the repository release gates. Results are preserved in the archived workspace instruction records.

## 2026-07-12 D-128, D-129, and D-132 delta

### D-128 — Monitor expected-count contract

- Scope: synchronous and asynchronous monitor registration/cycle APIs.
- Target: registration and every cycle remain one request; cycle counts are explicit, nonzero, and within the active profile's monitor-registration limit, with no implicit registration, retry, split, or fallback.
- Compatibility: zero/over-limit expected counts now return `InvalidArgument` before transport.
- Acceptance: exact registration/cycle frames, three cycles, zero/over-limit rejection, PLC NG, response-size mismatch, and request counts are covered.

### D-129 — Exact synchronous and asynchronous self-test echo

- Scope: `selfTestLoopback` and `beginSelfTestLoopback`.
- Target: accept 1–960 ASCII `0-9/A-F` and require exact declared length, response size, and byte echo. The asynchronous request payload is snapshotted in the transmitted frame.
- Compatibility: malformed echoes now return `ProtocolError`; too-small output buffers fail before transmission.
- Acceptance: valid, wrong declared length, trailing data, wrong echo, and caller input mutation after `begin` are covered.

### D-132 — HG target ownership

- Scope: qualified HG Extended Device operations, Extend Unit operations, public aliases, and fixed `TargetAddress`.
- Target: `0x0601/0x1601` remain available only as `readExtendUnit*`/`writeExtendUnit*`; HG remains available only through qualified Extended Device APIs. Never derive the request target from `U3En`, retry another CPU, or perform an automatic readback. Cross-CPU reads remain permitted.
- Compatibility: `CpuModule` and all `readCpuBuffer*`/`writeCpuBuffer*` aliases are removed. Migrate those calls to Extend Unit methods; do not mechanically translate them to an HG address because live evidence proves the physical areas differ. Construct a separate client with the desired CPU target for HG writes.
- Acceptance: source/API scans reject the removed type and methods, Extend Unit and qualified HG exact-frame tests remain, `U3E1\HG` retains Own Station `0x03FF`, and only an explicitly CPU No.2 client emits `0x03E1`.

- [x] Local implementation and regression tests completed.
- [x] Host/Arduino tests, socket integration, API generation, PlatformIO/package release check passed.
- [x] User API, migration, changelog, generated API, and shared target guidance updated.
- [x] Claude review of this delta completed through `CLAUDE-SLMP-20260712-02`; all 32 findings were accepted, corrected, and reverified.
- [x] New public-API verification completed: D-128/D-129/D-131 live regressions and D-132 physical-area classification passed; D-130 is a deterministic local result-key contract requiring no new PLC communication.
- [x] D-132 Extend Unit versus HG physical-area classification completed: independent values remained stable through immediate, 50 ms, 250 ms, and 1 s cross-reads.
- [x] Removed the misleading CPU-buffer aliases and alias-only enum; retained distinct Extend Unit and qualified HG surfaces.

The public Extend Unit surface described by this historical 2026-07-12 delta
was later removed by the approved `SLMP-CPP-EXTENDED-20260903` contract. The
qualified HG Extended Device surface remains; no Memory / Extend Unit public
compatibility wrapper remains.

## NR-006: Lifetime traffic statistics

Scope: `SlmpClient::trafficStats()`, next release.

Target contract: the method returns a client-lifetime value snapshot. A request and its full frame
bytes count only after the asynchronous transport state has sent the complete frame. A complete
TCP response counts after assembly in the selected frame format, before serial, end-code, or payload
validation. Unrecognized subheaders, partial sends/receives, and pre-send failures do not count.
Close/reconnect does not reset counters; no reset API is exposed.

Acceptance criteria:

- [x] Implementation and deterministic boundary tests completed.
- [x] Generated API reference, usage guide, and Unreleased changelog agree.
- [x] Live PLC verification is unnecessary because deterministic transports observe every boundary.
- [x] Final next-release package and cross-language API comparison completed. Evidence: the `v4.0.0`
  tag equals repository HEAD, the GitHub Release and PlatformIO
  `fa-yoshinobu/slmp-connect-cpp-minimal` `4.0.0` package are public, tag-commit checks passed, and
  the final five-implementation source/API comparison was completed on 2026-07-18.

## QREV-20260714-002 — Exact response-route correlation

Implementation scope: `SlmpClient` 3E/4E response assembly, transport-neutral host tests,
real TCP socket integration, Arduino UDP adapter integration, generated API documentation,
and next-release notes.

Target contract: a response belongs to the active request only when its network, station,
module I/O, and multidrop fields exactly match the route encoded in that request. A
well-formed frame for another route is consumed in full and discarded while the same
request remains pending. A malformed frame is a protocol error and invalidates the
transport session.

Compatibility impact: a structurally valid wrong-route response is no longer exposed as
the operation result. It is ignored until a matching response arrives or the request's
absolute deadline expires. `ITransport` now requires an explicit datagram-boundary query:
stream transports return false, packet transports report the current datagram remainder, and
the distributed Arduino UDP adapter does so. Custom transport implementations require a source
update. A declared/actual UDP packet-length mismatch now fails closed instead of reading across
packets.

Acceptance criteria:

1. Deterministic tests independently alter network, station, module I/O, and multidrop for
   both 3E and 4E and prove that none can complete the request.
2. A matching response following each foreign-route frame completes once with the expected
   value; received-byte statistics include both complete frames.
3. Real TCP and Arduino UDP integration tests prove that foreign frames are consumed without
   desynchronizing the following matching frame.
4. Invalid subheaders, reserved fields, frame lengths, and operation payload shapes return
   `ProtocolError` and leave the client disconnected; a queued later frame cannot complete
   that operation.
5. A structurally valid foreign frame larger than the caller-provided receive buffer is
   drained with bounded storage, counted once, and cannot turn the matching request into
   `BufferTooSmall`.
6. For a transport with known datagram boundaries, the response prefix must fit in one
   datagram and the declared body length must exactly equal its unread bytes. A truncated
   foreign datagram returns
   `ProtocolError`, leaves its output untouched, invalidates the transport, and cannot consume
   a queued response; an explicitly reconnected session completes cleanly.

- [x] C++ implementation completed.
- [x] Tests added or updated for every acceptance criterion.
- [x] Host, Arduino, eight-scenario socket integration, and generated-API checks passed in `run_ci.bat`; ESP32 builds and all six PlatformIO static-analysis environments passed in `run_ci.bat --with-platformio`; `release_check.bat` and `pio pkg pack` passed.
- [x] Codex self-review completed: the actual diff, the required `ITransport` datagram-boundary API change, structural-validation-before-identity order, error/session behavior, state transitions, timeout/cancellation behavior, traffic statistics, tests, generated API, packaging, and cross-language target contract were inspected.
- [x] Claude source review completed; findings are preserved in the archived workspace record `claude_review_findings_20260714.md`.
- [x] Codex resolved or dispositioned every Claude finding and reran affected checks; classifications are recorded under `CLAUDE-20260714-CPP`.
- [x] No live-PLC check is required; deterministic injected responses are the direct evidence for correlation and malformed-frame behavior.
- [x] Documentation, migration note, changelog, and generated API reference agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

## BH-LIVE-SLMP-20260729 — Supplemental bug-hunt live verification

Scope: commit `a6edb96ac8e2564bed5b6cf37d1c336ad76d5c02`, profile `melsec:iq-r`, TCP
`192.168.250.100:1025`.

Target contract: the library communicates with the selected profile and sends profile-catalog range
exceedances that fit the wire format instead of imposing the catalog as a pre-send upper bound.

Acceptance evidence:

- [x] `D100` one-word read succeeded with value `0` through the current C++ implementation.
- [x] `R32768` reached the PLC and returned `PlcError`/`slmp_end_code_4031`; no pre-send
  profile-range rejection occurred.
- [x] The temporary R-capable live-runner adjustment was removed and the repository working tree
  was clean after the probes.

Disposition: all applicable supplemental live checks passed. J link-direct random/monitor layout
was not part of this repository's bug-hunt delta. The `R32768` result remains PLC-side address
evidence and does not authorize a communication-library profile-range guard.

## PROFILE-20260714-MX-R-RJ71EN71 — MX-R Ethernet-unit profile

Implementation scope: public profile enum and parsing, profile defaults, capability lookup,
device-range lookup and model labeling, canonical fixtures and synchronization pin, parity
tooling, profile documentation, generated API documentation, tests, and release notes.

Target contract: `melsec:mx-r:rj71en71` is a connectable 4E/iQ-R-compatible profile whose
base/address/range rules are inherited from `melsec:mx-r`. Its public display name is
`MELSEC MX-R (RJ71EN71)` and its device-range model label is `MX-R via RJ71EN71`. Canonical
fixtures and drift checks are pinned to profile release `v2.1.0`.

Compatibility impact: `PlcProfile::MxRRj71En71` is a new public enum value. Existing enum
numeric values and existing profile defaults are unchanged.

Acceptance criteria:

1. Exact canonical parsing, connection selection, frame, compatibility, address profile,
   range profile, display name, and base-profile metadata are directly tested.
2. Device-range catalog reads use the MX-R rule table while retaining the Ethernet-unit
   model label and selected profile identity.
3. The synchronization script's default `v2.1.0` import leaves both fixtures unchanged with
   `-FailIfChanged`, and the parity script validates every canonical profile without an
   exception or unmapped profile.
4. `PROFILES.md`, generated API documentation, and the Unreleased changelog expose the same
   supported profile contract.

- [x] C++ implementation completed.
- [x] Direct defaults, construction, parsing/descriptor, range-catalog, fixture, and parity tests added or updated.
- [x] Host, Arduino, eight-scenario socket, generated-document, PlatformIO, release-gate, and package checks passed after Claude remediation.
- [x] Codex self-review completed against the canonical `v2.1.0` fixtures and cross-language profile contract.
- [x] Claude source review completed; findings are preserved in the archived workspace record `claude_review_findings_20260714.md`.
- [x] Codex resolved or dispositioned every applicable Claude finding and reran affected checks.
- [x] No additional live-PLC check is required for this code synchronization item; canonical profile evidence owns the hardware facts.
- [x] Documentation, migration note, changelog, and generated API reference agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

## CLAUDE-20260714-CPP — Finding disposition

Review input: archived workspace record `claude_review_findings_20260714.md`. Codex examined the cited source,
reproduced the release-gate failures, and classified the C++ findings as follows.

- **F-X1 — accepted.** The default canonical-profile Ref now uses `v2.1.0`; a root-level
  `-FailIfChanged` run must leave both fixtures unchanged. **C-2 is a duplicate of F-X1.**
- **F-X2 — accepted.** `PROFILES.md` now contains the MX-R RJ71EN71 row with its public
  selector, 4E frame, iQ-R compatibility, and MX-R inheritance. **C-5 is a duplicate of F-X2.**
- **F-X5 — accepted.** The Unreleased changelog records the new public connection profile as
  a Library change and the pinned canonical import as Tooling. **C-9 is a duplicate of F-X5.**
- **C-1 — accepted.** `PROFILE_ARRAYS` maps the new canonical profile to `kMxRRangeRules`;
  missing or stale future mappings now produce explicit parity errors instead of `KeyError`.
- **C-3 — accepted.** Once a valid prefix identifies a foreign response, a response larger
  than `rx_capacity_` enters a bounded discard state. Only matching oversized responses
  return `BufferTooSmall`; complete discarded frames still contribute to `rx_bytes`.
- **C-4 — accepted.** The range-catalog model label is `MX-R via RJ71EN71` and is directly
  asserted by a catalog test.
- **C-6 — accepted with transport-specific scope.** Added a no-gap real-time foreign-route
  TCP flood followed by a clean reconnect, real TCP 3E correlation, one-byte prefix/body
  progression with advancing time, and direct Arduino UDP 3E/4E tests including oversized
  foreign datagrams. An OS UDP test is not added because this package distributes no host
  UDP adapter; inventing a non-product transport would not add coverage beyond the shared
  state machine and the distributed Arduino UDP adapter.
- **C-7 — accepted.** Removed the duplicate unreachable return.
- **C-8 — accepted.** Removed the unreachable alias row; MX-R RJ71EN71 resolves through its
  declared MX-R address profile, matching the existing iQ-R Ethernet-unit inheritance pattern.
- **C-10 — accepted.** Added direct defaults, construction, display/canonical name, range
  catalog identity, and model-label assertions for `MxRRj71En71`.
- **C-11 — rejected as a defect.** `TransportError` is the approved public error category for
  request-deadline expiry in this C++ API. Adding a second timeout error code is unrelated to
  QREV-20260714-003 and would create an unapproved cross-language API change.
- **C-12 — accepted after Codex self-review.** The original informational classification was
  unsafe: a truncated datagram containing a zero end code could previously obtain its payload
  from the next datagram and complete successfully. `ITransport` now requires a
  current-datagram remainder query, `ArduinoUdpTransport` implements it, and the decoder
  requires the declared body to equal that remainder before identity or payload processing.
  Direct 3E/4E tests cover both a short prefix and a truncated declared body, proving
  fail-closed rejection, unchanged output, no byte-stat credit, and a clean explicitly
  reconnected session. Every `ITransport` implementation must now explicitly return false for
  a stream or expose a packet remainder for a datagram transport.
- **C-13 — rejected as an implementation defect.** Unsequenced 3E cannot distinguish a
  same-route delayed duplicate from the current request. No retry or response fallback is
  added, and no redundant user-facing caution is introduced.

Verification evidence: `run_ci.bat --with-platformio` passed host and Arduino tests, all eight
socket scenarios, generated-API validation, both ESP32 builds, and all six static-analysis
environments. `release_check.bat` passed canonical `v2.1.0` drift/parity and the repository
gate. Because publication and commits are not authorized, its tracked archive step necessarily
uses `HEAD`; `pio pkg pack` separately packaged the current working tree successfully.

## QREV-20260714-003 — One absolute request deadline

Implementation scope: request state timing, 4E serial correlation, partial send/receive
progress, foreign-response discard behavior, deterministic host tests, and TCP/Arduino UDP
integration coverage.

Target contract: one deadline starts when the request enters `Sending` and ends only when a
matching response is completely assembled. Partial sends, partial receives, foreign-route
frames, and well-formed 4E frames with another serial never restart or extend that deadline.
A matching response may still complete within the remaining time.

Compatibility impact: `timeoutMs()` no longer represents an inactivity window. Slow progress
or repeated unrelated responses cannot keep an operation alive beyond the configured request
timeout. A well-formed wrong-serial response is discarded instead of immediately producing
`ProtocolError`.

Acceptance criteria:

1. A wrong-serial 4E frame followed by the matching serial completes successfully over the
   transport-neutral state machine and Arduino UDP; TCP socket integration covers a combined
   foreign-route/wrong-serial sequence.
2. A wrong-serial flood with continued complete-frame progress still ends at the original
   deadline with `TransportError` and a disconnected transport.
3. One-byte-at-a-time send progress cannot extend the deadline, and an incomplete request is
   never counted as sent.
4. The deadline comparison remains correct across `uint32_t` millisecond wraparound.
5. Malformed frames remain protocol errors and are never treated as discardable identity
   mismatches.

- [x] C++ implementation completed.
- [x] Tests added or updated for acceptance criteria 1–3 and 5.
- [x] Explicit millisecond-wrap regression test added.
- [x] Host, Arduino, eight-scenario socket integration, and generated-API checks passed in `run_ci.bat`; ESP32 builds and all six PlatformIO static-analysis environments passed in `run_ci.bat --with-platformio`; `release_check.bat` and `pio pkg pack` passed.
- [x] Codex self-review completed: the actual diff, the required `ITransport` datagram-boundary API change, structural-validation-before-identity order, error/session behavior, state transitions, timeout/cancellation behavior, traffic statistics, tests, generated API, packaging, and cross-language target contract were inspected.
- [x] Claude source review completed; findings are preserved in the archived workspace record `claude_review_findings_20260714.md`.
- [x] Codex resolved or dispositioned every Claude finding and reran affected checks; classifications are recorded under `CLAUDE-20260714-CPP`.
- [x] No live-PLC check is required; deterministic timing and injected candidate frames are the direct evidence.
- [x] Documentation, migration note, changelog, and generated API reference agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

## CPP-REQUEST-001 — Representable and transport-safe request payloads

Scope: transport contract, request framing, and blocking/asynchronous Array/Random Label Read/Write.

Target contract: implement `GOAL-SLMP-REQUEST-001` from the workspace decision record. Stream
command payloads are limited to 65,529 bytes. The Arduino UDP adapter reports a 65,507-byte complete
frame ceiling, producing 3E/4E payload limits of 65,492/65,488 bytes. Rejection precedes send,
request-frame publication, and 4E serial allocation. Label aggregate length is preflighted before
encoding into the caller-owned transmit buffer.

Compatibility impact: oversized inputs now return `Error::InvalidArgument` deterministically.
Every custom transport must implement `ITransport::maximumRequestFrameSize()` explicitly. Datagram
transports return their complete-frame ceiling; stream transports return `static_cast<size_t>(-1)`
while the SLMP field limit remains mandatory. Requests are never truncated or split automatically.

Acceptance criteria:

1. Reachable stream and UDP 3E/4E label boundary frames encode without data-length wrapping and UDP
   frames are at most 65,507 bytes.
2. Oversized rejection preserves the last request frame and the next 4E request still uses the
   unconsumed serial.
3. All four label request paths accept a 65,528-byte protocol payload and reject the next even
   aggregate, including abbreviation, multiple-point, and write-data cases.
4. `LabelRandomWritePoint::data_bytes` is already a `uint16_t`; values above 65,535 are
   unrepresentable at the public C++ type boundary rather than narrowed by the encoder.

- [x] Implementation completed in this repository.
- [x] Tests added for every locally reachable acceptance criterion.
- [x] Host, Arduino, socket integration, generated API, PlatformIO, and package checks passed.
- [x] Codex self-review completed and accepted findings corrected.
- [x] Live PLC verification is not required for deterministic field/datagram arithmetic.
- [x] Documentation, migration note, changelog, and generated API agree.
- [x] Final acceptance verified.

Verification evidence:

- `run_ci.bat --with-platformio` passed host and Arduino tests, all eight socket scenarios,
  generated-API freshness, both ESP32 builds, and all six PlatformIO static-analysis environments.
- `pio pkg pack` packaged the current working tree successfully.
- Canonical profile drift, the no-auto-publish guard, and `git diff --check` passed.

Self-review disposition:

- Accepted: a default unlimited `maximumRequestFrameSize()` let a custom datagram transport silently
  bypass the transport ceiling. The method is now pure virtual; every stream or datagram transport
  must declare its complete-frame contract, and all supplied/test implementations were updated.
- Rejected: adding a new public arbitrary-payload command solely to exercise the odd 65,529-byte TCP
  boundary would expand the runtime API without user value. The C++ API has only even-sized reachable
  label payloads, so tests prove 65,528 and the next even overflow; common framing arithmetic still
  enforces the 65,529-byte protocol ceiling.
- No duplicate or deferred finding changes this contract.

## Accepted artifact self-review finding — generated build output entered PlatformIO package

Scope: `library.json`, `scripts/check_platformio_package_contents.py`, every
public source/header, and all ecosystem examples.

Target contract: the PlatformIO tarball contains only the consumer library,
README/license/metadata, and supported examples. It must reject repository,
maintainer, build/cache, release-output, and credential-like files. The gate
must consume the actual tarball and fail if any public header/source or example
is missing.

Finding and correction: the previous manifest listed `build` without a
recursive pattern and the previous guard did not forbid build output. After a
local CMake/MSVC run, `pio pkg pack` therefore included the complete `build/`
tree while the gate still passed. The finding was accepted. Recursive export
patterns now exclude generated directories, and the package guard requires all
seven public source/header files plus every maintained example, rejects the
expanded forbidden set, extracts the tarball, and builds its native high-level
example.

Evidence: the hardened gate first failed on the contaminated artifact, then
passed after the manifest correction with 23 consumer files and a successful
native PlatformIO build. No registry publication was performed.

## CPP-R1-20260801 — One-request named read plans

Scope: `highlevel::compileReadPlan`, `readNamed`, `Poller`, named-read tests,
user guidance, generated API documentation, migration notes, and changelog.

Target contract: a successfully compiled named-read plan fits exactly one
canonical Random Read request under the selected profile's canonical/default
compatibility mode. Direct long-timer current/state routes, every other
non-random fallback, and collections above that canonical limit are rejected
while compiling the complete plan. Random-DWord `LCN` and `LZ` remain valid
named entries. A failed compilation does not replace a previously valid
caller-owned plan. Execution independently revalidates the effective client
mode so a manual compatibility override can still reject the plan before
transport.
Route-specific scalar access remains available through `readTyped` and the
applicable dedicated long-timer helpers.

Compatibility impact: plans that previously contained `BatchKind::None` or
`BatchKind::LongTimer` now return `Error::InvalidArgument` from
`compileReadPlan` or `Poller::compile`; the unusable `BatchKind::LongTimer`
public enum member is removed. Valid `LCN`/`LZ` Random-DWord plans continue to
compile and execute as one Random Read. A collection above the canonical
profile limit that previously compiled and failed only at execution now fails
during compilation; a stricter manual effective mode can still reject it at
execution before transport.

Acceptance criteria:

1. A plan containing `LTN`, `LSTN`, or their Direct state address, or an
   otherwise non-batchable address returns `Error::InvalidArgument` before
   transport.
2. Mixed plans cannot retain a partially compiled prefix after rejection, and
   the caller's previous valid plan remains unchanged.
3. Every successful plan fits the canonical/default compatibility-mode limit
   and executes through one Random Read without hidden direct/helper fallback;
   execution revalidates any manually overridden effective mode before
   transport.
4. `LCN` and `LZ` DWord entries remain accepted and execute together through
   one canonical Random Read.
5. Documentation identifies the dedicated scalar helpers as the migration
   route and the generated reference contains no removed enum value.

- [x] Implementation completed in this repository.
- [x] Tests added or updated for every acceptance criterion reachable locally.
- [x] Relevant static, unit, example, generated-document, embedded, package, and build checks passed.
- [x] Codex self-review completed and every finding dispositioned.
- [x] Live PLC verification is not required; plan classification and request count are deterministic local properties.
- [x] Documentation, migration note, changelog, examples, and generated API agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

Final audit disposition (2026-08-01): accepted and corrected a
compile-time limit omission plus a nonexistent long-counter-helper guide
reference. Boundary tests cover 96/97 canonical iQ-R entries and effective-mode
revalidation after a manual override. After those corrections, the PlatformIO
consumer gate rebuilt the 23-file package and its native high-level example,
and the current-worktree source-archive gate rebuilt and validated the complete
75-file archive. Canonical profile drift, device-range parity, mirrored release
metadata, no-auto-publish policy, and `git diff --check` also passed on the
final source state.

## CPP-C1-20260801 — Explicit non-blocking Arduino TCP transmit policy

Scope: `ArduinoClientTransport`, ESP32 and generic transmit helpers, Arduino
stubs/tests, examples, user documentation, generated API, migration notes, and
changelog.

Target contract: construction requires an explicit transmit policy. The ESP32
policy performs exactly one `send(..., MSG_DONTWAIT)` call without a readiness
wait, loop, delay, or retry. The generic readiness policy calls
`Client::write()` only after `availableForWrite()` reports a positive capacity
and caps the request to that capacity. A missing policy fails connection and
returns zero for writes; no direct blocking fallback is callable.

Compatibility impact: the two-argument Arduino TCP transport constructor is
removed. Callers add the ESP32 non-blocking helper or a platform-specific
policy whose non-blocking behavior they can establish.

Acceptance criteria:

1. ESP32 compilation resolves one non-blocking socket send attempt per policy
   call and contains no wait/retry path.
2. Zero or negative generic readiness produces zero bytes and zero
   `Client::write()` calls; positive readiness caps the call length.
3. A null transmit policy does not connect and cannot fall back to
   `Client::write()`.
4. Zero-byte attempts preserve the core Sending state and absolute deadline;
   existing partial-progress and timeout tests remain green.
5. Every maintained ESP32 example and user snippet supplies the policy.

- [x] Implementation completed in this repository.
- [x] Host Arduino policy tests added.
- [x] Relevant static, unit, example, generated-document, ESP32, package, and build checks passed.
- [x] Codex self-review completed and every finding dispositioned.
- [x] Live PLC verification is not required; transmit-call structure, readiness gating, and timeout state are deterministic local properties.
- [x] Documentation, migration note, changelog, examples, and generated API agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

## CPP-C2-20260801 — Active compatibility mode owns ordinary address width

Scope: direct, Random, Block, monitor, long-family, and module-buffer request
validation and encoding; `setManualProfile`; link-direct fixed-width behavior;
tests, profile guidance, generated API, migration notes, and changelog.

Target contract: ordinary and embedded module-buffer device specifications use
the active `CompatibilityMode`. Legacy permits at most `0xFFFFFF`; iQR emits
the 32-bit number and two-byte code. Width validation precedes caller/output
capacity and request-state mutation so an unrepresentable address returns
`Error::InvalidArgument`, never `BufferTooSmall`. Link-direct remains fixed at
24 bits in either mode.

Compatibility impact: controlled manual profiles now behave according to the
mode explicitly selected by the caller rather than the concrete profile's
default. Calls that relied on the contradictory default-derived validator must
migrate to a representable address or the intended explicit mode.

Acceptance criteria:

1. iQ-R plus manually selected Legacy rejects a 24-bit overflow for direct,
   Random, Block, long-family, monitor, and module-buffer paths before send.
2. A Legacy width error remains `InvalidArgument` even when caller output or
   frame capacity is also insufficient.
3. QnU plus manually selected iQR accepts an ordinary 32-bit device number and
   emits the six-byte iQR specification.
4. Link-direct continues to reject every 24-bit overflow independently of the
   active compatibility mode.
5. Genuine capacity-only failures continue to return `BufferTooSmall`.

- [x] Implementation completed in this repository.
- [x] Boundary and validation-order tests added or updated.
- [x] Relevant static, unit, example, generated-document, embedded, package, and build checks passed.
- [x] Codex self-review completed and every finding dispositioned.
- [x] Live PLC verification is not required; field width and local error precedence are deterministic local properties.
- [x] Documentation, migration note, changelog, examples, and generated API agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

## CPP-N1-20260801 — Canonical semantic device units

Scope: canonical device metadata, Direct and Extended bit operations, Random
bit writes, Block collections, typed/named helpers, module-buffer public API,
tests, examples, user documentation, generated API, migration notes, and
changelog.

Target contract: one exhaustive canonical classifier assigns every public
device code to bit or word semantic units. Every bit-entry API consumes that
classifier. Word devices fail locally in bit-unit APIs, typed/named `BIT`
accepts only bit devices, and typed/named numeric or string values accept only
word devices. Explicit low-level word reads of bit devices retain the protocol
defined 16-bit packed access. Word-device bits require `.n` or an explicit
bit-in-word helper and are never an implicit fallback.

Compatibility impact: invalid bit-unit calls that previously emitted a
misleading request now return `Error::UnsupportedDevice` or
`Error::InvalidArgument` as documented. The four module-buffer bit methods are
removed because `G/HG` are word-only routes; their word counterparts remain.

Acceptance criteria:

1. The canonical table classifies every public device code exactly once, and
   all semantic bit validators use its public predicates.
2. Direct sync/async bit reads and writes reject every word device before
   request publication or transport.
3. Link-direct and Extended Random bit operations reject link word devices and
   module-buffer `G/HG` entries before encoding.
4. Random bit writes and both Block collection directions reject unit
   mismatches with zero transport.
5. Typed/named `BIT` rejects word devices, numeric/string rejects bit devices,
   and low-level word access to a representative bit device still emits the
   word-unit subcommand.
6. The four module-buffer bit methods and their generated documentation are
   absent while word module-buffer and bit-device link-direct APIs compile.
7. User guidance clearly distinguishes bit-device bit access, packed
   bit-device word access, and word-device bit-in-word access.

- [x] Implementation and invalid public API removal completed in this repository.
- [x] Table-driven and surface-specific tests added or updated.
- [x] Relevant static, unit, example, generated-document, embedded, package, and build checks passed.
- [x] Codex self-review completed and every finding dispositioned.
- [x] Live PLC verification is not required; classification, subcommand selection, API absence, and zero-send behavior are deterministic local properties.
- [x] Documentation, migration note, changelog, examples, and generated API agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

### 2026-08-01 verification evidence

- MSVC strict C++17 CMake configured and built the library, host example,
  public-header consumers, and unit tests; CTest passed.
- `run_ci.bat --with-platformio` passed strict GCC host and Arduino builds,
  host and Arduino tests, live-tool usage smokes, generated-API tests and
  freshness, all eight TCP socket scenarios, both maintained ESP32 TCP sample
  builds, and cppcheck for all six configured PlatformIO environments.
- Canonical profile fixture drift, device-range catalog parity, mirrored
  release metadata, the no-auto-publish guard, API generator tests, and
  `git diff --check` passed from the repository root.
- The PlatformIO consumer package contained 23 allowed files and its extracted
  native high-level example built successfully.
- `scripts/check_source_archive.ps1 -Worktree` produced a 75-file archive and
  passed its isolated host, Arduino, socket, and generated-API validation.
- The optional local MinGW sanitizer link was unavailable because that
  installation has no `libasan` or `libubsan`; it was not recorded as a pass
  and is not part of the repository's required local gate.

### 2026-08-01 Codex self-review disposition

- Accepted and corrected: a hand-built `ReadPlan` with an unknown kind,
  impossible bit index, or forged long-device route could reach Random Read
  before the switch rejected it. Complete plan structure, type, device route,
  batch membership, and bit index are now validated before transport.
- Accepted and corrected: link-direct bit reads checked caller output capacity
  before rejecting a word device. Canonical device-unit rejection now wins
  before `BufferTooSmall`, matching Direct and Block semantic APIs.
- Accepted and corrected: module-buffer and aggregate read validation could
  report caller-capacity failure before an active-Legacy width error. Width and
  route validation now precede capacity, with tests for simultaneous invalid
  conditions and genuine capacity-only failures.
- Accepted and corrected: the first long-plan regression used an unknown
  `:U32` suffix and therefore did not exercise the long-route branch. It now
  uses canonical `LTN10:D` syntax.
- Accepted and corrected: the shared long-read classifier also contains `LCN`,
  so the first rejection guard incorrectly excluded a valid Random-DWord named
  route; the user guide also incorrectly grouped `LZ` with that rejection.
  Compilation and forged-plan validation now reject only the Direct long
  routes, while exact mixed-plan vectors prove `LCN`/`LZ` use one Random Read.
- Rejected: retaining the two-argument Arduino transport constructor or a
  direct `Client::write()` fallback would contradict the approved explicit
  non-blocking policy contract.
- Duplicate findings: none. Deferred findings: none.

## SLMP-SPAN-20260801 — Wire address span validation

Scope: direct word, bit, DWord, and float32 operations; Random and Monitor
DWord entries; word and packed-bit Blocks; module-buffer and link-direct
contiguous operations; Extended Random and Monitor entries; synchronous and
asynchronous entry points; generated API documentation and user guidance.

Target contract: calculate every mechanically defined device span with a wide
integer before request construction. Legacy/Q-L device specifications must end
at or below `0xFFFFFF`; iQ-R specifications must end at or below
`0xFFFFFFFF`. Direct-bit points consume one device number. Ordinary word-device
words consume one and DWords/float32 values consume two; word-unit access to a
bit device consumes sixteen per word and thirty-two per DWord. Packed bit-block
points consume sixteen. Native long/DWord families use their protocol-defined
logical widths, including four LTN/LSTN current words per timer. Link-direct
entries always use the 24-bit Q/L layout regardless of the client's normal
compatibility mode. This is a wire-representability rule, not a PLC-profile
usable-range guard.

Compatibility impact: a range that was formerly encoded even though its end
crossed the selected wire namespace now returns `Error::InvalidArgument`
without beginning transport. Wire-representable requests and addresses above a
profile catalog's practical range remain unaffected.

Acceptance criteria:

1. In both 24-bit and 32-bit modes, one word or one direct bit at the maximum
   address is accepted while two points are rejected before transport.
2. One ordinary DWord at maximum minus one is accepted; two DWords there and
   one DWord at maximum are rejected before transport.
3. Packed bit-word, packed bit-DWord, native long/DWord, Random/Monitor,
   Blocks, module-buffer/link-direct, and Extended Random/Monitor routes use
   their protocol-defined device consumption without a common-width shortcut.
4. Rejection does not publish a request, start asynchronous state, or increase
   request/byte counters.
5. No device-range catalog upper bound is introduced as a transport guard.
6. Random, Extended Random, and Block write-overlap checks use the same
   route-specific widths, rejecting packed-bit overlap while accepting adjacent
   native DWord devices.

- [x] Implementation completed in this repository.
- [x] Tests added or updated for every acceptance criterion.
- [x] Relevant static checks, unit tests, integration tests, examples, and package/build checks passed.
- [x] Codex self-review completed against the approved contract and cross-language consistency requirements.
- [x] Live PLC verification is not required; wire-boundary arithmetic, validation order, state admission, and traffic accounting are deterministic local properties.
- [x] Documentation, migration notes, changelog, and generated API reference agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

## SLMP-CPP-LONG-SIZE-20260801 — Wide long-timer point arithmetic

Scope: long-timer and long-retentive-timer point validation, request word-count
calculation, response byte-count calculation, and coil/contact projection
helpers.

Target contract: validate the selected profile's protocol point limit before
converting logical long-timer points into four wire words and eight response
bytes. Perform intermediate calculations in `uint64_t` so their outcome does
not depend on `size_t` width.

Compatibility impact: invalid large point counts that could formerly wrap on a
small-`size_t` target now return `Error::InvalidArgument` before request or
asynchronous-state construction. Valid point counts are unchanged.

Acceptance criteria:

1. The maximum valid 240 logical points encode exactly 960 word points and a
   1,920-byte response bound for both long-timer families.
2. 241 points and 16,385 points (which would wrap a 16-bit four-times
   calculation) are rejected before transport for both families.
3. Rejection does not publish a request, start asynchronous state, or increase
   request/byte counters.
4. Host and maintained embedded builds compile the same wide-arithmetic path.

- [x] Implementation completed in this repository.
- [x] Tests added or updated for every acceptance criterion.
- [x] Relevant static checks, unit tests, integration tests, examples, and package/build checks passed.
- [x] Codex self-review completed against the approved contract and cross-language consistency requirements.
- [x] Live PLC verification is not required; point-limit and capacity arithmetic are deterministic local properties.
- [x] Documentation, migration notes, changelog, and generated API reference agree with the implementation.
- [x] Final acceptance criteria verified and the item marked complete.

### 2026-08-01 focused verification evidence and self-review disposition

- Final current-worktree verification passed `run_ci.bat --with-platformio`,
  both maintained ESP32 sample builds, static analysis for every configured
  PlatformIO environment, all socket-integration scenarios, generated-API
  freshness, and the host/Arduino test binaries.
- The PlatformIO consumer package content/build check and the isolated
  current-worktree source-archive contract both passed.
- MSVC built the current library and assertion-enabled host regression binary;
  `slmp_minimal_tests` passed after every accepted correction.
- The API generator regression passed and the generated API reference freshness
  check passed. `git diff --check` passed.
- Accepted and corrected: Direct, Random, Monitor, Block, module-buffer,
  link-direct, and Extended routes initially lacked a complete end-address
  check or used one common width. They now use ordinary word/DWord, packed-bit,
  native long/DWord, and link-layout-specific consumption.
- Accepted and corrected: Random, Extended Random, and Block write-overlap
  checks retained fixed one/two-point widths. They now share the route-specific
  consumption model, with packed overlap and adjacent native-DWord regressions.
- Accepted and corrected: link-direct word read reported output capacity before
  an invalid wire span. Semantic/span validation now precedes capacity.
- Accepted and corrected: the generated class reference omitted the span
  contract because the Doxygen paragraph followed example sections. The
  contract is now in a generated position and has generator assertions;
  link-direct's fixed 24-bit layout is explicit.
- Accepted and corrected: long-timer tests did not prove the exact 1,920-byte
  response bound or every state projection helper. Exact/one-byte-short RX
  capacities, both timer families, and all four state helpers are covered.
- Accepted and corrected: the explicit high-level bit-in-word RMW admitted its
  read and write separately, so an invalid write route or a write-frame
  capacity failure could occur after the read had already reached transport.
  It now preflights both requests before the read, with zero-send and valid
  two-request regressions.
- Rejected: integer-overflow, asynchronous-state mutation, traffic-counter
  mutation, and other high-level bypass concerns do not remain after wide
  subtraction-based span validation, complete RMW admission, and pre-encoding
  enforcement.
- Duplicate findings: none. Deferred findings: none.
