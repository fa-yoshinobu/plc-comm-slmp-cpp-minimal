# Quality Overhaul Decisions — 2026-08-02

## SLMP-ERROR-INFO-CORRELATION-001 — Correlate structured PLC error information

Status: implemented and verified on 2026-08-02.

Implementation scope: non-zero-end-code response handling in `SlmpClient`, 3E and 4E response
correlation, read-only and state-changing error classification, transport invalidation, deterministic
tests, user documentation, generated API reference, migration notes, and changelog.

### Observed problem

When a non-zero SLMP end code is accompanied by at least the nine-byte structured error-information
area, the current implementation exposes the embedded route, command, and subcommand but does not
compare them with the active request. A late or otherwise unrelated same-route error response can
therefore be reported as a definite PLC error for the current operation. This is especially unsafe
for a state-changing request because a caller may treat the operation as confirmed rejected and
retry it.

### Target contract

For a non-zero end code with at least nine bytes of structured error information, the embedded
network number, station number, module I/O number, multidrop station number, command, and subcommand
must match the active request before the response can be classified as a definite PLC error.

A mismatch is a malformed response, not a confirmed PLC error. In this C++ implementation the
protocol-wide `MalformedResponse` classification maps to `Error::ProtocolError`. A mismatching
response for a read-only operation returns `Error::ProtocolError`. If a state-changing request may
have sent data, it returns `Error::OutcomeUnknown` with
`lastOutcomeUnknownReason() == Error::ProtocolError`. Either result invalidates the current transport
generation; the transport is closed and must be reconnected before another request.

Bytes following the first nine error-information bytes remain permitted. Their presence alone does
not make an otherwise matching PLC error malformed, and the complete response remains available
through the existing raw-response inspection surface. No exact-nine-byte restriction is introduced.

The behavior for a non-zero end code whose response contains fewer than nine error-information bytes
is not decided by this item and must not be changed or inferred from this approval.

Compatibility impact: a response whose structured error information does not identify the active
request was previously exposed as `Error::PlcError`. It will instead be rejected as malformed, and a
possibly transmitted state-changing request will become outcome-unknown. Applications must not retry
such a state change as though the PLC had definitely rejected it.

### Machine-verifiable acceptance criteria

1. For both 3E and 4E, a non-zero-end-code response with at least nine error-information bytes is
   classified as `Error::PlcError` only when all four embedded route fields, the command, and the
   subcommand match the active request.
2. Deterministic tests vary each embedded route field, command, and subcommand independently. Every
   mismatch returns `Error::ProtocolError` for a read-only request, closes the transport, and leaves
   no active request.
3. The same mismatch vectors for every affected state-changing operation class return
   `Error::OutcomeUnknown` with `lastOutcomeUnknownReason() == Error::ProtocolError`, close the
   transport, leave no active request, and cause no automatic retry or fallback.
4. Matching error information with exactly nine bytes and with additional trailing data remains a
   definite `Error::PlcError`; the structured first nine bytes and the complete response frame remain
   inspectable through the existing public surfaces.
5. Existing 4E serial and outer-route correlation and 3E outer-route correlation remain mandatory;
   structured error-information correlation is an additional check and does not weaken or replace
   those checks.
6. Tests and documentation do not establish a new rule for non-zero-end-code responses containing
   fewer than nine error-information bytes. That case remains explicitly undecided.
7. User guidance, generated API reference, migration notes, changelog, and maintainer documentation
   describe the same malformed-response, outcome-unknown, transport-invalidation, trailing-data, and
   retry contract.

### Acceptance tracking

Evidence recorded 2026-08-02: `run_ci.bat` passed strict C++17 host/Arduino compilation, host unit
tests, socket integration scenarios, API generator tests, and API freshness. Both ESP32 example
builds, all six PlatformIO static-analysis environments, and the packed-package native consumer
passed. Deterministic 3E and 4E tests independently mutate each route field, command, and subcommand;
they cover read and state-changing classifications, transport closure, no retry, exact nine-byte and
trailing-data success, and raw-frame inspection. Codex self-review found no remaining accepted
findings in response sizing, outer and structured identity validation order, error mapping, state
cleanup, API surfaces, tests, docs, or packaging. No live PLC is required because the contract is
fully determined by synthetic response bytes and transport lifecycle observation. Release
disposition: live verification is not required.

- [x] Implementation completed in `plc-comm-slmp-cpp-minimal`.
- [x] Tests added or updated for every acceptance criterion, including independent 3E and 4E cases.
- [x] Relevant static checks, unit tests, socket integration tests, examples, package/build checks,
      Markdown checks, and generated API-reference freshness checks passed.
- [x] Codex self-review completed against the approved contract, actual diff, public API, validation
      order, error behavior, state transitions, timeout/cancellation behavior, tests, packaging, and
      cross-language consistency requirements.
- [x] Required live-PLC checks passed, or the absence of a live requirement has an explicit release
      disposition with recorded evidence.
- [x] Documentation, migration notes, changelog, and generated API reference agree with the
      implementation.
- [x] Final acceptance criteria verified and this item marked complete.

## PERF2-002 — Fully prepared high-level Poller

Decision status: approved, implemented, reviewed, and verified on 2026-08-02.

### Target contract

Poller compilation retains the validated Random Read payload, compact entry-to-response indexes, and
reusable typed value storage. First execution binds it to the exact client identity and canonical
profile/frame/compatibility. Every cycle still obtains fresh serial, monitoring timer, timeout and
lifecycle state and performs full response correlation, length, end-code, and decode validation.

### Machine-verifiable acceptance criteria

1. Second and later cycles do not parse addresses, validate device spans, deduplicate devices, build
   indexes, or encode device specifications again.
2. Prepared payload bytes remain identical while serial and monitoring timer change per cycle.
3. Another client or a profile/frame/compatibility mismatch rejects before transport.
4. Explicit close/reconnect of the same unchanged client may reuse the plan.
5. Result order and typed values remain identical to `readNamed`.

### Acceptance tracking

- [x] Implementation and targeted repeated-cycle/binding tests completed.
- [x] Full host, socket, header, documentation, example, package, and embedded gates passed.
- [x] Codex final diff and cross-language self-review completed; reusable result storage and the
      bound-client lifetime documentation findings were accepted and corrected.
- [x] Live PLC is not required because preparation and binding are deterministic and wire bytes are vector-tested unchanged.
- [x] Poller source documentation, usage guide, and Unreleased changelog agree.
- [x] Final acceptance criteria verified and the item marked complete.

## PERF2-007 — Direct final-offset request payload construction

Decision status: approved, implemented, reviewed, and verified on 2026-08-02.

### Target contract

The caller-owned TX buffer is divided into a complete-frame base and the final payload view selected
by the active 3E/4E frame. Every builder preflights the complete request and writes directly through
that view. `startAsync` writes only the header and never shifts or recopies the full payload.

### Machine-verifiable acceptance criteria

1. No request-start path contains a whole-payload `memmove` or equivalent shift.
2. All command families retain their exact request vectors in 3E/4E and legacy/iQ-R modes.
3. Manual frame changes refresh the payload offset before the next request.
4. Failed preflight sends nothing and preserves the prior public request evidence.
5. Caller buffer requirements, public APIs, response matching, serial, timeout, and error behavior remain unchanged.

### Acceptance tracking

- [x] Implementation and complete host request-vector tests completed.
- [x] Full host, socket, header, documentation, example, package, and embedded gates passed.
- [x] Codex final diff and cross-language self-review completed; the duplicated post-encode
      transport validation finding was accepted, fixed, and regression-tested.
- [x] Live PLC is not required because this is deterministic in-buffer construction with unchanged wire vectors.
- [x] Source documentation and Unreleased changelog agree; no migration is required.
- [x] Final acceptance criteria verified and the item marked complete.

## PERF-006 — Yield-first synchronous waiting

Target contract: a synchronous request that remains active without progress first calls
`cooperativeWait(0)` to yield without intentional sleep. A consecutive no-progress observation
uses a positive bound of at most one millisecond and no greater than the remaining absolute
deadline. Progress resets the phase to yield-first. Completion, failure, disconnect, and expiry do
not wait; asynchronous operation remains caller-driven.

Acceptance criteria:

1. Deterministic sequences produce `0, 1, 0` for first stall, consecutive stall, then a new stall
   after progress.
2. The Arduino TCP and UDP adapters map bound `0` to `delay(0)` and positive bounds to at most 1 ms.
3. Deadline boundary, wrap, state-changing outcome, and transport error behavior are unchanged.

- [x] Implementation completed in `plc-comm-slmp-cpp-minimal`.
- [x] Deterministic yield, bounded-wait, progress-reset, deadline, and Arduino adapter tests passed.
- [x] Full MSVC/GCC builds, tests, socket integration, all six PlatformIO environments, packed
      consumer, source archive, and generated API freshness checks passed.
- [x] Codex final diff/API/state/timeout/packaging self-review completed with accepted findings fixed.
- [x] No live PLC verification is required for a local wait-scheduling policy.
- [x] User guide, migration record, changelog, generated API, and implementation agree.
- [x] Final acceptance criteria verified.

## PERF-010D — Move-based high-level plan construction

Target contract: device-range catalogs reserve the exact canonical entry count; read-plan batches
enforce their limit while being built; completed candidate catalogs/plans and entries are moved
into their destination. A failed build leaves the caller's previous valid value unchanged.

Acceptance criteria:

1. Exact reserve and move assignment preserve every catalog/plan entry and ordering rule.
2. Over-limit input fails before constructing additional entries and preserves the old plan.
3. Public API, wire requests, errors, result order, and embedded behavior are unchanged.

- [x] Implementation completed in `plc-comm-slmp-cpp-minimal`.
- [x] Exact reserve, move publication, early limit rejection, ordering, and old-plan preservation tests passed.
- [x] Full MSVC/GCC builds, tests, socket integration, all six PlatformIO environments, packed
      consumer, source archive, and generated API freshness checks passed.
- [x] Codex final diff/API/order/error/embedded/packaging self-review completed with accepted findings fixed.
- [x] No live PLC verification is required for host container construction behavior.
- [x] User guide, migration record, changelog, generated API, and implementation agree.
- [x] Final acceptance criteria verified.

## SLMP-CPP-TIMEOUT-MUTATION-001 — Keep an active request deadline immutable

Status: implemented and verified on 2026-08-02.

Implementation scope: `SlmpClient::setTimeoutMs`, asynchronous request admission and deadline
storage, synchronous waiting, timeout state transitions, deterministic tests, user documentation,
generated API reference, migration notes, and changelog.

### Observed problem

`setTimeoutMs()` currently changes the configured timeout while a request is active. The synchronous
wait loop and asynchronous update path read that mutable value, so a caller can extend or shorten an
already-started absolute transaction deadline. The same request can therefore have different timeout
behavior depending on an unrelated configuration call made after transmission begins.

### Target contract

`setTimeoutMs()` is an idle-only configuration operation. While any request state is active, it
returns `Error::Busy` and does not change the configured timeout returned by `timeoutMs()`, the active
request's stored start/deadline state, or any active state-machine state. Busy admission takes
precedence even when the supplied timeout value would be invalid while idle.

When idle, `setTimeoutMs()` retains its existing value contract: zero returns
`Error::InvalidArgument`, and every non-zero `uint32_t` value is accepted. A successful idle update
affects requests started afterward only.

Each request uses one timeout value fixed for that request when its absolute transaction deadline
starts immediately before the first transport write attempt. Partial or zero write progress,
transport phase changes, receive progress, ignored responses, and configuration calls do not restart,
extend, shorten, or otherwise replace that deadline. Deadline comparison remains wrap-safe and expiry
at the exact boundary remains a timeout.

This follows the existing profile-setter ownership rule: configuration that determines request
behavior cannot be changed while the client is busy. It does not add cross-thread safety; same-instance
cross-thread invocation remains unsupported.

Compatibility impact: code that previously used `setTimeoutMs()` to alter an in-flight request now
receives `Error::Busy`. Such code must configure the timeout before starting the request, wait until
the client is idle, or use a separate client instance. Existing active requests no longer inherit a
later timeout setting.

### Machine-verifiable acceptance criteria

1. In every active asynchronous state, `setTimeoutMs(valid_value)` returns `Error::Busy`; the value
   returned by `timeoutMs()`, the active request's start/deadline state, the active operation type,
   transfer progress, caller-output ownership, and transport connection state remain unchanged.
2. Busy admission has precedence: `setTimeoutMs(0)` also returns `Error::Busy` without changing the
   configured timeout, active deadline, or active state. When idle, the same zero value returns
   `Error::InvalidArgument` and preserves the previous configured timeout.
3. When idle, the boundary values `1` and `UINT32_MAX` and representative intermediate non-zero
   values are accepted, returned exactly by `timeoutMs()`, and apply only to requests started later.
4. A request started with a short timeout expires at its original exact boundary even after every
   attempted busy-time increase. A request started with a longer timeout does not expire early after
   every attempted busy-time decrease.
5. Deterministic asynchronous and synchronous tests cover zero-progress TX, partial TX, receive
   prefix, receive body, foreign-response discard, exact-boundary expiry, and `uint32_t` clock wrap.
   No progress or rejected setter call restarts the active deadline.
6. A read-only expiry retains `Error::Timeout`. A possibly transmitted state-changing request retains
   `Error::OutcomeUnknown` with `lastOutcomeUnknownReason() == Error::Timeout`; no automatic retry or
   fallback occurs.
7. `setPlcProfile`, `setManualProfile`, and `setTimeoutMs` consistently reject behavior-changing
   configuration while busy, while their existing idle validation and derived-profile behavior remain
   unchanged.
8. User guidance, generated API reference, migration notes, changelog, and maintainer documentation
   describe the same idle-only setter, fixed per-request deadline, boundary, wrap, and compatibility
   contract.

### Acceptance tracking

Evidence recorded 2026-08-02: the same complete host, socket, API, ESP32, static-analysis, and package
gates recorded above passed. Deterministic tests cover idle value boundaries, Busy-first zero and
non-zero calls, zero/partial TX, response prefix/body, foreign-response discard, synchronous setter
attempts from the transport write boundary, exact expiry, and 32-bit clock wrap. Read timeout and
state-changing outcome-unknown classifications retain their approved causes. Codex self-review found
no remaining accepted findings in timeout snapshot ownership, validation precedence, wait bounds,
wrap-safe arithmetic, state cleanup, public docs, or packaging. No live PLC is required because the
setter/deadline contract is local state-machine behavior driven by a deterministic clock and mock
transport. Release disposition: live verification is not required.

- [x] Implementation completed in `plc-comm-slmp-cpp-minimal`.
- [x] Tests added or updated for every acceptance criterion, including synchronous, asynchronous,
      exact-boundary, and wraparound cases.
- [x] Relevant static checks, unit tests, socket integration tests, examples, package/build checks,
      Markdown checks, and generated API-reference freshness checks passed.
- [x] Codex self-review completed against the approved contract, actual diff, public API, validation
      order, error behavior, state transitions, timeout/cancellation behavior, tests, packaging, and
      cross-language consistency requirements.
- [x] Required live-PLC checks passed, or the absence of a live requirement has an explicit release
      disposition with recorded evidence.
- [x] Documentation, migration notes, changelog, and generated API reference agree with the
      implementation.
- [x] Final acceptance criteria verified and this item marked complete.
