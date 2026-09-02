/**
 * @file slmp_minimal.h
 * @brief Ultra-lightweight SLMP (MC Protocol) Client for Embedded C++.
 * 
 * Provides a minimal, buffer-efficient implementation of the SLMP protocol
 * suitable for resource-constrained ESP32/RP2040-class embedded systems.
 *
 * Design intent:
 * - require strict ISO C++17 without compiler extensions
 * - keep the core API deterministic and buffer-oriented
 * - require caller-owned buffers instead of hidden heap allocation
 * - expose both blocking and cooperative non-blocking flows
 * - keep convenience helpers in @ref slmp_high_level.h so the core path stays small
 * 
 * @author FA-YOSHINOBU
 * @copyright MIT License
 */

#ifndef SLMP_MINIMAL_H
#define SLMP_MINIMAL_H

#include <stddef.h>
#include <stdint.h>

/**
 * @namespace slmp
 * @brief Root namespace for all SLMP communication components.
 */
namespace slmp {

namespace detail {
struct SlmpClientAccess;
}

/** @brief Immutable lifetime traffic-counter snapshot for one client. */
struct TrafficStats {
    uint64_t request_count;  ///< Complete request frames accepted by the transport.
    uint64_t tx_bytes;       ///< Bytes in complete request frames accepted by the transport.
    uint64_t rx_bytes;       ///< Bytes in complete response frames received.
};

/**
 * @defgroup SLMP_Core Core API
 * @brief Essential SLMP client and types.
 *
 * This is the low-level API surface. Use it when you want explicit
 * `DeviceAddress` values, caller-owned buffers, and direct control over
 * request scheduling and transport behavior.
 * @{
 */

/**
 * @enum Error
 * @brief Error codes returned by SLMP operations.
 */
enum class Error : uint8_t {
    Ok = 0,                 ///< Operation successful.
    InvalidArgument,        ///< One or more arguments are invalid (e.g. nullptr or range error).
    UnsupportedDevice,      ///< The requested device code is not supported by this library or target PLC.
    BufferTooSmall,         ///< Provided buffer capacity is insufficient for request or response.
    NotConnected,           ///< Transport layer is not connected.
    Timeout,                ///< The configured absolute transaction deadline expired.
    Closed,                 ///< The active operation was interrupted by local close().
    TransportError,         ///< A non-timeout transport I/O failure occurred.
    ProtocolError,          ///< Malformed packet or protocol violation detected.
    PlcError,               ///< PLC returned a non-zero end code (use @ref SlmpClient::lastEndCode to get details).
    ProfileFeatureBlocked,  ///< Strict PLC profile guard blocked a feature before transport.
    Busy,                   ///< An asynchronous operation is already in progress.
    OutcomeUnknown,         ///< A state-changing request may have reached the PLC, but confirmation failed.
};

/**
 * @brief Structured SLMP error information returned after a non-zero end code.
 *
 * When at least the 9-byte structured block is present, the client exposes it
 * only after its route, command, and subcommand match the active request.
 * Additional trailing response data is permitted and remains available from
 * @ref SlmpClient::lastResponseFrame.
 */
struct SlmpErrorInfo {
    bool present = false;       ///< True when the PLC response contained the 9-byte error information block.
    uint8_t network = 0U;       ///< Network number reported by the PLC.
    uint8_t station = 0U;       ///< Station number reported by the PLC.
    uint16_t module_io = 0U;    ///< Module I/O number reported by the PLC.
    uint8_t multidrop = 0U;     ///< Multidrop station number reported by the PLC.
    uint16_t command = 0U;      ///< Command code associated with the PLC error.
    uint16_t subcommand = 0U;   ///< Subcommand code associated with the PLC error.
    uint8_t raw[9] = {};        ///< Raw 9-byte error information block.
};

/**
 * @enum ProfileFeatureKey
 * @brief Capability feature keys used by the built-in Ethernet profile guard.
 */
enum class ProfileFeatureKey : uint8_t {
    TypeName,
    Direct,
    Random,
    Block,
    Monitor,
    ExtModuleAccess,
    ExtLinkDirect,
    HgCpuBuffer,
    LongDevicePath,
    Lz32BitPath,
};

/**
 * @enum FrameType
 * @brief SLMP frame formats supported by the library.
 */
enum class FrameType : uint8_t {
    Frame3E,                ///< Standard 3E frame (most common for Q/L/iQ-R).
    Frame4E,                ///< 4E frame (extended functionality, used for iQ-R specific features).
};

/**
 * @enum CompatibilityMode
 * @brief Subcommand selection for device access.
 * 
 * Determines whether to use modern iQ-R extended subcommands or legacy Q/L subcommands.
 */
enum class CompatibilityMode : uint8_t {
    iQR,     ///< Use subcommands 0x0002/0x0003 (iQ-R series extensions). Supports larger address ranges.
    Legacy,  ///< Use subcommands 0x0000/0x0001 (Legacy Q/L series).
};

/**
 * @enum PlcProfile
 * @brief Canonical PLC profile used by the core client for profile-specific guards.
 */
enum class PlcProfile : uint8_t {
    Unspecified = 0,
    IqF = 1,
    IqR = 2,
    IqRRj71En71 = 14,
    IqL = 3,
    MxF = 4,
    MxR = 5,
    MxRRj71En71 = 15,
    QCpu = 6,
    LCpu = 7,
    QnU = 8,
    QnUDV = 9,
    QCpuQj71E71100 = 10,
    LCpuLj71E71100 = 11,
    QnUQj71E71100 = 12,
    QnUDVQj71E71100 = 13,
};

/**
 * @enum ProfileLimitKey
 * @brief Canonical key for one profile-specific SLMP request limit.
 */
enum class ProfileLimitKey : uint8_t {
    DirectWordRead,
    DirectWordWrite,
    DirectBitRead,
    DirectBitWrite,
    RandomReadWord,
    RandomWriteWord,
    RandomWriteBit,
    MonitorRegisterWord,
    RandomReadWordExt,
    RandomWriteWordExt,
    RandomWriteBitExt,
    MonitorRegisterWordExt,
};

/**
 * @struct ProfileLimit
 * @brief Operational request limits for one PLC profile and limit key.
 */
struct ProfileLimit {
    size_t max_points = 0U;                 ///< Maximum point count accepted by one request.
    size_t weighted_max_points = 0U;        ///< Weighted maximum when @ref has_weighted_max_points is true.
    bool has_weighted_max_points = false;   ///< True only for commands with a second weighted limit.
};

/**
 * @brief Read one request limit from the canonical table used by validation.
 * @param profile Canonical PLC profile.
 * @param key Requested limit key.
 * @param out_limit Receives the operational limit on success and is unchanged on failure.
 * @return True when the profile/key pair has a canonical value.
 *
 * This synchronous metadata lookup performs no PLC communication.
 */
bool profileLimit(PlcProfile profile, ProfileLimitKey key, ProfileLimit& out_limit) noexcept;

/**
 * @brief Structured information for @ref Error::ProfileFeatureBlocked.
 */
struct ProfileFeatureErrorInfo {
    bool present = false;               ///< True when the last error was produced by the profile guard.
    PlcProfile profile = PlcProfile::Unspecified; ///< Selected PLC profile.
    const char* profile_id = nullptr;   ///< Canonical profile ID such as `melsec:qnudv`.
    const char* feature_key = nullptr;  ///< Capability feature key such as `block`.
    const char* state = nullptr;        ///< Capability state, `blocked` or `unverified`.
    const char* evidence = nullptr;     ///< Evidence or policy note from the embedded table.
};

/** @} */ // end of SLMP_Core

/**
 * @defgroup SLMP_Devices Device Definition
 * @brief Device codes and addressing helpers.
 * @{
 */

/**
 * @enum DeviceCode
 * @brief SLMP binary device codes (Subcommand dependent).
 */
enum class DeviceCode : uint16_t {
    SM = 0x0091,            ///< Special Relay
    SD = 0x00A9,            ///< Special Register
    X = 0x009C,             ///< Input
    Y = 0x009D,             ///< Output
    M = 0x0090,             ///< Internal Relay
    L = 0x0092,             ///< Latch Relay
    F = 0x0093,             ///< Annunciator
    V = 0x0094,             ///< Edge Relay
    B = 0x00A0,             ///< Link Relay
    S = 0x0098,             ///< Step Relay
    D = 0x00A8,             ///< Data Register
    W = 0x00B4,             ///< Link Register
    TS = 0x00C1,            ///< Timer Contact
    TC = 0x00C0,            ///< Timer Coil
    TN = 0x00C2,            ///< Timer Current Value
    LTS = 0x0051,           ///< Long Timer Contact
    LTC = 0x0050,           ///< Long Timer Coil
    LTN = 0x0052,           ///< Long Timer Current Value
    STS = 0x00C7,           ///< Retentive Timer Contact
    STC = 0x00C6,           ///< Retentive Timer Coil
    STN = 0x00C8,           ///< Retentive Timer Current Value
    LSTS = 0x0059,          ///< Long Retentive Timer Contact
    LSTC = 0x0058,          ///< Long Retentive Timer Coil
    LSTN = 0x005A,          ///< Long Retentive Timer Current Value
    CS = 0x00C4,            ///< Counter Contact
    CC = 0x00C3,            ///< Counter Coil
    CN = 0x00C5,            ///< Counter Current Value
    LCS = 0x0055,           ///< Long Counter Contact
    LCC = 0x0054,           ///< Long Counter Coil
    LCN = 0x0056,           ///< Long Counter Current Value
    SB = 0x00A1,            ///< Link Special Relay
    SW = 0x00B5,            ///< Link Special Register
    DX = 0x00A2,            ///< Direct Input
    DY = 0x00A3,            ///< Direct Output
    Z = 0x00CC,             ///< Index Register
    LZ = 0x0062,            ///< Long Index Register
    R = 0x00AF,             ///< File Register
    ZR = 0x00B0,            ///< File Register (Continuous)
    RD = 0x002C,            ///< Refresh Data Register
    G = 0x00AB,             ///< Buffer Memory
    HG = 0x002E,            ///< Long Buffer Memory
};

/** @brief Return true when a device family has bit-addressable semantic units. */
bool isBitDeviceCode(DeviceCode code) noexcept;
/** @brief Return true when a device family has word-addressable semantic units. */
bool isWordDeviceCode(DeviceCode code) noexcept;

/**
 * @class DeviceAddress
 * @brief Immutable, profile-bound device code and wire address.
 */
class DeviceAddress {
  public:
    constexpr DeviceAddress(PlcProfile profile_value, DeviceCode code_value, uint32_t number_value)
        : profile_(profile_value), code_(code_value), number_(number_value) {}

    /** @brief Canonical PLC profile used to interpret and format this address. */
    constexpr PlcProfile profile() const noexcept { return profile_; }
    /** @brief Device type code such as D, M, or X. */
    constexpr DeviceCode code() const noexcept { return code_; }
    /** @brief Wire-level numeric address. */
    constexpr uint32_t number() const noexcept { return number_; }

  private:
    PlcProfile profile_;      ///< Canonical PLC profile used to interpret this address.
    DeviceCode code_;         ///< Device type code (e.g. D, M, X).
    uint32_t number_;         ///< Numeric address (index). Use @ref dev::dec or @ref dev::hex.
};

/**
 * @struct DeviceBlockRead
 * @brief Description for a contiguous block of devices to read.
 */
struct DeviceBlockRead {
    DeviceAddress device;   ///< Starting device address.
    uint16_t points;        ///< Number of points to read.
};

/**
 * @struct DeviceBlockWrite
 * @brief Description for a contiguous block of devices to write.
 */
struct DeviceBlockWrite {
    DeviceAddress device;   ///< Starting device address.
    const uint16_t* values; ///< Pointer to 16-bit block-point values; bit blocks pack 16 devices per element.
    uint16_t points;        ///< Number of 16-bit block points to write.
};

/**
 * @namespace slmp::dev
 * @brief Fluent API for defining device addresses.
 *
 * This namespace is the recommended way to create @ref DeviceAddress values in
 * application code. It keeps the call site explicit about whether the PLC uses
 * decimal numbering or MELSEC hexadecimal numbering.
 *
 * Typical usage:
 * @code
 * auto d100 = slmp::dev::D(profile, slmp::dev::dec(100));
 * auto x1a  = slmp::dev::X(profile, slmp::dev::hex(0x1A));
 * auto rd10 = slmp::dev::RD(profile, slmp::dev::dec(10));
 * auto ltn0 = slmp::dev::LTN(profile, slmp::dev::dec(0));
 * @endcode
 *
 * Device families exposed here match the generic direct-access helpers in
 * @ref SlmpClient. Qualified unit-buffer `Un\\G`, CPU-buffer `U3En\\G`, CPU
 * periodic-buffer `U3En\\HG` (n = 0..3), and link-direct `Jn\\device` forms use
 * @ref ExtendedDeviceSpec instead of these factory helpers.
 */
namespace dev {

/** @brief Wrapper type used to mark a device number as decimal. */
struct DecNo { uint32_t value; };
/** @brief Wrapper type used to mark a device number as hexadecimal. */
struct HexNo { uint32_t value; };

/**
 * @brief Mark a PLC device number as decimal.
 * @param value Decimal device number, for example `100` for `D100`.
 * @return Decimal-number wrapper consumed by the device helper factories.
 */
constexpr DecNo dec(uint32_t value) { return {value}; }
/**
 * @brief Mark a PLC device number as hexadecimal.
 * @param value Hexadecimal device number, for example `0x1A` for `X1A`.
 * @return Hexadecimal-number wrapper consumed by the device helper factories.
 */
constexpr HexNo hex(uint32_t value) { return {value}; }

#define SLMP_DEC_DEVICE_HELPER(name)           \
    constexpr DeviceAddress name(PlcProfile profile, DecNo number) { \
        return {profile, DeviceCode::name, number.value}; \
    }

#define SLMP_HEX_DEVICE_HELPER(name)           \
    constexpr DeviceAddress name(PlcProfile profile, HexNo number) { \
        return {profile, DeviceCode::name, number.value}; \
    }

/** @name Decimal Device Helpers
 * Helpers for devices that use MELSEC decimal numbering.
 *
 * This group includes standard relay/register devices, timer and counter
 * families, long timer / long retentive timer / long counter families, and
 * index/register families such as `Z`, `LZ`, `R`, `ZR`, and `RD`.
 *
 * Example:
 * @code
 * auto word = slmp::dev::D(profile, slmp::dev::dec(100));
 * auto coil = slmp::dev::LCC(profile, slmp::dev::dec(5));
 * auto reg  = slmp::dev::RD(profile, slmp::dev::dec(10));
 * @endcode
 * @{
 */
SLMP_DEC_DEVICE_HELPER(SM)
SLMP_DEC_DEVICE_HELPER(SD)
SLMP_DEC_DEVICE_HELPER(M)
SLMP_DEC_DEVICE_HELPER(L)
SLMP_DEC_DEVICE_HELPER(S)
SLMP_DEC_DEVICE_HELPER(V)
SLMP_DEC_DEVICE_HELPER(D)
SLMP_DEC_DEVICE_HELPER(TS)
SLMP_DEC_DEVICE_HELPER(TC)
SLMP_DEC_DEVICE_HELPER(TN)
SLMP_DEC_DEVICE_HELPER(LTS)
SLMP_DEC_DEVICE_HELPER(LTC)
SLMP_DEC_DEVICE_HELPER(LTN)
SLMP_DEC_DEVICE_HELPER(STS)
SLMP_DEC_DEVICE_HELPER(STC)
SLMP_DEC_DEVICE_HELPER(STN)
SLMP_DEC_DEVICE_HELPER(LSTS)
SLMP_DEC_DEVICE_HELPER(LSTC)
SLMP_DEC_DEVICE_HELPER(LSTN)
SLMP_DEC_DEVICE_HELPER(CS)
SLMP_DEC_DEVICE_HELPER(CC)
SLMP_DEC_DEVICE_HELPER(CN)
SLMP_DEC_DEVICE_HELPER(LCS)
SLMP_DEC_DEVICE_HELPER(LCC)
SLMP_DEC_DEVICE_HELPER(LCN)
SLMP_DEC_DEVICE_HELPER(Z)
SLMP_DEC_DEVICE_HELPER(LZ)
SLMP_DEC_DEVICE_HELPER(R)
SLMP_DEC_DEVICE_HELPER(ZR)
SLMP_DEC_DEVICE_HELPER(RD)
/** @} */

/** @name Hexadecimal Device Helpers
 * Helpers for devices that follow MELSEC hexadecimal numbering.
 *
 * Use these factories together with @ref hex. This applies to `X`, `Y`, `B`,
 * `W`, `SB`, `SW`, `DX`, and `DY`.
 *
 * Example:
 * @code
 * auto x1a = slmp::dev::X(profile, slmp::dev::hex(0x1A));
 * auto w20 = slmp::dev::W(profile, slmp::dev::hex(0x20));
 * @endcode
 * @{
 */
SLMP_HEX_DEVICE_HELPER(X)
SLMP_HEX_DEVICE_HELPER(Y)
SLMP_HEX_DEVICE_HELPER(B)
SLMP_HEX_DEVICE_HELPER(W)
SLMP_HEX_DEVICE_HELPER(SB)
SLMP_HEX_DEVICE_HELPER(SW)
SLMP_HEX_DEVICE_HELPER(DX)
SLMP_HEX_DEVICE_HELPER(DY)
/** @} */

/**
 * @brief Create an annunciator (`F`) device address.
 * @param profile Canonical PLC profile bound to the address.
 * @param number Decimal annunciator number such as `slmp::dev::dec(10)`.
 * @return Device address for `F<number>`.
 *
 * @details This helper is named `FDevice` instead of `F` because some
 * embedded toolchains define `F` as a macro.
 */
constexpr DeviceAddress FDevice(PlcProfile profile, DecNo number) {
    return {profile, DeviceCode::F, number.value};
}

#undef SLMP_DEC_DEVICE_HELPER
#undef SLMP_HEX_DEVICE_HELPER

/**
 * @brief Create a contiguous block-read descriptor.
 * @param device First device in the block.
 * @param points Number of points to read from @p device onward.
 * @return Descriptor suitable for @ref SlmpClient::readBlock and related APIs.
 */
constexpr DeviceBlockRead blockRead(DeviceAddress device, uint16_t points) {
    return {device, points};
}

/**
 * @brief Create a contiguous block-write descriptor.
 * @param device First device in the block.
 * @param values Caller-owned 16-bit block-point values in PLC order.
 * @param points Number of 16-bit block points to write from @p values.
 * @return Descriptor suitable for @ref SlmpClient::writeBlock and related APIs.
 *
 * @note For bit-block writes, each `uint16_t` element is one packed block point
 * representing 16 consecutive bit devices. Every bit pattern from `0x0000`
 * through `0xFFFF` is valid and is serialized little-endian without boolean
 * normalization. This differs from direct and random bit writes, which accept
 * one `bool` value per device.
 */
constexpr DeviceBlockWrite blockWrite(DeviceAddress device, const uint16_t* values, uint16_t points) {
    return {device, values, points};
}

}  // namespace dev

/**
 * @struct LongTimerResult
 * @brief Decoded result for one long timer or long retentive timer entry.
 *
 * Each entry occupies 4 words in the device memory:
 * [current_lo, current_hi, status_word, reserved].
 *
 * This structure is returned by the dedicated long timer helpers instead of
 * exposing the raw 4-word payload directly. The helper keeps the wire format
 * available through @ref status_word while also decoding the current value and
 * the commonly-used contact / coil bits.
 */
struct LongTimerResult {
    uint32_t current_value; ///< Current timer value assembled from `current_lo` and `current_hi`.
    bool contact;           ///< Contact state (`LTS` / `LSTS`, decoded from `status_word & 0x0002`).
    bool coil;              ///< Coil state (`LTC` / `LSTC`, decoded from `status_word & 0x0001`).
    uint16_t status_word;   ///< Raw status word returned by the PLC for callers that need bit-exact inspection.
};

/**
 * @struct LabelName
 * @brief UTF-16-LE label name for label commands.
 *
 * Use 2-byte characters as-is from the label string.
 * @code
 * static const uint16_t kMyLabel[] = {'V','a','r','1'};
 * slmp::LabelName name = { kMyLabel, 4 };
 * @endcode
 */
struct LabelName {
    const uint16_t* chars;  ///< UTF-16-LE characters
    uint16_t length;        ///< Number of characters (not bytes)
};

/**
 * @struct LabelArrayReadPoint
 * @brief Single label read entry for @ref SlmpClient::readArrayLabels.
 *
 * Unit 0 is a logical bit count and occupies `ceil(length / 16) * 2` wire bytes.
 * Unit 1 is a logical byte count and occupies `ceil(length / 2) * 2` wire bytes.
 */
struct LabelArrayReadPoint {
    LabelName label;
    uint8_t unit_specification;   ///< 0=bit, 1=byte
    uint16_t array_data_length;   ///< Logical bit or byte count; must be non-zero
};

/**
 * @struct LabelArrayReadResult
 * @brief Single label read result from @ref SlmpClient::readArrayLabels.
 *
 * @note @p data points into the internal rx_buffer and is valid only until the next operation.
 */
struct LabelArrayReadResult {
    uint8_t dt_id;                ///< Data type identifier
    uint8_t unit_specification;   ///< 0=bit, 1=byte
    uint16_t array_data_length;   ///< Logical bit or byte count
    const uint8_t* data;          ///< Pointer into rx_buffer (valid until next operation)
    size_t data_bytes;            ///< Byte length of data
};

/**
 * @struct LabelArrayWritePoint
 * @brief Single label write entry for @ref SlmpClient::writeArrayLabels.
 *
 * @p data_bytes must equal the padded two-byte wire length derived from
 * @p unit_specification and @p array_data_length.
 */
struct LabelArrayWritePoint {
    LabelName label;
    uint8_t unit_specification;   ///< 0=bit, 1=byte
    uint16_t array_data_length;   ///< Logical bit or byte count; must be non-zero
    const uint8_t* data;          ///< Data to write
    size_t data_bytes;            ///< Exact padded wire length
};

/**
 * @struct LabelRandomReadResult
 * @brief Single result from @ref SlmpClient::readRandomLabels.
 *
 * @note @p data points into the internal rx_buffer and is valid only until the next operation.
 */
struct LabelRandomReadResult {
    uint8_t dt_id;          ///< Data type identifier
    uint8_t spare;          ///< Reserved byte
    uint16_t result_length; ///< Positive, even byte length of data
    const uint8_t* data;    ///< Pointer into rx_buffer (valid until next operation)
};

/**
 * @struct LabelRandomWritePoint
 * @brief Single write entry for @ref SlmpClient::writeRandomLabels.
 */
struct LabelRandomWritePoint {
    LabelName label;
    const uint8_t* data;    ///< Data to write
    uint16_t data_bytes;    ///< Positive, even byte length
};

/**
 * @struct ExtendedDeviceSpec
 * @brief Semantic qualified address for Extended Device operations.
 *
 * Represents a unit buffer (`Un&#92;G`), CPU buffer (`U3En&#92;G`), CPU
 * periodic buffer (`U3En&#92;HG`, where n is 0 through 3), or link direct
 * (`Jn&#92;device`) target.
 * Use the static factory methods to construct.
 */
struct ExtendedDeviceSpec {
    struct ModuleBufferAddress {
        uint16_t slot;
        bool use_hg;
        uint32_t dev_no;
    };

    struct LinkDirectAddress {
        uint8_t j_net;
        DeviceCode code;
        uint32_t dev_no;
    };

    enum class Kind : uint8_t { ModuleBuf, LinkDirect } kind;
    union {
        ModuleBufferAddress mod;
        LinkDirectAddress link;
    };
    /**
     * @brief Construct a unit/CPU buffer device (`Un&#92;G`, `U3En&#92;G`, or `U3En&#92;HG`).
     *
     * HG requires n from 0 through 3.
     */
    static inline ExtendedDeviceSpec moduleBuf(uint16_t slot, bool use_hg, uint32_t dev_no) noexcept {
        ExtendedDeviceSpec s{}; s.kind = Kind::ModuleBuf; s.mod.slot = slot; s.mod.use_hg = use_hg; s.mod.dev_no = dev_no; return s;
    }
    /** @brief Construct a link direct device (`J&#92;device`). */
    static inline ExtendedDeviceSpec linkDirect(uint8_t j_net, DeviceCode code, uint32_t dev_no) noexcept {
        ExtendedDeviceSpec s{}; s.kind = Kind::LinkDirect; s.link.j_net = j_net; s.link.code = code; s.link.dev_no = dev_no; return s;
    }
};

/** @brief Migration alias for @ref ExtendedDeviceSpec. */
using ExtDeviceSpec = ExtendedDeviceSpec;

/** @} */ // end of SLMP_Devices

/**
 * @defgroup SLMP_Transport Transport Interface
 * @brief Abstraction for communication layers.
 * @{
 */

/**
 * @namespace slmp::module_io
 * @brief Named SLMP request-header module I/O numbers for CPU routing from SLMP specification SH080956.
 */
namespace module_io {

constexpr uint16_t ControlSystemCpu = 0x03D0; ///< Control system CPU in a redundant CPU system.
constexpr uint16_t StandbySystemCpu = 0x03D1;  ///< Standby system CPU in a redundant CPU system.
constexpr uint16_t SystemACpu = 0x03D2;        ///< System A CPU in a redundant CPU system.
constexpr uint16_t SystemBCpu = 0x03D3;        ///< System B CPU in a redundant CPU system.
constexpr uint16_t MultipleCpu1 = 0x03E0;      ///< CPU No. 1 in a multi-CPU system.
constexpr uint16_t MultipleCpu2 = 0x03E1;      ///< CPU No. 2 in a multi-CPU system.
constexpr uint16_t MultipleCpu3 = 0x03E2;      ///< CPU No. 3 in a multi-CPU system.
constexpr uint16_t MultipleCpu4 = 0x03E3;      ///< CPU No. 4 in a multi-CPU system.
constexpr uint16_t RemoteHead1 = MultipleCpu1; ///< Remote head No. 1 route.
constexpr uint16_t RemoteHead2 = MultipleCpu2; ///< Remote head No. 2 route.
constexpr uint16_t ControlSystemRemoteHead = ControlSystemCpu; ///< Control system remote head route.
constexpr uint16_t StandbySystemRemoteHead = StandbySystemCpu; ///< Standby system remote head route.
constexpr uint16_t OwnStation = 0x03FF;        ///< Own station route.

}  // namespace module_io

/**
 * @struct TargetAddress
 * @brief SLMP target station routing information.
 */
struct TargetAddress {
    uint8_t network;     ///< Network number.
    uint8_t station;     ///< Station number.
    uint16_t module_io;  ///< Module I/O number.
    uint8_t multidrop;   ///< Multidrop station number.

    constexpr TargetAddress(uint8_t network_value, uint8_t station_value, uint16_t module_io_value, uint8_t multidrop_value)
        : network(network_value), station(station_value), module_io(module_io_value), multidrop(multidrop_value) {}
};

/**
 * @struct TypeNameInfo
 * @brief PLC model and hardware information.
 */
struct TypeNameInfo {
    char model[17];             ///< Model name string (max 16 chars + null).
    uint16_t model_code;        ///< Internal model code.
    bool has_model_code;        ///< True if model code is valid.
};

/**
 * @enum CpuOperationStatus
 * @brief Decoded CPU operation state from the lower 4 bits of SD203.
 */
enum class CpuOperationStatus : uint8_t {
    Unknown = 0xFF,
    Run = 0x00,
    Stop = 0x02,
    Pause = 0x03,
};

/**
 * @struct CpuOperationState
 * @brief Decoded CPU operation state read from SD203.
 */
struct CpuOperationState {
    CpuOperationStatus status = CpuOperationStatus::Unknown; ///< Decoded operation state.
    uint16_t raw_status_word = 0U; ///< Full raw word value read from SD203.
    uint8_t raw_code = 0U; ///< Lower 4-bit masked status code from SD203.
};

/**
 * @class ITransport
 * @brief Abstract interface for the underlying transport layer (TCP/UDP/Serial).
 * 
 * Implement this interface to support custom communication stacks.
 * For Arduino-compatible ESP32/RP2040 cores, see @ref ArduinoClientTransport
 * or @ref ArduinoUdpTransport.
 */
class ITransport {
  public:
    virtual ~ITransport() = default;

    /**
     * @brief Connect to an IPv4 host.
     *
     * IPv6 is unsupported. Implementations may accept an IPv4 literal or a
     * hostname, but hostname resolution must select IPv4 only and must never
     * fall back to IPv6. This explicit operation is outside the SLMP
     * transaction deadline; the implementation owns and documents its
     * connection blocking bound.
     */
    virtual bool connect(const char* host, uint16_t port) = 0;
    /** @brief Close connection. */
    virtual void close() = 0;
    /** @brief Check connection status. */
    virtual bool connected() const = 0;
    /**
     * @brief Maximum complete request frame accepted by this transport.
     *
     * Stream transports return `static_cast<size_t>(-1)`. Datagram adapters
     * return their complete datagram ceiling. Every custom transport must
     * declare this explicitly so a datagram transport cannot silently bypass
     * request-size validation.
     */
    virtual size_t maximumRequestFrameSize() const = 0;
    /** @brief Block until all data is written. */
    virtual bool writeAll(const uint8_t* data, size_t length) = 0;
    /** @brief Block until exact length is read. */
    virtual bool readExact(uint8_t* data, size_t length, uint32_t timeout_ms) = 0;

    /** @brief Non-blocking write; must return promptly so the client can enforce its absolute deadline. */
    virtual size_t write(const uint8_t* data, size_t length) = 0;
    /** @brief Non-blocking read; must return promptly so the client can enforce its absolute deadline. */
    virtual size_t read(uint8_t* data, size_t length) = 0;
    /** @brief Check pending read data length. */
    virtual size_t available() = 0;

    /**
     * @brief Cooperatively wait for transport or scheduler progress.
     *
     * Synchronous SlmpClient operations call this exactly once after an
     * update cycle leaves an active request without protocol or transport
     * progress. @p maximum_wait_ms is bounded by the remaining absolute
     * transaction deadline. The implementation may return earlier, but must
     * relinquish execution to the platform scheduler/network stack or block
     * for relevant transport readiness, and must not return later than the
     * supplied bound.
     *
     * This operation must not send, receive, complete, retry, replay, or
     * otherwise mutate an SLMP request. An empty implementation that leaves a
     * synchronous caller in an unbounded tight spin does not conform.
     */
    virtual void cooperativeWait(uint32_t maximum_wait_ms) = 0;

    /**
     * @brief Report bytes remaining in the datagram currently being read.
     *
     * Datagram transports return true after assigning @p bytes. Stream
     * transports return false.
     * The SLMP decoder uses a known datagram boundary to reject truncated or
     * concatenated response packets before their payload is interpreted.
     */
    virtual bool currentDatagramBytesRemaining(size_t& bytes) const = 0;
};

/** @} */ // end of SLMP_Transport

/**
 * @class SlmpClient
 * @brief Main SLMP client implementation.
 * 
 * This class is the core low-level client. It is designed to be:
 * - **Memory Efficient**: No dynamic allocation. User provides buffers.
 * - **Flexible**: Supports synchronous (blocking) and asynchronous (non-blocking) calls.
 * - **Robust**: Validates buffer capacities and protocol state.
 *
 * Use this class directly when you want deterministic firmware behavior.
 * If you prefer string device addresses such as `D100` or `D200:F`, see the
 * optional helper facade in @ref slmp_high_level.h.
 *
 * Each low-level operation emits at most one SLMP request and never splits or
 * retries automatically. The client preflights its complete request frame,
 * maximum response frame, and caller output capacity before encoding or
 * transport activity. A device range must also fit the selected wire-format
 * namespace: Legacy/Q-L specifications end at `0xFFFFFF`, while iQ-R
 * specifications end at `0xFFFFFFFF`. Link-direct device specifications are
 * always Q/L layout and therefore always end at `0xFFFFFF`. An ordinary
 * word-device DWord or float32 consumes two device numbers. Word-unit access
 * to a bit device consumes sixteen bit numbers per wire word, its DWord form
 * consumes thirty-two, and one packed bit-block point also consumes sixteen.
 * Native long/DWord families retain their protocol-defined logical-device
 * widths. These wire checks do not impose a PLC model's usable device-range
 * catalog. Only one operation may be active per instance; same-instance
 * cross-thread invocation is unsupported. Synchronous methods call
 * ITransport::cooperativeWait only after an update cycle makes no progress.
 * The first consecutive no-progress cycle requests a scheduler yield with a
 * zero-millisecond bound; later consecutive no-progress cycles use at most a
 * one-millisecond bound and reset to yield-first after progress. Asynchronous
 * begin/update operation never calls that hook.
 * 
 * ### Synchronous Usage Example
 * @code
 * slmp::TargetAddress target(0x00, 0xFF, slmp::module_io::OwnStation, 0x00);
 * slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx_buf, 256, rx_buf, 256);
 * uint16_t val;
 * if (plc.readOneWord(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)), val) == slmp::Error::Ok) {
 *     // Success
 * }
 * @endcode
 * 
 * ### Asynchronous Usage Example
 * @code
 * if (plc.beginReadOneWord(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)), val, millis()) == slmp::Error::Ok) {
 *     while(plc.isBusy()) {
 *         plc.update(millis());
 *     }
 * }
 * @endcode
 */
class SlmpClient {
  public:
    /**
     * @brief Initialize client with transport and buffers.
     * @param transport Reference to transport implementation (must remain valid).
     * @param profile Concrete PLC profile. Unspecified profiles cannot connect or send.
     * @param target Complete SLMP route used by requests.
     * @param tx_buffer Pointer to transmission buffer.
     * @param tx_capacity Capacity of tx_buffer in bytes.
     * @param rx_buffer Pointer to reception buffer.
     * @param rx_capacity Capacity of rx_buffer in bytes.
     */
    SlmpClient(
        ITransport& transport,
        PlcProfile profile,
        const TargetAddress& target,
        uint8_t* tx_buffer,
        size_t tx_capacity,
        uint8_t* rx_buffer,
        size_t rx_capacity
    );

    /**
     * @brief Connect the configured transport to one PLC endpoint.
     * @param host PLC IPv4 address or hostname resolved by the transport to IPv4 only.
     * @param port SLMP TCP or UDP port such as 1025.
     * @return True when the underlying transport reports a successful IPv4 connect.
     * IPv6 literals are rejected before the transport is called.
     * The transport owns any connection deadline; @ref setTimeoutMs controls
     * only an SLMP transaction after connection. An active client returns
     * false and exposes @ref Error::Busy through @ref lastError.
     *
     * Call this once before using the synchronous helper API such as
     * @ref readWords, @ref readOneDWord, or @ref writeOneFloat32.
     */
    bool connect(const char* host, uint16_t port);
    /** @brief Close the current transport connection and clear in-flight state. */
    void close();
    /** @brief Check whether the transport is currently connected. */
    bool connected() const;

    /** @brief Get current target station routing. */
    const TargetAddress& target() const;

    /** @brief Get the profile-derived or explicitly paired manual frame format. */
    FrameType frameType() const;

    /** @brief Get the profile-derived or explicitly paired manual compatibility mode. */
    CompatibilityMode compatibilityMode() const;

    /**
     * @brief Set a concrete PLC profile and apply its frame/compatibility defaults.
     * @return @ref Error::Ok on success, or @ref Error::InvalidArgument when the
     * profile is not connection-selectable, or @ref Error::Busy while a request
     * is active. The existing configuration is kept when the change is rejected.
     */
    Error setPlcProfile(PlcProfile profile);
    /** @brief Return the concrete PLC profile retained by the client. */
    PlcProfile plcProfile() const;

    /**
     * @brief Set an explicit PLC profile while manually selecting frame and compatibility mode.
     *
     * This is intended for low-level verification and compatibility tooling that must
     * emit a specific SLMP frame shape while still keeping profile-based guards active.
     * Unknown enum values and changes during an active request are rejected without
     * changing the existing configuration. Normal applications should prefer
     * @ref setPlcProfile.
     */
    Error setManualProfile(PlcProfile profile, FrameType frame_type, CompatibilityMode mode);

    /** @brief Enable or disable Read/Write Block commands when the selected PLC profile permits them. */
    void setBlockAccessEnabled(bool enabled);
    /** @brief Return whether Read/Write Block commands are effectively enabled after PLC-profile guards. */
    bool blockAccessEnabled() const;

    /** @brief Set SLMP monitoring timer (units of 250ms). How long the PLC should wait for internal processing. */
    void setMonitoringTimer(uint16_t monitoring_timer);
    /** @brief Get current monitoring timer value. */
    uint16_t monitoringTimer() const;

    /**
     * @brief Set the absolute request timeout in milliseconds. Zero is rejected.
     *
     * This is an idle-only configuration operation. While any request is active
     * it returns @ref Error::Busy, including when `timeout_ms` is zero, and does
     * not alter either the configured value or the active request. The deadline
     * starts immediately before the active request's first transport write
     * attempt and snapshots the then-configured timeout. It is not extended by
     * partial I/O, discarded responses for another route or 4E serial number,
     * or later configuration attempts.
     */
    Error setTimeoutMs(uint32_t timeout_ms);
    /** @brief Get current timeout value. */
    uint32_t timeoutMs() const;

    /** @brief Get the error code from the last operation. */
    Error lastError() const;
    /**
     * @brief Return the machine-readable cause retained for @ref Error::OutcomeUnknown.
     *
     * Returns @ref Error::Ok unless @ref lastError is
     * @ref Error::OutcomeUnknown. An outcome-unknown result must never be
     * retried automatically; inspect the affected PLC state first.
     */
    Error lastOutcomeUnknownReason() const;
    /** @brief Get the PLC-specific end code from the last operation. Valid if lastError() is @ref Error::PlcError. */
    uint16_t lastEndCode() const;
    /** @brief Return true when the last PLC error included a structured 9-byte error information block. */
    bool hasLastErrorInfo() const;
    /** @brief Get structured error information from the last PLC error response. */
    const SlmpErrorInfo& lastErrorInfo() const;
    /** @brief Return true when the last error was a strict profile feature guard. */
    bool hasLastProfileFeatureErrorInfo() const;
    /** @brief Get structured information from the last strict profile guard error. */
    const ProfileFeatureErrorInfo& lastProfileFeatureErrorInfo() const;
    
    /** @brief Get pointer to the raw request frame buffer. */
    const uint8_t* lastRequestFrame() const;
    /** @brief Get the actual length of the last request frame. */
    size_t lastRequestFrameLength() const;
    /** @brief Get pointer to the raw response frame buffer. */
    const uint8_t* lastResponseFrame() const;
    /** @brief Get the actual length of the last response frame. */
    size_t lastResponseFrameLength() const;
    /** @brief Return cumulative traffic counters for this client lifetime. */
    TrafficStats trafficStats() const;

    // --- Synchronous (Blocking) API ---

    /**
     * @brief Read PLC model information for diagnostics.
     *
     * Profile selection is intentionally explicit in the high-level API. Do not
     * infer the active profile from this response.
     * @param out Receives the PLC model name and optional model code.
     * @return Operation result.
     */
    Error readTypeName(TypeNameInfo& out);
    /**
     * @brief Read SD203 and decode the CPU operation state from the lower 4 bits.
     * @param out Receives the decoded state and raw masked code.
     * @return Operation result.
     */
    Error readCpuOperationState(CpuOperationState& out);
    /**
     * @brief Read the raw latest self-diagnosis error code from SD0.
     * @param out Receives the unsigned 16-bit SD0 value.
     * @return Operation result from the single ordinary Direct Read request.
     */
    Error readLatestSelfDiagnosisErrorCode(uint16_t& out);
    /** 
     * @brief Read contiguous word devices.
     * @param device Start address.
     * @param points Number of words to read.
     * @param values Buffer to store read values.
     * @param value_capacity Capacity of values buffer (in elements).
     */
    Error readWords(const DeviceAddress& device, uint16_t points, uint16_t* values, size_t value_capacity);
    /**
     * @brief Write a contiguous word-device range.
     * @param device First word device in the range.
     * @param values Word values in PLC order.
     * @param count Number of words to write.
     * @return Operation result.
     */
    Error writeWords(const DeviceAddress& device, const uint16_t* values, size_t count);
    /**
     * @brief Read a contiguous bit-device range as boolean values.
     * @param device First bit device in the range.
     * @param points Number of bit points to read.
     * @param values Output buffer for the returned bit states.
     * @param value_capacity Capacity of @p values in elements.
     * @return Operation result.
     */
    Error readBits(const DeviceAddress& device, uint16_t points, bool* values, size_t value_capacity);
    /**
     * @brief Write a contiguous bit-device range from boolean values.
     * @param device First bit device in the range.
     * @param values Bit values in PLC order.
     * @param count Number of bit points to write.
     * @return Operation result.
     */
    Error writeBits(const DeviceAddress& device, const bool* values, size_t count);
    /**
     * @brief Read a contiguous DWord range as unsigned 32-bit values.
     * @param device First device in the range.
     * @param points Number of 32-bit values to read.
     * @param values Output buffer for the returned values.
     * @param value_capacity Capacity of @p values in elements.
     * @return Operation result.
     */
    Error readDWords(const DeviceAddress& device, uint16_t points, uint32_t* values, size_t value_capacity);
    /**
     * @brief Write a contiguous DWord range from unsigned 32-bit values.
     * @param device First device in the range.
     * @param values 32-bit values in PLC order.
     * @param count Number of 32-bit values to write.
     * @return Operation result.
     */
    Error writeDWords(const DeviceAddress& device, const uint32_t* values, size_t count);
    /**
     * @brief Read a contiguous range of IEEE-754 float32 values.
     * @param device First device in the range.
     * @param points Number of float32 values to read.
     * @param values Output buffer for the returned values.
     * @param value_capacity Capacity of @p values in elements.
     * @return Operation result.
     */
    Error readFloat32s(const DeviceAddress& device, uint16_t points, float* values, size_t value_capacity);
    /**
     * @brief Write a contiguous range of IEEE-754 float32 values.
     * @param device First device in the range.
     * @param values Float32 values in PLC order.
     * @param count Number of float32 values to write.
     * @return Operation result.
     */
    Error writeFloat32s(const DeviceAddress& device, const float* values, size_t count);

    /** @brief Read one 16-bit word value through the synchronous helper API. */
    Error readOneWord(const DeviceAddress& device, uint16_t& value);
    /** @brief Write one 16-bit word value through the synchronous helper API. */
    Error writeOneWord(const DeviceAddress& device, uint16_t value);
    /** @brief Read one direct bit-device value through the synchronous helper API. */
    Error readOneBit(const DeviceAddress& device, bool& value);
    /** @brief Write one direct bit-device value through the synchronous helper API. */
    Error writeOneBit(const DeviceAddress& device, bool value);
    /** @brief Read one unsigned 32-bit value through the synchronous helper API. */
    Error readOneDWord(const DeviceAddress& device, uint32_t& value);
    /** @brief Write one unsigned 32-bit value through the synchronous helper API. */
    Error writeOneDWord(const DeviceAddress& device, uint32_t value);
    /** @brief Read one IEEE-754 float32 value through the synchronous helper API. */
    Error readOneFloat32(const DeviceAddress& device, float& value);
    /** @brief Write one IEEE-754 float32 value through the synchronous helper API. */
    Error writeOneFloat32(const DeviceAddress& device, float value);

    /**
     * @brief Perform random read of multiple word and dword devices.
     *
     * Allows reading non-contiguous addresses in one request. This is one of
     * the main low-level batching primitives behind the optional high-level
     * snapshot helpers.
     */
    Error readRandom(
        const DeviceAddress* word_devices,
        size_t word_count,
        uint16_t* word_values,
        size_t word_value_capacity,
        const DeviceAddress* dword_devices,
        size_t dword_count,
        uint32_t* dword_values,
        size_t dword_value_capacity
    );
    /**
     * @brief Perform random write of multiple word and dword devices.
     *
     * This is the low-level counterpart to mixed typed writes in the optional
     * helper layer.
     */
    Error writeRandomWords(
        const DeviceAddress* word_devices,
        const uint16_t* word_values,
        size_t word_count,
        const DeviceAddress* dword_devices,
        const uint32_t* dword_values,
        size_t dword_count
    );
    /** @brief Perform random write of multiple bit devices. */
    Error writeRandomBits(const DeviceAddress* bit_devices, const bool* bit_values, size_t bit_count);

    // --- Extended Device operations (module buffer or link direct) ---

    /** @brief Read contiguous words through one semantic qualified address. */
    Error readWordsExtended(
        const ExtendedDeviceSpec& device,
        uint16_t points,
        uint16_t* values,
        size_t value_capacity
    );
    /** @brief Write contiguous words through one semantic qualified address. */
    Error writeWordsExtended(
        const ExtendedDeviceSpec& device,
        const uint16_t* values,
        size_t count
    );
    /** @brief Read contiguous bits from a link-direct qualified address. */
    Error readBitsExtended(
        const ExtendedDeviceSpec& device,
        uint16_t points,
        bool* values,
        size_t value_capacity
    );
    /** @brief Write contiguous bits to a link-direct qualified address. */
    Error writeBitsExtended(
        const ExtendedDeviceSpec& device,
        const bool* values,
        size_t count
    );

    /** @brief Random read using extended device specs (module buffer or link direct). */
    Error readRandomExtended(
        const ExtendedDeviceSpec* word_devices, size_t word_count,
        uint16_t* word_values, size_t word_value_capacity,
        const ExtendedDeviceSpec* dword_devices, size_t dword_count,
        uint32_t* dword_values, size_t dword_value_capacity
    );
    /** @brief Random write words using extended device specs. */
    Error writeRandomWordsExtended(
        const ExtendedDeviceSpec* word_devices, const uint16_t* word_values, size_t word_count,
        const ExtendedDeviceSpec* dword_devices, const uint32_t* dword_values, size_t dword_count
    );
    /** @brief Random write bits using extended device specs. */
    Error writeRandomBitsExtended(
        const ExtendedDeviceSpec* bit_devices,
        const bool* bit_values,
        size_t bit_count
    );

    /** @brief Migration delegate to @ref readRandomExtended. */
    Error readRandomExt(
        const ExtDeviceSpec* word_devices, size_t word_count,
        uint16_t* word_values, size_t word_value_capacity,
        const ExtDeviceSpec* dword_devices, size_t dword_count,
        uint32_t* dword_values, size_t dword_value_capacity
    ) {
        return readRandomExtended(
            word_devices, word_count, word_values, word_value_capacity,
            dword_devices, dword_count, dword_values, dword_value_capacity);
    }
    /** @brief Migration delegate to @ref writeRandomWordsExtended. */
    Error writeRandomWordsExt(
        const ExtDeviceSpec* word_devices, const uint16_t* word_values, size_t word_count,
        const ExtDeviceSpec* dword_devices, const uint32_t* dword_values, size_t dword_count
    ) {
        return writeRandomWordsExtended(
            word_devices, word_values, word_count,
            dword_devices, dword_values, dword_count);
    }
    /** @brief Migration delegate to @ref writeRandomBitsExtended. */
    Error writeRandomBitsExt(
        const ExtDeviceSpec* bit_devices,
        const bool* bit_values,
        size_t bit_count
    ) {
        return writeRandomBitsExtended(bit_devices, bit_values, bit_count);
    }

    // --- Monitor (0x0801 / 0x0802) ---

    /**
     * @brief Register devices for monitoring (command 0x0801).
     *
     * Register once, then call @ref runMonitorCycle repeatedly to read current
     * values without rebuilding the monitor list every cycle.
     */
    Error registerMonitorDevices(
        const DeviceAddress* word_devices, size_t word_count,
        const DeviceAddress* dword_devices, size_t dword_count
    );
    /** @brief Register devices for monitoring using extended device specs (command 0x0801). */
    Error registerMonitorDevicesExtended(
        const ExtendedDeviceSpec* word_devices, size_t word_count,
        const ExtendedDeviceSpec* dword_devices, size_t dword_count
    );
    /** @brief Migration delegate to @ref registerMonitorDevicesExtended. */
    Error registerMonitorDevicesExt(
        const ExtDeviceSpec* word_devices, size_t word_count,
        const ExtDeviceSpec* dword_devices, size_t dword_count
    ) {
        return registerMonitorDevicesExtended(
            word_devices, word_count, dword_devices, dword_count);
    }
    /**
     * @brief Execute monitor cycle (command 0x0802).
     *
     * Returns values for the devices previously registered by
     * @ref registerMonitorDevices or @ref registerMonitorDevicesExtended.
     * The combined count must be nonzero and within the active profile's
     * monitor-registration limit.
     * @param word_values Destination for registered word-device values.
     * @param word_value_capacity Number of uint16_t elements available in word_values.
     * @param word_count Expected registered word-device count.
     * @param dword_values Destination for registered DWord-device values.
     * @param dword_value_capacity Number of uint32_t elements available in dword_values.
     * @param dword_count Expected registered DWord-device count.
     */
    Error runMonitorCycle(
        uint16_t* word_values, size_t word_value_capacity, uint16_t word_count,
        uint32_t* dword_values, size_t dword_value_capacity, uint16_t dword_count
    );

    // --- Profile probing ---

    /** 
     * @brief Read multiple contiguous blocks in one request.
     * Blocks can be word-units or bit-units.
     */
    Error readBlock(
        const DeviceBlockRead* word_blocks,
        size_t word_block_count,
        const DeviceBlockRead* bit_blocks,
        size_t bit_block_count,
        uint16_t* word_values,
        size_t word_value_capacity,
        uint16_t* bit_values,
        size_t bit_value_capacity
    );
    /** @brief Write multiple contiguous blocks in one request. */
    Error writeBlock(
        const DeviceBlockWrite* word_blocks,
        size_t word_block_count,
        const DeviceBlockWrite* bit_blocks,
        size_t bit_block_count
    );
    enum class RemoteMode : uint16_t { Normal = 0x0001U, Force = 0x0003U };
    enum class RemoteClearMode : uint16_t {
        NoClear = 0x0000U,
        ClearExceptLatch = 0x0001U,
        ClearAll = 0x0002U,
    };

    /** @brief Remote RUN command. Set PLC to RUN state. */
    Error remoteRun(RemoteMode mode, RemoteClearMode clear_mode);
    /** @brief Remote STOP command. Set PLC to STOP state. */
    Error remoteStop();
    /** @brief Remote PAUSE command. Set PLC to PAUSE state. */
    Error remotePause(RemoteMode mode);
    /** @brief Remote LATCH CLEAR command. */
    Error remoteLatchClear();
    /** @brief Send Remote RESET, close the transport after transmission, and require reconnect before another request. */
    Error remoteReset();
    
    /** 
     * @brief Execute Self-test loopback.
     * Verifies the declared length, exact response size, and byte-for-byte echo.
     */
    Error selfTestLoopback(
        const uint8_t* data,
        size_t data_length,
        uint8_t* out,
        size_t out_capacity,
        size_t& out_length
    );
    
    /** @brief Clear PLC error state (Resets the error LED/status). */
    Error clearError();
    /** @brief Unlock remote password protected access. */
    Error remotePasswordUnlock(const char* password);
    /** @brief Lock remote password protected access. */
    Error remotePasswordLock(const char* password);

    // --- Asynchronous (Non-blocking) API ---

    /** 
     * @brief Advance asynchronous state machine.
     * Must be called frequently in your main loop to process pending I/O.
     * @param now_ms Current system time in milliseconds.
     */
    void update(uint32_t now_ms);
    /** @brief Check if an asynchronous operation is currently active. */
    bool isBusy() const;

    /** @brief Start async ReadTypeName. Result will be in @p out when busy becomes false. */
    Error beginReadTypeName(TypeNameInfo& out, uint32_t now_ms);
    /** @brief Start async ReadWords. Result will be in @p values when busy becomes false. */
    Error beginReadWords(const DeviceAddress& device, uint16_t points, uint16_t* values, size_t value_capacity, uint32_t now_ms);
    /** @brief Start async WriteWords. */
    Error beginWriteWords(const DeviceAddress& device, const uint16_t* values, size_t count, uint32_t now_ms);
    /** @brief Start async ReadBits. */
    Error beginReadBits(const DeviceAddress& device, uint16_t points, bool* values, size_t value_capacity, uint32_t now_ms);
    /** @brief Start async WriteBits. */
    Error beginWriteBits(const DeviceAddress& device, const bool* values, size_t count, uint32_t now_ms);
    /** @brief Start async ReadDWords. */
    Error beginReadDWords(const DeviceAddress& device, uint16_t points, uint32_t* values, size_t value_capacity, uint32_t now_ms);
    /** @brief Start async WriteDWords. */
    Error beginWriteDWords(const DeviceAddress& device, const uint32_t* values, size_t count, uint32_t now_ms);
    /** @brief Start async ReadFloat32s. */
    Error beginReadFloat32s(const DeviceAddress& device, uint16_t points, float* values, size_t value_capacity, uint32_t now_ms);
    /** @brief Start async WriteFloat32s. */
    Error beginWriteFloat32s(const DeviceAddress& device, const float* values, size_t count, uint32_t now_ms);
    
    /** @brief Start async ReadRandom. */
    Error beginReadRandom(
        const DeviceAddress* word_devices,
        size_t word_count,
        uint16_t* word_values,
        size_t word_value_capacity,
        const DeviceAddress* dword_devices,
        size_t dword_count,
        uint32_t* dword_values,
        size_t dword_value_capacity,
        uint32_t now_ms
    );
    /** @brief Start async WriteRandomWords. */
    Error beginWriteRandomWords(
        const DeviceAddress* word_devices,
        const uint16_t* word_values,
        size_t word_count,
        const DeviceAddress* dword_devices,
        const uint32_t* dword_values,
        size_t dword_count,
        uint32_t now_ms
    );
    /** @brief Start async WriteRandomBits. */
    Error beginWriteRandomBits(const DeviceAddress* bit_devices, const bool* bit_values, size_t bit_count, uint32_t now_ms);
    /** @brief Start async ReadWordsExtended. */
    Error beginReadWordsExtended(
        const ExtendedDeviceSpec& device,
        uint16_t points,
        uint16_t* values,
        size_t value_capacity,
        uint32_t now_ms
    );
    /** @brief Start async WriteWordsExtended. */
    Error beginWriteWordsExtended(
        const ExtendedDeviceSpec& device,
        const uint16_t* values,
        size_t count,
        uint32_t now_ms
    );
    /** @brief Start async ReadBitsExtended. */
    Error beginReadBitsExtended(
        const ExtendedDeviceSpec& device,
        uint16_t points,
        bool* values,
        size_t value_capacity,
        uint32_t now_ms
    );
    /** @brief Start async WriteBitsExtended. */
    Error beginWriteBitsExtended(
        const ExtendedDeviceSpec& device,
        const bool* values,
        size_t count,
        uint32_t now_ms
    );
    /** @brief Start async ReadRandomExtended. */
    Error beginReadRandomExtended(
        const ExtendedDeviceSpec* word_devices, size_t word_count,
        uint16_t* word_values, size_t word_value_capacity,
        const ExtendedDeviceSpec* dword_devices, size_t dword_count,
        uint32_t* dword_values, size_t dword_value_capacity,
        uint32_t now_ms
    );
    /** @brief Start async WriteRandomWordsExtended. */
    Error beginWriteRandomWordsExtended(
        const ExtendedDeviceSpec* word_devices, const uint16_t* word_values, size_t word_count,
        const ExtendedDeviceSpec* dword_devices, const uint32_t* dword_values, size_t dword_count,
        uint32_t now_ms
    );
    /** @brief Start async WriteRandomBitsExtended. */
    Error beginWriteRandomBitsExtended(
        const ExtendedDeviceSpec* bit_devices,
        const bool* bit_values,
        size_t bit_count,
        uint32_t now_ms
    );
    /** @brief Migration delegate to @ref beginReadRandomExtended. */
    Error beginReadRandomExt(
        const ExtDeviceSpec* word_devices, size_t word_count,
        uint16_t* word_values, size_t word_value_capacity,
        const ExtDeviceSpec* dword_devices, size_t dword_count,
        uint32_t* dword_values, size_t dword_value_capacity,
        uint32_t now_ms
    ) {
        return beginReadRandomExtended(
            word_devices, word_count, word_values, word_value_capacity,
            dword_devices, dword_count, dword_values, dword_value_capacity, now_ms);
    }
    /** @brief Migration delegate to @ref beginWriteRandomWordsExtended. */
    Error beginWriteRandomWordsExt(
        const ExtDeviceSpec* word_devices, const uint16_t* word_values, size_t word_count,
        const ExtDeviceSpec* dword_devices, const uint32_t* dword_values, size_t dword_count,
        uint32_t now_ms
    ) {
        return beginWriteRandomWordsExtended(
            word_devices, word_values, word_count,
            dword_devices, dword_values, dword_count, now_ms);
    }
    /** @brief Migration delegate to @ref beginWriteRandomBitsExtended. */
    Error beginWriteRandomBitsExt(
        const ExtDeviceSpec* bit_devices,
        const bool* bit_values,
        size_t bit_count,
        uint32_t now_ms
    ) {
        return beginWriteRandomBitsExtended(bit_devices, bit_values, bit_count, now_ms);
    }
    /** @brief Start async RegisterMonitorDevices. */
    Error beginRegisterMonitorDevices(
        const DeviceAddress* word_devices, size_t word_count,
        const DeviceAddress* dword_devices, size_t dword_count,
        uint32_t now_ms
    );
    /** @brief Start async RegisterMonitorDevicesExtended. */
    Error beginRegisterMonitorDevicesExtended(
        const ExtendedDeviceSpec* word_devices, size_t word_count,
        const ExtendedDeviceSpec* dword_devices, size_t dword_count,
        uint32_t now_ms
    );
    /** @brief Migration delegate to @ref beginRegisterMonitorDevicesExtended. */
    Error beginRegisterMonitorDevicesExt(
        const ExtDeviceSpec* word_devices, size_t word_count,
        const ExtDeviceSpec* dword_devices, size_t dword_count,
        uint32_t now_ms
    ) {
        return beginRegisterMonitorDevicesExtended(
            word_devices, word_count, dword_devices, dword_count, now_ms);
    }
    /** @brief Start async RunMonitorCycle. */
    Error beginRunMonitorCycle(
        uint16_t* word_values, size_t word_value_capacity, uint16_t word_count,
        uint32_t* dword_values, size_t dword_value_capacity, uint16_t dword_count,
        uint32_t now_ms
    );
    /** @brief Start async ReadBlock. */
    Error beginReadBlock(
        const DeviceBlockRead* word_blocks,
        size_t word_block_count,
        const DeviceBlockRead* bit_blocks,
        size_t bit_block_count,
        uint16_t* word_values,
        size_t word_value_capacity,
        uint16_t* bit_values,
        size_t bit_value_capacity,
        uint32_t now_ms
    );
    /** @brief Start async WriteBlock. */
    Error beginWriteBlock(
        const DeviceBlockWrite* word_blocks,
        size_t word_block_count,
        const DeviceBlockWrite* bit_blocks,
        size_t bit_block_count,
        uint32_t now_ms
    );
    /** @brief Start async RemoteRun. */
    Error beginRemoteRun(RemoteMode mode, RemoteClearMode clear_mode, uint32_t now_ms);
    /** @brief Start async RemoteStop. */
    Error beginRemoteStop(uint32_t now_ms);
    /** @brief Start async RemotePause. */
    Error beginRemotePause(RemoteMode mode, uint32_t now_ms);
    /** @brief Start async RemoteLatchClear. */
    Error beginRemoteLatchClear(uint32_t now_ms);
    /** @brief Start async RemoteReset; successful transmission closes the transport. */
    Error beginRemoteReset(uint32_t now_ms);
    /**
     * @brief Start async SelfTestLoopback.
     * The request payload is snapshotted before this method returns. Completion
     * requires an exact response length, declared length, and payload echo.
     */
    Error beginSelfTestLoopback(
        const uint8_t* data,
        size_t data_length,
        uint8_t* out,
        size_t out_capacity,
        size_t* out_length,
        uint32_t now_ms
    );
    /** @brief Start async ClearError. */
    Error beginClearError(uint32_t now_ms);
    /** @brief Start async RemotePasswordUnlock. */
    Error beginRemotePasswordUnlock(const char* password, uint32_t now_ms);
    /** @brief Start async RemotePasswordLock. */
    Error beginRemotePasswordLock(const char* password, uint32_t now_ms);

    // --- Long timer / long retentive timer helpers (iQ-R, command 0x0401) ---

    /**
     * @brief Read one or more long timers (LTN device, 4 words per entry).
     * @param head_no Starting LTN device number (e.g. 0 for LTN0).
     * @param points Number of timers to read.
     * @param out Output buffer for decoded results.
     * @param capacity Capacity of out buffer (in elements).
     */
    Error readLongTimer(int head_no, int points, LongTimerResult* out, size_t capacity);
    /** @brief Start async readLongTimer. */
    Error beginReadLongTimer(int head_no, int points, LongTimerResult* out, size_t capacity, uint32_t now_ms);

    /** @brief Read one or more long retentive timers (LSTN device, 4 words per entry). */
    Error readLongRetentiveTimer(int head_no, int points, LongTimerResult* out, size_t capacity);
    /** @brief Start async readLongRetentiveTimer. */
    Error beginReadLongRetentiveTimer(int head_no, int points, LongTimerResult* out, size_t capacity, uint32_t now_ms);

    /** @brief Read coil states (LTC) for long timers at headNo..headNo+points-1. */
    Error readLtcStates(int head_no, int points, bool* out, size_t capacity);
    /** @brief Read contact states (LTS) for long timers. */
    Error readLtsStates(int head_no, int points, bool* out, size_t capacity);
    /** @brief Read coil states (LSTC) for long retentive timers. */
    Error readLstcStates(int head_no, int points, bool* out, size_t capacity);
    /** @brief Read contact states (LSTS) for long retentive timers. */
    Error readLstsStates(int head_no, int points, bool* out, size_t capacity);

    // --- Label Read / Write (commands 0x041A / 0x141A / 0x041C / 0x141B) ---

    /**
     * @brief Read array labels from the PLC (command 0x041A).
     * @param points Array of read point descriptors.
     * @param point_count Number of points.
     * @param out Output buffer for results. result.data pointers are valid until the next operation.
     * @param out_capacity Capacity of out buffer (in elements).
     * @param out_count Receives the number of results written.
     * @param abbrevs Optional abbreviation label names (may be nullptr).
     * @param abbrev_count Number of abbreviation labels.
     *
     * Response count, unit, logical length, payload bounds, and trailing data
     * are validated before success is returned.
     */
    Error readArrayLabels(
        const LabelArrayReadPoint* points, size_t point_count,
        LabelArrayReadResult* out, size_t out_capacity, size_t* out_count,
        const LabelName* abbrevs = nullptr, size_t abbrev_count = 0
    );
    /** @brief Start async readArrayLabels. */
    Error beginReadArrayLabels(
        const LabelArrayReadPoint* points, size_t point_count,
        LabelArrayReadResult* out, size_t out_capacity, size_t* out_count,
        const LabelName* abbrevs, size_t abbrev_count,
        uint32_t now_ms
    );

    /**
     * @brief Write array labels to the PLC (command 0x141A).
     * @details Requires the exact padded two-byte wire length for every point.
     */
    Error writeArrayLabels(
        const LabelArrayWritePoint* points, size_t point_count,
        const LabelName* abbrevs = nullptr, size_t abbrev_count = 0
    );
    /** @brief Start async writeArrayLabels. */
    Error beginWriteArrayLabels(
        const LabelArrayWritePoint* points, size_t point_count,
        const LabelName* abbrevs, size_t abbrev_count,
        uint32_t now_ms
    );

    /**
     * @brief Read random labels from the PLC (command 0x041C).
     * @param labels Array of label names.
     * @param label_count Number of labels.
     * @param out Output buffer for results.
     * @param out_capacity Capacity of out buffer.
     * @param out_count Receives the number of results written.
     * @param maximum_response_data_bytes Maximum encoded label-result data accepted for this request,
     *        including the result-count field and each result's length/type fields and value bytes.
     *        The client uses this bound to prove receive-buffer capacity before transmission.
     * @param abbrevs Optional abbreviation labels.
     * @param abbrev_count Number of abbreviation labels.
     */
    Error readRandomLabels(
        const LabelName* labels, size_t label_count,
        LabelRandomReadResult* out, size_t out_capacity, size_t* out_count,
        size_t maximum_response_data_bytes,
        const LabelName* abbrevs = nullptr, size_t abbrev_count = 0
    );
    /** @brief Start async readRandomLabels. */
    Error beginReadRandomLabels(
        const LabelName* labels, size_t label_count,
        LabelRandomReadResult* out, size_t out_capacity, size_t* out_count,
        size_t maximum_response_data_bytes,
        const LabelName* abbrevs, size_t abbrev_count,
        uint32_t now_ms
    );

    /**
     * @brief Write random labels to the PLC (command 0x141B).
     * @details Every write buffer must have a positive, even byte length.
     */
    Error writeRandomLabels(
        const LabelRandomWritePoint* points, size_t point_count,
        const LabelName* abbrevs = nullptr, size_t abbrev_count = 0
    );
    /** @brief Start async writeRandomLabels. */
    Error beginWriteRandomLabels(
        const LabelRandomWritePoint* points, size_t point_count,
        const LabelName* abbrevs, size_t abbrev_count,
        uint32_t now_ms
    );

  private:
    friend struct detail::SlmpClientAccess;

    Error validateWordReadWriteAdmission(const DeviceAddress& device);
    Error validateExtendedWordReadWriteAdmission(const ExtendedDeviceSpec& device);
    Error beginReadWordsModuleBufInternal(
        uint16_t slot, bool use_hg, uint32_t dev_no, uint16_t points,
        uint16_t* out, size_t capacity, uint32_t now_ms);
    Error beginWriteWordsModuleBufInternal(
        uint16_t slot, bool use_hg, uint32_t dev_no,
        const uint16_t* values, size_t count, uint32_t now_ms);
    Error beginReadWordsLinkDirectInternal(
        uint8_t j_net, DeviceCode code, uint32_t dev_no, uint16_t points,
        uint16_t* out, size_t capacity, uint32_t now_ms);
    Error beginWriteWordsLinkDirectInternal(
        uint8_t j_net, DeviceCode code, uint32_t dev_no,
        const uint16_t* values, size_t count, uint32_t now_ms);
    Error beginReadBitsLinkDirectInternal(
        uint8_t j_net, DeviceCode code, uint32_t dev_no, uint16_t points,
        bool* out, size_t capacity, uint32_t now_ms);
    Error beginWriteBitsLinkDirectInternal(
        uint8_t j_net, DeviceCode code, uint32_t dev_no,
        const bool* values, size_t count, uint32_t now_ms);
    Error beginCompoundDeadline(uint32_t now_ms);
    Error beginCompoundDeadlineNow();
    void endCompoundDeadline();
    Error readRandomPrepared(
        const uint8_t* payload,
        size_t payload_length,
        uint16_t* word_values,
        size_t word_count,
        uint32_t* dword_values,
        size_t dword_count
    );

    enum class State : uint8_t {
        Idle,
        Sending,
        ReceivingPrefix,
        ReceivingBody,
        DiscardingBody,
    };

    struct AsyncContext {
        enum class Type : uint8_t {
            None, ReadTypeName, ReadWords, WriteWords, ReadBits, WriteBits,
            ReadDWords, WriteDWords, ReadFloat32s, WriteFloat32s, ReadRandom,
            WriteRandomWords, WriteRandomBits, ReadBlock, WriteBlock,
            RemoteRun, RemoteStop, RemotePause, RemoteLatchClear, RemoteReset,
            SelfTest, ClearError, PasswordUnlock, PasswordLock,
            // Extended operations
            ReadLongTimer,          ///< Reads LTN/LSTN words and decodes to LongTimerResult[]
            ReadLongTimerStates,    ///< Reads LTN/LSTN words and projects contact/coil states.
            ReadModuleBufWords,     ///< Extended device read (module buffer), word subcommand (0x0080/0x0082)
            WriteModuleBufWords,    ///< Extended device write (module buffer), word subcommand (0x0080/0x0082)
            ReadLinkDirectWords,    ///< Link direct read, sub 0x0080
            WriteWordsLinkDirect,   ///< Link direct write words, sub 0x0080
            ReadLinkDirectBits,     ///< Link direct read bits, sub 0x0081
            WriteBitsLinkDirect,    ///< Link direct write bits, sub 0x0081
            ReadArrayLabels,           ///< Label array read (0x041A)
            WriteArrayLabels,          ///< Label array write (0x141A)
            ReadRandomLabels,          ///< Label random read (0x041C)
            WriteRandomLabels,         ///< Label random write (0x141B)
            ReadRandomExt,             ///< Extended random read (0x0403 sub 0x0080/0x0082)
            WriteRandomWordsExt,       ///< Extended random write words (0x1402 sub 0x0080/0x0082)
            WriteRandomBitsExt,        ///< Extended random write bits (0x1402 sub 0x0081/0x0083)
            RegisterMonitorDevices,    ///< Register monitor devices (0x0801 sub 0x0000/0x0002)
            RegisterMonitorDevicesExt, ///< Register monitor devices ext (0x0801 sub 0x0080/0x0082)
            RunMonitorCycle,           ///< Run monitor cycle (0x0802)
        };

        Type type = Type::None;
        union {
            struct { void* values; uint16_t points; } common;
            struct { TypeNameInfo* out; } readTypeName;
            struct { uint16_t* word_values; uint16_t word_count; uint32_t* dword_values; uint16_t dword_count; } readRandom;
            struct { uint16_t* word_values; size_t total_word_points; uint16_t* bit_values; size_t total_bit_points; } readBlock;
            struct {
                uint8_t* out;
                size_t out_capacity;
                size_t* out_length;
            } selfTest;
            struct {
                const DeviceBlockWrite* word_blocks;
                size_t word_block_count;
                const DeviceBlockWrite* bit_blocks;
                size_t bit_block_count;
            } writeBlock;
            struct { LongTimerResult* out; uint16_t points; } readLongTimer;
            struct { bool* out; uint16_t points; bool contacts; } readLongTimerStates;
            struct {
                size_t requested_count;
                LabelArrayReadResult* out;
                size_t capacity;
                size_t* out_count;
            } readArrayLabels;
            struct {
                size_t requested_count;
                LabelRandomReadResult* out;
                size_t capacity;
                size_t* out_count;
            } readRandomLabels;
        } data;
    };

    // Precondition: validateAsyncCapacity() succeeded before the payload was written.
    Error startAsync(
        AsyncContext::Type type,
        size_t payload_length,
        uint32_t now_ms,
        size_t maximum_success_response_data_length = 0U,
        bool no_response = false,
        bool extended_ql_layout = false
    );
    Error validateAsyncCapacity(
        size_t payload_length,
        size_t maximum_success_response_data_length,
        bool no_response = false
    );
    void completeAsync();
    bool responseIdentityMatchesRequest() const;
    bool errorInformationMatchesRequest(const uint8_t* response_data, size_t response_length) const;
    bool activeOperationChangesState() const;
    bool activeFailureCanBeOutcomeUnknown(Error error) const;
    Error ensureBeginIdle() const;
    void refreshRequestPayloadView();
    Error waitForCompletion();
    Error readLongTimerStates(
        int head_no,
        int points,
        bool* out,
        size_t capacity,
        bool retentive,
        bool contacts
    );
    void resetAsyncState();

    Error request(
        uint16_t command,
        uint16_t subcommand,
        const uint8_t* payload,
        size_t payload_length,
        const uint8_t*& response_data,
        size_t& response_length
    );

    void setError(Error error, uint16_t end_code = 0);
    void setPlcError(uint16_t end_code, const uint8_t* response_data, size_t response_length);
    void setProfileFeatureError(ProfileFeatureKey feature_key, const char* state, const char* evidence);
    Error ensureProfileFeatureAllowed(ProfileFeatureKey feature_key);
    Error ensureExtProfileFeatureAllowed(const ExtendedDeviceSpec& spec);

    ITransport& transport_;
    // Caller-owned complete request frame and the final in-frame payload view.
    // Builders write through tx_buffer_ directly at the selected frame header offset.
    uint8_t* tx_frame_buffer_;
    size_t tx_frame_capacity_;
    uint8_t* tx_buffer_;
    size_t tx_capacity_;
    uint8_t* rx_buffer_;
    size_t rx_capacity_;
    const TargetAddress target_;
    PlcProfile plc_profile_;
    FrameType frame_type_;
    CompatibilityMode compatibility_mode_;
    bool block_access_enabled_;
    bool strict_profile_;
    uint16_t monitoring_timer_;
    uint32_t timeout_ms_;
    uint16_t serial_;
    Error last_error_;
    Error last_outcome_unknown_reason_;
    uint16_t last_end_code_;
    SlmpErrorInfo last_error_info_;
    ProfileFeatureErrorInfo last_profile_feature_error_info_;
    size_t last_request_length_;
    size_t last_response_length_;
    size_t current_response_length_;
    bool current_response_matches_request_;
    uint64_t request_count_;
    uint64_t tx_bytes_;
    uint64_t rx_bytes_;

    State state_;
    size_t bytes_transferred_;
    uint32_t request_started_ms_;
    uint32_t active_timeout_ms_;
    bool request_deadline_started_;
    bool request_may_have_been_sent_;
    bool compound_deadline_active_;
    uint32_t compound_started_ms_;
    uint32_t compound_timeout_ms_;
    size_t maximum_success_response_data_length_;
    AsyncContext async_ctx_;
};

/**
 * @defgroup SLMP_Utils Utilities
 * @brief Helper functions for protocol management and debugging.
 * @{
 */

/** @brief Get descriptive string for @ref Error code. */
const char* errorString(Error error);
/**
 * @brief Get a compact code-derived label for an SLMP end code (PLC error code).
 *
 * Implemented in optional slmp_error_codes.cpp. Include/link that file only
 * when end-code labels or category helpers are needed.
 * The returned pointer refers to an internal rotating buffer. Copy the string
 * or use formatEndCodeString() when the value must be retained long-term.
 */
const char* endCodeString(uint16_t end_code);
/**
 * @brief Format a compact code-derived SLMP end-code label into caller-owned storage.
 *
 * The buffer must have room for at least 19 bytes including the null terminator.
 */
char* formatEndCodeString(uint16_t end_code, char* buffer, size_t buffer_size);
/** @brief Return true when an SLMP end code is related to remote password protection. */
bool isRemotePasswordEndCode(uint16_t end_code);
/** @brief Helper to format bytes as a hex string (e.g. "01 02 AB"). Used for logging. */
size_t formatHexBytes(const uint8_t* data, size_t length, char* out, size_t out_capacity);

/** @} */ // end of SLMP_Utils

}  // namespace slmp

#endif
