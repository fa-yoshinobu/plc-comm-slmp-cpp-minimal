#include "slmp_high_level.h"

#if SLMP_MINIMAL_ENABLE_HIGH_LEVEL

#include <algorithm>
#include <ctype.h>
#include <string.h>

#include <string>
#include <memory>
#include <unordered_map>
#include <utility>

namespace slmp {

namespace detail {

struct SlmpClientAccess {
    static Error validateWordReadWriteAdmission(
        SlmpClient& client, const DeviceAddress& device) {
        return client.validateWordReadWriteAdmission(device);
    }

    static Error validateModuleBufWordReadWriteAdmission(
        SlmpClient& client, uint16_t slot, bool use_hg, uint32_t dev_no) {
        return client.validateModuleBufWordReadWriteAdmission(slot, use_hg, dev_no);
    }

    static Error validateLinkDirectWordReadWriteAdmission(
        SlmpClient& client, uint8_t j_net, DeviceCode code, uint32_t dev_no) {
        return client.validateLinkDirectWordReadWriteAdmission(j_net, code, dev_no);
    }

    static Error beginCompoundDeadline(SlmpClient& client, uint32_t now_ms) {
        return client.beginCompoundDeadline(now_ms);
    }

    static Error beginCompoundDeadlineNow(SlmpClient& client) {
        return client.beginCompoundDeadlineNow();
    }

    static void endCompoundDeadline(SlmpClient& client) {
        client.endCompoundDeadline();
    }

    static Error readRandomPrepared(
        SlmpClient& client,
        const uint8_t* payload,
        size_t payload_length,
        uint16_t* word_values,
        size_t word_count,
        uint32_t* dword_values,
        size_t dword_count) {
        return client.readRandomPrepared(
            payload,
            payload_length,
            word_values,
            word_count,
            dword_values,
            dword_count);
    }
};

}  // namespace detail

namespace highlevel {

namespace {

static const uint32_t kMaxRuntimeRangeProbeCount = 1048576U;

static bool randomReadBatchLimit(
    PlcProfile profile,
    CompatibilityMode mode,
    size_t& out_limit
) {
    ProfileLimit limit;
    if (!profileLimit(profile, ProfileLimitKey::RandomReadWord, limit)) return false;
    // A manual non-canonical compatibility override still has its own wire
    // category limit. Canonical operation uses the profile value unchanged.
    const size_t compatibility_limit = mode == CompatibilityMode::iQR ? 96U : 192U;
    out_limit = limit.max_points < compatibility_limit
        ? limit.max_points
        : compatibility_limit;
    return true;
}

struct DeviceMeta {
    const char* name;
    DeviceCode code;
    uint8_t radix;
    bool batchable_word;
};

static PlcProfileDefaults plcProfileDefaultsImpl(PlcProfile family) {
    switch (family) {
        case PlcProfile::Unspecified:
            return {FrameType::Frame3E, CompatibilityMode::Legacy, PlcProfile::Unspecified, PlcProfile::Unspecified};
        case PlcProfile::IqF:
            return {FrameType::Frame3E, CompatibilityMode::Legacy, PlcProfile::IqF, PlcProfile::IqF};
        case PlcProfile::IqR:
            return {FrameType::Frame4E, CompatibilityMode::iQR, PlcProfile::IqR, PlcProfile::IqR};
        case PlcProfile::IqRRj71En71:
            return {FrameType::Frame4E, CompatibilityMode::iQR, PlcProfile::IqR, PlcProfile::IqRRj71En71};
        case PlcProfile::IqL:
            return {FrameType::Frame4E, CompatibilityMode::iQR, PlcProfile::IqL, PlcProfile::IqL};
        case PlcProfile::MxF:
            return {FrameType::Frame4E, CompatibilityMode::iQR, PlcProfile::MxF, PlcProfile::MxF};
        case PlcProfile::MxR:
            return {FrameType::Frame4E, CompatibilityMode::iQR, PlcProfile::MxR, PlcProfile::MxR};
        case PlcProfile::MxRRj71En71:
            return {FrameType::Frame4E, CompatibilityMode::iQR, PlcProfile::MxR, PlcProfile::MxRRj71En71};
        case PlcProfile::QCpu:
            return {FrameType::Frame3E, CompatibilityMode::Legacy, PlcProfile::QCpu, PlcProfile::QCpu};
        case PlcProfile::QCpuQj71E71100:
            return {FrameType::Frame4E, CompatibilityMode::Legacy, PlcProfile::QCpu, PlcProfile::QCpuQj71E71100};
        case PlcProfile::LCpu:
            return {FrameType::Frame3E, CompatibilityMode::Legacy, PlcProfile::LCpu, PlcProfile::LCpu};
        case PlcProfile::LCpuLj71E71100:
            return {FrameType::Frame4E, CompatibilityMode::Legacy, PlcProfile::LCpu, PlcProfile::LCpuLj71E71100};
        case PlcProfile::QnU:
            return {FrameType::Frame3E, CompatibilityMode::Legacy, PlcProfile::QnU, PlcProfile::QnU};
        case PlcProfile::QnUQj71E71100:
            return {FrameType::Frame4E, CompatibilityMode::Legacy, PlcProfile::QnU, PlcProfile::QnUQj71E71100};
        case PlcProfile::QnUDV:
            return {FrameType::Frame3E, CompatibilityMode::Legacy, PlcProfile::QnUDV, PlcProfile::QnUDV};
        case PlcProfile::QnUDVQj71E71100:
            return {FrameType::Frame4E, CompatibilityMode::Legacy, PlcProfile::QnUDV, PlcProfile::QnUDVQj71E71100};
    }
    return {FrameType::Frame3E, CompatibilityMode::Legacy, PlcProfile::Unspecified, PlcProfile::Unspecified};
}

static bool isSpecifiedPlcProfile(PlcProfile family) {
    switch (family) {
        case PlcProfile::IqF:
        case PlcProfile::IqR:
        case PlcProfile::IqRRj71En71:
        case PlcProfile::IqL:
        case PlcProfile::MxF:
        case PlcProfile::MxR:
        case PlcProfile::MxRRj71En71:
        case PlcProfile::QCpu:
        case PlcProfile::QCpuQj71E71100:
        case PlcProfile::LCpu:
        case PlcProfile::LCpuLj71E71100:
        case PlcProfile::QnU:
        case PlcProfile::QnUQj71E71100:
        case PlcProfile::QnUDV:
        case PlcProfile::QnUDVQj71E71100:
            return true;
        case PlcProfile::Unspecified:
            return false;
    }
    return false;
}

static Error clientPlcProfile(const SlmpClient& client, PlcProfile& family) {
    family = client.plcProfile();
    return isSpecifiedPlcProfile(family) ? Error::Ok : Error::InvalidArgument;
}

static bool requiresExplicitPlcProfile(const DeviceMeta& meta) {
    return meta.code == DeviceCode::X || meta.code == DeviceCode::Y;
}

static uint8_t effectiveDeviceRadix(const DeviceMeta& meta, const PlcProfile* family) {
    if (family != nullptr && plcProfileDefaultsImpl(*family).address_profile == PlcProfile::IqF && requiresExplicitPlcProfile(meta))
        return 8U;
    return meta.radix;
}

static bool isDeviceUnsupportedForPlcProfile(DeviceCode code, PlcProfile family) {
    switch (plcProfileDefaultsImpl(family).address_profile) {
        case PlcProfile::IqF:
            switch (code) {
                case DeviceCode::DX:
                case DeviceCode::DY:
                case DeviceCode::V:
                case DeviceCode::LTS:
                case DeviceCode::LTC:
                case DeviceCode::LTN:
                case DeviceCode::LSTS:
                case DeviceCode::LSTC:
                case DeviceCode::LSTN:
                case DeviceCode::ZR:
                case DeviceCode::RD:
                    return true;
                default:
                    return false;
            }
        case PlcProfile::QCpu:
        case PlcProfile::LCpu:
        case PlcProfile::QnU:
        case PlcProfile::QnUDV:
            switch (code) {
                case DeviceCode::LTS:
                case DeviceCode::LTC:
                case DeviceCode::LTN:
                case DeviceCode::LSTS:
                case DeviceCode::LSTC:
                case DeviceCode::LSTN:
                case DeviceCode::LCS:
                case DeviceCode::LCC:
                case DeviceCode::LCN:
                case DeviceCode::LZ:
                case DeviceCode::RD:
                    return true;
                default:
                    return false;
            }
        default:
            return false;
    }
}

static bool isDeviceSupportedForPlcProfile(const DeviceMeta& meta, const PlcProfile* family) {
    if (family != nullptr && isDeviceUnsupportedForPlcProfile(meta.code, *family)) {
        return false;
    }
    return true;
}

enum class LongReadRole : uint8_t {
    Current,
    Contact,
    Coil,
};

struct LongReadAccess {
    DeviceCode base_code;
    LongReadRole role;
};

static const DeviceMeta kDeviceMetas[] = {
    {"LSTS", DeviceCode::LSTS, 10U, false},
    {"LSTC", DeviceCode::LSTC, 10U, false},
    {"LSTN", DeviceCode::LSTN, 10U, true},
    {"LTS", DeviceCode::LTS, 10U, false},
    {"LTC", DeviceCode::LTC, 10U, false},
    {"LTN", DeviceCode::LTN, 10U, true},
    {"LCS", DeviceCode::LCS, 10U, false},
    {"LCC", DeviceCode::LCC, 10U, false},
    {"LCN", DeviceCode::LCN, 10U, true},
    {"STS", DeviceCode::STS, 10U, false},
    {"STC", DeviceCode::STC, 10U, false},
    {"STN", DeviceCode::STN, 10U, true},
    {"SM", DeviceCode::SM, 10U, false},
    {"SD", DeviceCode::SD, 10U, true},
    {"DX", DeviceCode::DX, 16U, false},
    {"DY", DeviceCode::DY, 16U, false},
    {"TS", DeviceCode::TS, 10U, false},
    {"TC", DeviceCode::TC, 10U, false},
    {"TN", DeviceCode::TN, 10U, true},
    {"CS", DeviceCode::CS, 10U, false},
    {"CC", DeviceCode::CC, 10U, false},
    {"CN", DeviceCode::CN, 10U, true},
    {"SB", DeviceCode::SB, 16U, false},
    {"SW", DeviceCode::SW, 16U, true},
    {"ZR", DeviceCode::ZR, 10U, true},
    {"RD", DeviceCode::RD, 10U, true},
    {"HG", DeviceCode::HG, 10U, false},
    {"LZ", DeviceCode::LZ, 10U, true},
    {"X", DeviceCode::X, 16U, false},
    {"Y", DeviceCode::Y, 16U, false},
    {"M", DeviceCode::M, 10U, false},
    {"L", DeviceCode::L, 10U, false},
    {"F", DeviceCode::F, 10U, false},
    {"V", DeviceCode::V, 10U, false},
    {"B", DeviceCode::B, 16U, false},
    {"S", DeviceCode::S, 10U, false},
    {"D", DeviceCode::D, 10U, true},
    {"W", DeviceCode::W, 16U, true},
    {"Z", DeviceCode::Z, 10U, true},
    {"R", DeviceCode::R, 10U, true},
    {"G", DeviceCode::G, 10U, false},
};

static bool isSpaceChar(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

static std::string trimAscii(const char* text) {
    if (text == nullptr) return std::string();
    const char* start = text;
    while (*start != '\0' && isSpaceChar(*start)) ++start;
    const char* end = start + strlen(start);
    while (end > start && isSpaceChar(*(end - 1))) --end;
    return std::string(start, static_cast<size_t>(end - start));
}

static std::string upperAscii(std::string text) {
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(text[i]);
        text[i] = static_cast<char>(toupper(ch));
    }
    return text;
}

static uint64_t deviceKey(const DeviceAddress& device) {
    return (static_cast<uint64_t>(device.profile()) << 56) |
           (static_cast<uint64_t>(static_cast<uint16_t>(device.code())) << 32) |
           static_cast<uint64_t>(device.number());
}

static bool isPlainBitWordBatchable(DeviceCode code) {
    return code == DeviceCode::SM ||
           code == DeviceCode::X ||
           code == DeviceCode::Y ||
           code == DeviceCode::M ||
           code == DeviceCode::L ||
           code == DeviceCode::F ||
           code == DeviceCode::V ||
           code == DeviceCode::B ||
           code == DeviceCode::SB;
}

static bool plainBitWordRead(DeviceAddress device, DeviceAddress& word_device, int& bit_index) {
    if (!isPlainBitWordBatchable(device.code())) return false;
    bit_index = static_cast<int>(device.number() % 16U);
    word_device = DeviceAddress{
        device.profile(),
        device.code(),
        device.number() - static_cast<uint32_t>(bit_index),
    };
    return true;
}

static bool parseUnsignedNumber(const std::string& text, uint8_t radix, uint32_t& out) {
    if (text.empty()) return false;
    uint32_t value = 0U;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(text[i]);
        uint8_t digit = 0xFFU;
        if (ch >= '0' && ch <= '9') digit = static_cast<uint8_t>(ch - '0');
        else if (ch >= 'A' && ch <= 'F') digit = static_cast<uint8_t>(10U + (ch - 'A'));
        else if (ch >= 'a' && ch <= 'f') digit = static_cast<uint8_t>(10U + (ch - 'a'));
        if (digit == 0xFFU || digit >= radix) return false;
        if (value > (0xFFFFFFFFUL - digit) / radix) return false;
        value = static_cast<uint32_t>(value * radix + digit);
    }
    out = value;
    return true;
}

static const DeviceMeta* findDeviceMeta(const std::string& upper_text, std::string& number_part) {
    for (size_t i = 0; i < sizeof(kDeviceMetas) / sizeof(kDeviceMetas[0]); ++i) {
        const DeviceMeta& meta = kDeviceMetas[i];
        const size_t code_len = strlen(meta.name);
        if (upper_text.size() <= code_len) continue;
        if (upper_text.compare(0, code_len, meta.name) == 0) {
            number_part = upper_text.substr(code_len);
            return &meta;
        }
    }
    return nullptr;
}

static const DeviceMeta* findDeviceMetaByCode(DeviceCode code) {
    for (size_t i = 0; i < sizeof(kDeviceMetas) / sizeof(kDeviceMetas[0]); ++i) {
        if (kDeviceMetas[i].code == code) return &kDeviceMetas[i];
    }
    return nullptr;
}

static Error parseDeviceOnly(const char* text, DeviceAddress& out, const DeviceMeta** out_meta = nullptr, const PlcProfile* family = nullptr) {
    if (family == nullptr || !isSpecifiedPlcProfile(*family)) return Error::InvalidArgument;
    const std::string trimmed = trimAscii(text);
    if (trimmed.empty()) return Error::InvalidArgument;
    const std::string upper = upperAscii(trimmed);

    std::string number_part;
    const DeviceMeta* meta = findDeviceMeta(upper, number_part);
    if (meta == nullptr) return Error::UnsupportedDevice;
    if (!isDeviceSupportedForPlcProfile(*meta, family)) return Error::UnsupportedDevice;

    uint32_t number = 0U;
    if (!parseUnsignedNumber(number_part, effectiveDeviceRadix(*meta, family), number)) return Error::InvalidArgument;

    out = DeviceAddress{*family, meta->code, number};
    if (out_meta != nullptr) *out_meta = meta;
    return Error::Ok;
}

static bool valueTypeUsesDword(ValueType type) {
    return type == ValueType::U32 || type == ValueType::S32 || type == ValueType::Float32;
}

enum class WriteRoute : uint8_t {
    Word,
    Dword,
    Bit,
    RandomDword,
    RandomBit,
};

static bool getLongReadAccess(DeviceCode code, LongReadAccess& out) {
    switch (code) {
        case DeviceCode::LTN:
            out = {DeviceCode::LTN, LongReadRole::Current};
            return true;
        case DeviceCode::LTS:
            out = {DeviceCode::LTN, LongReadRole::Contact};
            return true;
        case DeviceCode::LTC:
            out = {DeviceCode::LTN, LongReadRole::Coil};
            return true;
        case DeviceCode::LSTN:
            out = {DeviceCode::LSTN, LongReadRole::Current};
            return true;
        case DeviceCode::LSTS:
            out = {DeviceCode::LSTN, LongReadRole::Contact};
            return true;
        case DeviceCode::LSTC:
            out = {DeviceCode::LSTN, LongReadRole::Coil};
            return true;
        case DeviceCode::LCN:
            out = {DeviceCode::LCN, LongReadRole::Current};
            return true;
        case DeviceCode::LCS:
            out = {DeviceCode::LCS, LongReadRole::Contact};
            return true;
        case DeviceCode::LCC:
            out = {DeviceCode::LCC, LongReadRole::Coil};
            return true;
        default:
            return false;
    }
}

static bool validateLongReadType(DeviceCode code, ValueType type) {
    LongReadAccess long_read{};
    if (!getLongReadAccess(code, long_read)) {
        return true;
    }
    if (long_read.role == LongReadRole::Current) {
        return type == ValueType::U32 || type == ValueType::S32;
    }
    return type == ValueType::Bit;
}

static bool isLongCounterStateDevice(DeviceCode code) {
    return code == DeviceCode::LCS || code == DeviceCode::LCC;
}

static bool isRandomDwordScalarDevice(DeviceCode code) {
    return code == DeviceCode::LCN || code == DeviceCode::LZ;
}

static Error readRandomDwordScalar(SlmpClient& client, const DeviceAddress& device, uint32_t& out) {
    return client.readRandom(nullptr, 0, nullptr, 0, &device, 1, &out, 1);
}

static WriteRoute resolveWriteRoute(const AddressSpec& spec) {
    if (spec.type == ValueType::Bit) {
        switch (spec.device.code()) {
            case DeviceCode::LTS:
            case DeviceCode::LTC:
            case DeviceCode::LSTS:
            case DeviceCode::LSTC:
            case DeviceCode::LCS:
            case DeviceCode::LCC:
                return WriteRoute::RandomBit;
            default:
                return WriteRoute::Bit;
        }
    }

    if (valueTypeUsesDword(spec.type)) {
        switch (spec.device.code()) {
            case DeviceCode::LTN:
            case DeviceCode::LSTN:
            case DeviceCode::LCN:
            case DeviceCode::LZ:
                return WriteRoute::RandomDword;
            default:
                return WriteRoute::Dword;
        }
    }

    return WriteRoute::Word;
}

static bool normalizeRequestedType(const DeviceMeta& meta, ValueType& type) {
    if (isBitDeviceCode(meta.code)) {
        return type == ValueType::Bit;
    }
    if (type == ValueType::Bit) {
        return false;
    }
    return true;
}

static bool parseTypeText(const std::string& text, ValueType& out) {
    const std::string upper = upperAscii(text);
    if (upper == "BIT") {
        out = ValueType::Bit;
        return true;
    }
    if (upper == "U") {
        out = ValueType::U16;
        return true;
    }
    if (upper == "S") {
        out = ValueType::S16;
        return true;
    }
    if (upper == "D") {
        out = ValueType::U32;
        return true;
    }
    if (upper == "L") {
        out = ValueType::S32;
        return true;
    }
    if (upper == "F") {
        out = ValueType::Float32;
        return true;
    }
    return false;
}

static const char* valueTypeSuffix(ValueType type) {
    switch (type) {
        case ValueType::Bit:
            return "BIT";
        case ValueType::U16:
            return "U";
        case ValueType::S16:
            return "S";
        case ValueType::U32:
            return "D";
        case ValueType::S32:
            return "L";
        case ValueType::Float32:
            return "F";
        default:
            return nullptr;
    }
}

static void appendUnsignedText(std::string& out, uint32_t value, uint8_t radix) {
    char scratch[16] = {};
    size_t length = 0U;
    do {
        const uint32_t digit = value % radix;
        scratch[length++] = "0123456789ABCDEF"[digit];
        value /= radix;
    } while (value != 0U);
    while (length > 0U) {
        out.push_back(scratch[--length]);
    }
}

static Error copyTextToBuffer(const std::string& text, char* out, size_t out_size) {
    if (out == nullptr || out_size == 0U) return Error::InvalidArgument;
    if (text.size() + 1U > out_size) return Error::BufferTooSmall;
    memcpy(out, text.c_str(), text.size() + 1U);
    return Error::Ok;
}

static Value decodeWordValue(uint16_t raw, ValueType type) {
    switch (type) {
        case ValueType::Bit:
            return Value::bitValue(raw != 0U);
        case ValueType::S16:
            return Value::s16Value(static_cast<int16_t>(raw));
        case ValueType::U16:
        default:
            return Value::u16Value(raw);
    }
}

static Value decodeDwordValue(uint32_t raw, ValueType type) {
    switch (type) {
        case ValueType::Float32: {
            float f = 0.0f;
            memcpy(&f, &raw, sizeof(f));
            return Value::float32Value(f);
        }
        case ValueType::S32:
            return Value::s32Value(static_cast<int32_t>(raw));
        case ValueType::U32:
        default:
            return Value::u32Value(raw);
    }
}

static Value decodeLongReadValue(const LongTimerResult& raw, const LongReadAccess& access, ValueType type) {
    switch (access.role) {
        case LongReadRole::Current:
            return decodeDwordValue(raw.current_value, type);
        case LongReadRole::Contact:
            return Value::bitValue(raw.contact);
        case LongReadRole::Coil:
        default:
            return Value::bitValue(raw.coil);
    }
}

static Error readLongLikePoint(
    SlmpClient& client,
    const LongReadAccess& access,
    uint32_t number,
    LongTimerResult& out
) {
    if (access.base_code == DeviceCode::LTN) {
        return client.readLongTimer(static_cast<int>(number), 1, &out, 1);
    }
    if (access.base_code == DeviceCode::LSTN) {
        return client.readLongRetentiveTimer(static_cast<int>(number), 1, &out, 1);
    }

    // LCN current values use random dword read. LCS/LCC state reads use direct bit read.
    // Do not fall back to a 4-word LCN block route here.
    (void)number;
    return Error::UnsupportedDevice;
}

static uint16_t encodeWordValue(const Value& value) {
    if (value.type == ValueType::S16) return static_cast<uint16_t>(value.s16);
    return value.u16;
}

static uint32_t encodeDwordValue(const Value& value) {
    switch (value.type) {
        case ValueType::Float32: {
            uint32_t raw = 0UL;
            memcpy(&raw, &value.f32, sizeof(raw));
            return raw;
        }
        case ValueType::S32:
            return static_cast<uint32_t>(value.s32);
        case ValueType::U32:
        default:
            return value.u32;
    }
}

static bool containsDevice(const std::vector<DeviceAddress>& devices, const DeviceAddress& target) {
    const uint64_t key = deviceKey(target);
    for (size_t i = 0; i < devices.size(); ++i) {
        if (deviceKey(devices[i]) == key) return true;
    }
    return false;
}

static Error readRandomMaps(
    SlmpClient& client,
    const std::vector<DeviceAddress>& word_devices,
    const std::vector<DeviceAddress>& dword_devices,
    std::unordered_map<uint64_t, uint16_t>& word_values,
    std::unordered_map<uint64_t, uint32_t>& dword_values
) {
    size_t batch_limit = 0U;
    if (!randomReadBatchLimit(client.plcProfile(), client.compatibilityMode(), batch_limit)) {
        return Error::InvalidArgument;
    }
    if (word_devices.size() + dword_devices.size() == 0U ||
        word_devices.size() + dword_devices.size() > batch_limit) return Error::InvalidArgument;

    std::vector<uint16_t> words(word_devices.size());
    std::vector<uint32_t> dwords(dword_devices.size());
    const Error err = client.readRandom(
        word_devices.empty() ? nullptr : word_devices.data(),
        word_devices.size(),
        words.empty() ? nullptr : words.data(),
        words.size(),
        dword_devices.empty() ? nullptr : dword_devices.data(),
        dword_devices.size(),
        dwords.empty() ? nullptr : dwords.data(),
        dwords.size()
    );
    if (err != Error::Ok) return err;

    for (size_t i = 0; i < word_devices.size(); ++i)
        word_values[deviceKey(word_devices[i])] = words[i];
    for (size_t i = 0; i < dword_devices.size(); ++i)
        dword_values[deviceKey(dword_devices[i])] = dwords[i];
    return Error::Ok;
}

template <typename T, size_t N>
constexpr size_t countOf(const T (&)[N]) { return N; }

struct DeviceRangeItemDevice {
    const char* name;
    bool is_bit_device;
};

struct DeviceRangeRowSpec {
    const char* item;
    DeviceRangeCategory category;
    const DeviceRangeItemDevice* devices;
    size_t device_count;
    DeviceRangeNotation notation;
};

enum class DeviceRangeValueKind : uint8_t {
    Unsupported,
    Undefined,
    Fixed,
    WordRegister,
    DWordRegister,
    WordRegisterClipped,
    DWordRegisterClipped,
};

struct DeviceRangeValueSpecInternal {
    DeviceRangeValueKind kind;
    uint16_t reg;
    uint32_t fixed_value;
    uint32_t clip_value;
    const char* source;
    const char* notes;
};

struct DeviceRangeRuleSpec {
    const char* item;
    DeviceRangeValueSpecInternal value;
};

struct DeviceRangeProfileSpec {
    PlcProfile plc_profile;
    uint16_t register_start;
    uint16_t register_count;
    const DeviceRangeRuleSpec* rules;
    size_t rule_count;
};

constexpr DeviceRangeValueSpecInternal rangeFixed(uint32_t value, const char* source) {
    return {DeviceRangeValueKind::Fixed, 0U, value, 0U, source, nullptr};
}

constexpr DeviceRangeValueSpecInternal rangeWord(uint16_t reg, const char* source, const char* notes = nullptr) {
    return {DeviceRangeValueKind::WordRegister, reg, 0U, 0U, source, notes};
}

constexpr DeviceRangeValueSpecInternal rangeDWord(uint16_t reg, const char* source, const char* notes = nullptr) {
    return {DeviceRangeValueKind::DWordRegister, reg, 0U, 0U, source, notes};
}

constexpr DeviceRangeValueSpecInternal rangeWordClipped(uint16_t reg, uint32_t clip, const char* source, const char* notes = nullptr) {
    return {DeviceRangeValueKind::WordRegisterClipped, reg, 0U, clip, source, notes};
}

constexpr DeviceRangeValueSpecInternal rangeDWordClipped(uint16_t reg, uint32_t clip, const char* source, const char* notes = nullptr) {
    return {DeviceRangeValueKind::DWordRegisterClipped, reg, 0U, clip, source, notes};
}

constexpr DeviceRangeValueSpecInternal rangeUnsupported(const char* notes) {
    return {DeviceRangeValueKind::Unsupported, 0U, 0U, 0U, "Unsupported", notes};
}

constexpr DeviceRangeValueSpecInternal rangeUndefined(const char* notes) {
    return {DeviceRangeValueKind::Undefined, 0U, 0U, 0U, "Undefined", notes};
}

const DeviceRangeItemDevice kXDevice[] = {{"X", true}};
const DeviceRangeItemDevice kYDevice[] = {{"Y", true}};
const DeviceRangeItemDevice kMDevice[] = {{"M", true}};
const DeviceRangeItemDevice kBDevice[] = {{"B", true}};
const DeviceRangeItemDevice kSBDevice[] = {{"SB", true}};
const DeviceRangeItemDevice kFDevice[] = {{"F", true}};
const DeviceRangeItemDevice kVDevice[] = {{"V", true}};
const DeviceRangeItemDevice kLDevice[] = {{"L", true}};
const DeviceRangeItemDevice kSDevice[] = {{"S", true}};
const DeviceRangeItemDevice kDDevice[] = {{"D", false}};
const DeviceRangeItemDevice kWDevice[] = {{"W", false}};
const DeviceRangeItemDevice kSWDevice[] = {{"SW", false}};
const DeviceRangeItemDevice kRDevice[] = {{"R", false}};
const DeviceRangeItemDevice kTDevices[] = {{"TS", true}, {"TC", true}, {"TN", false}};
const DeviceRangeItemDevice kSTDevices[] = {{"STS", true}, {"STC", true}, {"STN", false}};
const DeviceRangeItemDevice kCDevices[] = {{"CS", true}, {"CC", true}, {"CN", false}};
const DeviceRangeItemDevice kLTDevices[] = {{"LTS", true}, {"LTC", true}, {"LTN", false}};
const DeviceRangeItemDevice kLSTDevices[] = {{"LSTS", true}, {"LSTC", true}, {"LSTN", false}};
const DeviceRangeItemDevice kLCDevices[] = {{"LCS", true}, {"LCC", true}, {"LCN", false}};
const DeviceRangeItemDevice kZDevice[] = {{"Z", false}};
const DeviceRangeItemDevice kLZDevice[] = {{"LZ", false}};
const DeviceRangeItemDevice kZRDevice[] = {{"ZR", false}};
const DeviceRangeItemDevice kRDDevice[] = {{"RD", false}};
const DeviceRangeItemDevice kSMDevice[] = {{"SM", true}};
const DeviceRangeItemDevice kSDDevice[] = {{"SD", false}};

const DeviceRangeRowSpec kDeviceRangeRows[] = {
    {"X", DeviceRangeCategory::Bit, kXDevice, countOf(kXDevice), DeviceRangeNotation::Base16},
    {"Y", DeviceRangeCategory::Bit, kYDevice, countOf(kYDevice), DeviceRangeNotation::Base16},
    {"M", DeviceRangeCategory::Bit, kMDevice, countOf(kMDevice), DeviceRangeNotation::Base10},
    {"B", DeviceRangeCategory::Bit, kBDevice, countOf(kBDevice), DeviceRangeNotation::Base16},
    {"SB", DeviceRangeCategory::Bit, kSBDevice, countOf(kSBDevice), DeviceRangeNotation::Base16},
    {"F", DeviceRangeCategory::Bit, kFDevice, countOf(kFDevice), DeviceRangeNotation::Base10},
    {"V", DeviceRangeCategory::Bit, kVDevice, countOf(kVDevice), DeviceRangeNotation::Base10},
    {"L", DeviceRangeCategory::Bit, kLDevice, countOf(kLDevice), DeviceRangeNotation::Base10},
    {"S", DeviceRangeCategory::Bit, kSDevice, countOf(kSDevice), DeviceRangeNotation::Base10},
    {"D", DeviceRangeCategory::Word, kDDevice, countOf(kDDevice), DeviceRangeNotation::Base10},
    {"W", DeviceRangeCategory::Word, kWDevice, countOf(kWDevice), DeviceRangeNotation::Base16},
    {"SW", DeviceRangeCategory::Word, kSWDevice, countOf(kSWDevice), DeviceRangeNotation::Base16},
    {"R", DeviceRangeCategory::Word, kRDevice, countOf(kRDevice), DeviceRangeNotation::Base10},
    {"T", DeviceRangeCategory::TimerCounter, kTDevices, countOf(kTDevices), DeviceRangeNotation::Base10},
    {"ST", DeviceRangeCategory::TimerCounter, kSTDevices, countOf(kSTDevices), DeviceRangeNotation::Base10},
    {"C", DeviceRangeCategory::TimerCounter, kCDevices, countOf(kCDevices), DeviceRangeNotation::Base10},
    {"LT", DeviceRangeCategory::TimerCounter, kLTDevices, countOf(kLTDevices), DeviceRangeNotation::Base10},
    {"LST", DeviceRangeCategory::TimerCounter, kLSTDevices, countOf(kLSTDevices), DeviceRangeNotation::Base10},
    {"LC", DeviceRangeCategory::TimerCounter, kLCDevices, countOf(kLCDevices), DeviceRangeNotation::Base10},
    {"Z", DeviceRangeCategory::Index, kZDevice, countOf(kZDevice), DeviceRangeNotation::Base10},
    {"LZ", DeviceRangeCategory::Index, kLZDevice, countOf(kLZDevice), DeviceRangeNotation::Base10},
    {"ZR", DeviceRangeCategory::FileRegister, kZRDevice, countOf(kZRDevice), DeviceRangeNotation::Base10},
    {"RD", DeviceRangeCategory::FileRegister, kRDDevice, countOf(kRDDevice), DeviceRangeNotation::Base10},
    {"SM", DeviceRangeCategory::Bit, kSMDevice, countOf(kSMDevice), DeviceRangeNotation::Base10},
    {"SD", DeviceRangeCategory::Word, kSDDevice, countOf(kSDDevice), DeviceRangeNotation::Base10},
};

const DeviceRangeRuleSpec kIqRRangeRules[] = {
    {"X", rangeDWord(260U, "SD260-SD261 (32-bit)")},
    {"Y", rangeDWord(262U, "SD262-SD263 (32-bit)")},
    {"M", rangeDWord(264U, "SD264-SD265 (32-bit)")},
    {"B", rangeDWord(266U, "SD266-SD267 (32-bit)")},
    {"SB", rangeDWord(268U, "SD268-SD269 (32-bit)")},
    {"F", rangeDWord(270U, "SD270-SD271 (32-bit)")},
    {"V", rangeDWord(272U, "SD272-SD273 (32-bit)")},
    {"L", rangeDWord(274U, "SD274-SD275 (32-bit)")},
    {"S", rangeDWord(276U, "SD276-SD277 (32-bit)")},
    {"D", rangeDWord(280U, "SD280-SD281 (32-bit)")},
    {"W", rangeDWord(282U, "SD282-SD283 (32-bit)")},
    {"SW", rangeDWord(284U, "SD284-SD285 (32-bit)")},
    {"R", rangeDWordClipped(306U, 32768U, "SD306-SD307 (32-bit)", "Upper bound is clipped to 32768.")},
    {"T", rangeDWord(288U, "SD288-SD289 (32-bit)")},
    {"ST", rangeDWord(290U, "SD290-SD291 (32-bit)")},
    {"C", rangeDWord(292U, "SD292-SD293 (32-bit)")},
    {"LT", rangeDWord(294U, "SD294-SD295 (32-bit)")},
    {"LST", rangeDWord(296U, "SD296-SD297 (32-bit)")},
    {"LC", rangeDWord(298U, "SD298-SD299 (32-bit)")},
    {"Z", rangeWord(300U, "SD300")},
    {"LZ", rangeWord(302U, "SD302")},
    {"ZR", rangeDWord(306U, "SD306-SD307 (32-bit)")},
    {"RD", rangeDWord(308U, "SD308-SD309 (32-bit)")},
    {"SM", rangeFixed(4096U, "Fixed family limit")},
    {"SD", rangeFixed(4096U, "Fixed family limit")},
};

const DeviceRangeRuleSpec kIqLRangeRules[] = {
    {"X", rangeDWord(260U, "SD260-SD261 (32-bit)")},
    {"Y", rangeDWord(262U, "SD262-SD263 (32-bit)")},
    {"M", rangeDWord(264U, "SD264-SD265 (32-bit)")},
    {"B", rangeDWord(266U, "SD266-SD267 (32-bit)")},
    {"SB", rangeDWord(268U, "SD268-SD269 (32-bit)")},
    {"F", rangeDWord(270U, "SD270-SD271 (32-bit)")},
    {"V", rangeDWord(272U, "SD272-SD273 (32-bit)")},
    {"L", rangeDWord(274U, "SD274-SD275 (32-bit)")},
    {"S", rangeDWord(276U, "SD276-SD277 (32-bit)")},
    {"D", rangeDWord(280U, "SD280-SD281 (32-bit)")},
    {"W", rangeDWord(282U, "SD282-SD283 (32-bit)")},
    {"SW", rangeDWord(284U, "SD284-SD285 (32-bit)")},
    {"R", rangeDWordClipped(306U, 32768U, "SD306-SD307 (32-bit)", "Upper bound is clipped to 32768.")},
    {"T", rangeDWord(288U, "SD288-SD289 (32-bit)")},
    {"ST", rangeDWord(290U, "SD290-SD291 (32-bit)")},
    {"C", rangeDWord(292U, "SD292-SD293 (32-bit)")},
    {"LT", rangeDWord(294U, "SD294-SD295 (32-bit)")},
    {"LST", rangeDWord(296U, "SD296-SD297 (32-bit)")},
    {"LC", rangeDWord(298U, "SD298-SD299 (32-bit)")},
    {"Z", rangeWord(300U, "SD300")},
    {"LZ", rangeWord(302U, "SD302")},
    {"ZR", rangeDWord(306U, "SD306-SD307 (32-bit)")},
    {"RD", rangeDWord(308U, "SD308-SD309 (32-bit)")},
    {"SM", rangeFixed(4096U, "Fixed family limit")},
    {"SD", rangeFixed(4096U, "Fixed family limit")},
};

const DeviceRangeRuleSpec kMxFRangeRules[] = {
    {"X", rangeDWord(260U, "SD260-SD261 (32-bit)")},
    {"Y", rangeDWord(262U, "SD262-SD263 (32-bit)")},
    {"M", rangeDWord(264U, "SD264-SD265 (32-bit)")},
    {"B", rangeDWord(266U, "SD266-SD267 (32-bit)")},
    {"SB", rangeDWord(268U, "SD268-SD269 (32-bit)")},
    {"F", rangeDWord(270U, "SD270-SD271 (32-bit)")},
    {"V", rangeDWord(272U, "SD272-SD273 (32-bit)")},
    {"L", rangeDWord(274U, "SD274-SD275 (32-bit)")},
    {"S", rangeDWord(276U, "SD276-SD277 (32-bit)")},
    {"D", rangeDWord(280U, "SD280-SD281 (32-bit)")},
    {"W", rangeDWord(282U, "SD282-SD283 (32-bit)")},
    {"SW", rangeDWord(284U, "SD284-SD285 (32-bit)")},
    {"R", rangeDWordClipped(306U, 32768U, "SD306-SD307 (32-bit)", "Upper bound is clipped to 32768.")},
    {"T", rangeDWord(288U, "SD288-SD289 (32-bit)")},
    {"ST", rangeDWord(290U, "SD290-SD291 (32-bit)")},
    {"C", rangeDWord(292U, "SD292-SD293 (32-bit)")},
    {"LT", rangeDWord(294U, "SD294-SD295 (32-bit)")},
    {"LST", rangeDWord(296U, "SD296-SD297 (32-bit)")},
    {"LC", rangeDWord(298U, "SD298-SD299 (32-bit)")},
    {"Z", rangeWord(300U, "SD300")},
    {"LZ", rangeWord(302U, "SD302")},
    {"ZR", rangeDWord(306U, "SD306-SD307 (32-bit)")},
    {"RD", rangeDWord(308U, "SD308-SD309 (32-bit)")},
    {"SM", rangeFixed(10000U, "Fixed family limit")},
    {"SD", rangeFixed(10000U, "Fixed family limit")},
};

const DeviceRangeRuleSpec kMxRRangeRules[] = {
    {"X", rangeDWord(260U, "SD260-SD261 (32-bit)")},
    {"Y", rangeDWord(262U, "SD262-SD263 (32-bit)")},
    {"M", rangeDWord(264U, "SD264-SD265 (32-bit)")},
    {"B", rangeDWord(266U, "SD266-SD267 (32-bit)")},
    {"SB", rangeDWord(268U, "SD268-SD269 (32-bit)")},
    {"F", rangeDWord(270U, "SD270-SD271 (32-bit)")},
    {"V", rangeDWord(272U, "SD272-SD273 (32-bit)")},
    {"L", rangeDWord(274U, "SD274-SD275 (32-bit)")},
    {"S", rangeDWord(276U, "SD276-SD277 (32-bit)")},
    {"D", rangeDWord(280U, "SD280-SD281 (32-bit)")},
    {"W", rangeDWord(282U, "SD282-SD283 (32-bit)")},
    {"SW", rangeDWord(284U, "SD284-SD285 (32-bit)")},
    {"R", rangeDWordClipped(306U, 32768U, "SD306-SD307 (32-bit)", "Upper bound is clipped to 32768.")},
    {"T", rangeDWord(288U, "SD288-SD289 (32-bit)")},
    {"ST", rangeDWord(290U, "SD290-SD291 (32-bit)")},
    {"C", rangeDWord(292U, "SD292-SD293 (32-bit)")},
    {"LT", rangeDWord(294U, "SD294-SD295 (32-bit)")},
    {"LST", rangeDWord(296U, "SD296-SD297 (32-bit)")},
    {"LC", rangeDWord(298U, "SD298-SD299 (32-bit)")},
    {"Z", rangeWord(300U, "SD300")},
    {"LZ", rangeWord(302U, "SD302")},
    {"ZR", rangeDWord(306U, "SD306-SD307 (32-bit)")},
    {"RD", rangeDWord(308U, "SD308-SD309 (32-bit)")},
    {"SM", rangeFixed(4496U, "Fixed family limit")},
    {"SD", rangeFixed(4496U, "Fixed family limit")},
};

const DeviceRangeRuleSpec kIqFRangeRules[] = {
    {"X", rangeDWord(260U, "SD260-SD261 (32-bit)", "Manual addressing for iQ-F X devices is octal.")},
    {"Y", rangeDWord(262U, "SD262-SD263 (32-bit)", "Manual addressing for iQ-F Y devices is octal.")},
    {"M", rangeDWord(264U, "SD264-SD265 (32-bit)")},
    {"B", rangeDWord(266U, "SD266-SD267 (32-bit)")},
    {"SB", rangeDWord(268U, "SD268-SD269 (32-bit)")},
    {"F", rangeDWord(270U, "SD270-SD271 (32-bit)")},
    {"V", rangeUnsupported("Not supported on iQ-F.")},
    {"L", rangeDWord(274U, "SD274-SD275 (32-bit)")},
    {"S", rangeDWord(276U, "SD276-SD277 (32-bit)")},
    {"D", rangeDWord(280U, "SD280-SD281 (32-bit)")},
    {"W", rangeDWord(282U, "SD282-SD283 (32-bit)")},
    {"SW", rangeDWord(284U, "SD284-SD285 (32-bit)")},
    {"R", rangeDWord(304U, "SD304-SD305 (32-bit)")},
    {"T", rangeDWord(288U, "SD288-SD289 (32-bit)")},
    {"ST", rangeDWord(290U, "SD290-SD291 (32-bit)")},
    {"C", rangeDWord(292U, "SD292-SD293 (32-bit)")},
    {"LT", rangeUnsupported("Not supported on iQ-F.")},
    {"LST", rangeUnsupported("Not supported on iQ-F.")},
    {"LC", rangeDWord(298U, "SD298-SD299 (32-bit)")},
    {"Z", rangeWord(300U, "SD300")},
    {"LZ", rangeWord(302U, "SD302")},
    {"ZR", rangeUnsupported("Not supported on iQ-F.")},
    {"RD", rangeUnsupported("Not supported on iQ-F.")},
    {"SM", rangeFixed(10000U, "Fixed family limit")},
    {"SD", rangeFixed(12000U, "Fixed family limit")},
};

const DeviceRangeRuleSpec kQCpuRangeRules[] = {
    {"X", rangeWord(290U, "SD290")},
    {"Y", rangeWord(291U, "SD291")},
    {"M", rangeWordClipped(292U, 32768U, "SD292", "Upper bound is clipped to 32768.")},
    {"B", rangeWordClipped(294U, 32768U, "SD294", "Upper bound is clipped to 32768.")},
    {"SB", rangeWord(296U, "SD296")},
    {"F", rangeWord(295U, "SD295")},
    {"V", rangeWord(297U, "SD297")},
    {"L", rangeWord(293U, "SD293")},
    {"S", rangeWord(298U, "SD298")},
    {"D", rangeWordClipped(302U, 32768U, "SD302", "Upper bound is clipped to 32768 and excludes extended area.")},
    {"W", rangeWordClipped(303U, 32768U, "SD303", "Upper bound is clipped to 32768 and excludes extended area.")},
    {"SW", rangeWord(304U, "SD304")},
    {"R", rangeFixed(32768U, "Fixed family limit")},
    {"T", rangeWord(299U, "SD299")},
    {"ST", rangeWord(300U, "SD300")},
    {"C", rangeWord(301U, "SD301")},
    {"LT", rangeUnsupported("Not supported on QCPU.")},
    {"LST", rangeUnsupported("Not supported on QCPU.")},
    {"LC", rangeUnsupported("Not supported on QCPU.")},
    {"Z", rangeFixed(10U, "Fixed family limit")},
    {"LZ", rangeUnsupported("Not supported on QCPU.")},
    {"ZR", rangeUndefined("No finite upper-bound register is defined for QCPU ZR.")},
    {"RD", rangeUnsupported("Not supported on QCPU.")},
    {"SM", rangeFixed(1024U, "Fixed family limit")},
    {"SD", rangeFixed(1024U, "Fixed family limit")},
};

const DeviceRangeRuleSpec kLCpuRangeRules[] = {
    {"X", rangeWord(290U, "SD290")},
    {"Y", rangeWord(291U, "SD291")},
    {"M", rangeDWord(286U, "SD286-SD287 (32-bit)")},
    {"B", rangeDWord(288U, "SD288-SD289 (32-bit)")},
    {"SB", rangeWord(296U, "SD296")},
    {"F", rangeWord(295U, "SD295")},
    {"V", rangeWord(297U, "SD297")},
    {"L", rangeWord(293U, "SD293")},
    {"S", rangeWord(298U, "SD298")},
    {"D", rangeDWord(308U, "SD308-SD309 (32-bit)")},
    {"W", rangeDWord(310U, "SD310-SD311 (32-bit)")},
    {"SW", rangeWord(304U, "SD304")},
    {"R", rangeDWord(306U, "SD306-SD307 (32-bit)")},
    {"T", rangeWord(299U, "SD299")},
    {"ST", rangeWord(300U, "SD300")},
    {"C", rangeWord(301U, "SD301")},
    {"LT", rangeUnsupported("Not supported on LCPU.")},
    {"LST", rangeUnsupported("Not supported on LCPU.")},
    {"LC", rangeUnsupported("Not supported on LCPU.")},
    {"Z", rangeFixed(20U, "Fixed family limit")},
    {"LZ", rangeUnsupported("Not supported on LCPU.")},
    {"ZR", rangeDWord(306U, "SD306-SD307 (32-bit)")},
    {"RD", rangeUnsupported("Not supported on LCPU.")},
    {"SM", rangeFixed(2048U, "Fixed family limit")},
    {"SD", rangeFixed(2048U, "Fixed family limit")},
};

const DeviceRangeRuleSpec kQnURangeRules[] = {
    {"X", rangeWord(290U, "SD290")},
    {"Y", rangeWord(291U, "SD291")},
    {"M", rangeDWord(286U, "SD286-SD287 (32-bit)")},
    {"B", rangeDWord(288U, "SD288-SD289 (32-bit)")},
    {"SB", rangeWord(296U, "SD296")},
    {"F", rangeWord(295U, "SD295")},
    {"V", rangeWord(297U, "SD297")},
    {"L", rangeWord(293U, "SD293")},
    {"S", rangeWord(298U, "SD298")},
    {"D", rangeDWord(308U, "SD308-SD309 (32-bit)")},
    {"W", rangeDWord(310U, "SD310-SD311 (32-bit)")},
    {"SW", rangeWord(304U, "SD304")},
    {"R", rangeDWord(306U, "SD306-SD307 (32-bit)")},
    {"T", rangeWord(299U, "SD299")},
    {"ST", rangeWord(300U, "SD300")},
    {"C", rangeWord(301U, "SD301")},
    {"LT", rangeUnsupported("Not supported on QnU.")},
    {"LST", rangeUnsupported("Not supported on QnU.")},
    {"LC", rangeUnsupported("Not supported on QnU.")},
    {"Z", rangeFixed(20U, "Fixed family limit")},
    {"LZ", rangeUnsupported("Not supported on QnU.")},
    {"ZR", rangeDWord(306U, "SD306-SD307 (32-bit)")},
    {"RD", rangeUnsupported("Not supported on QnU.")},
    {"SM", rangeFixed(2048U, "Fixed family limit")},
    {"SD", rangeFixed(2048U, "Fixed family limit")},
};

const DeviceRangeRuleSpec kQnUDVRangeRules[] = {
    {"X", rangeWord(290U, "SD290")},
    {"Y", rangeWord(291U, "SD291")},
    {"M", rangeDWord(286U, "SD286-SD287 (32-bit)")},
    {"B", rangeDWord(288U, "SD288-SD289 (32-bit)")},
    {"SB", rangeWord(296U, "SD296")},
    {"F", rangeWord(295U, "SD295")},
    {"V", rangeWord(297U, "SD297")},
    {"L", rangeWord(293U, "SD293")},
    {"S", rangeWord(298U, "SD298")},
    {"D", rangeDWord(308U, "SD308-SD309 (32-bit)")},
    {"W", rangeDWord(310U, "SD310-SD311 (32-bit)")},
    {"SW", rangeWord(304U, "SD304")},
    {"R", rangeDWord(306U, "SD306-SD307 (32-bit)")},
    {"T", rangeWord(299U, "SD299")},
    {"ST", rangeWord(300U, "SD300")},
    {"C", rangeWord(301U, "SD301")},
    {"LT", rangeUnsupported("Not supported on QnUDV.")},
    {"LST", rangeUnsupported("Not supported on QnUDV.")},
    {"LC", rangeUnsupported("Not supported on QnUDV.")},
    {"Z", rangeFixed(20U, "Fixed family limit")},
    {"LZ", rangeUnsupported("Not supported on QnUDV.")},
    {"ZR", rangeDWord(306U, "SD306-SD307 (32-bit)")},
    {"RD", rangeUnsupported("Not supported on QnUDV.")},
    {"SM", rangeFixed(2048U, "Fixed family limit")},
    {"SD", rangeFixed(2048U, "Fixed family limit")},
};

const DeviceRangeProfileSpec kDeviceRangeProfiles[] = {
    {PlcProfile::IqR, 260U, 50U, kIqRRangeRules, countOf(kIqRRangeRules)},
    {PlcProfile::IqL, 260U, 50U, kIqLRangeRules, countOf(kIqLRangeRules)},
    {PlcProfile::MxF, 260U, 50U, kMxFRangeRules, countOf(kMxFRangeRules)},
    {PlcProfile::MxR, 260U, 50U, kMxRRangeRules, countOf(kMxRRangeRules)},
    {PlcProfile::IqF, 260U, 46U, kIqFRangeRules, countOf(kIqFRangeRules)},
    {PlcProfile::QCpu, 290U, 15U, kQCpuRangeRules, countOf(kQCpuRangeRules)},
    {PlcProfile::LCpu, 286U, 26U, kLCpuRangeRules, countOf(kLCpuRangeRules)},
    {PlcProfile::QnU, 286U, 26U, kQnURangeRules, countOf(kQnURangeRules)},
    {PlcProfile::QnUDV, 286U, 26U, kQnUDVRangeRules, countOf(kQnUDVRangeRules)},
};

static const char* deviceRangeProfileLabelImpl(PlcProfile profile) {
    switch (profile) {
        case PlcProfile::IqR: return "IQ-R";
        case PlcProfile::IqRRj71En71: return "iQ-R via RJ71EN71";
        case PlcProfile::IqL: return "iQ-L";
        case PlcProfile::MxF: return "MX-F";
        case PlcProfile::MxR: return "MX-R";
        case PlcProfile::MxRRj71En71: return "MX-R via RJ71EN71";
        case PlcProfile::IqF: return "IQ-F";
        case PlcProfile::QCpu: return "QCPU";
        case PlcProfile::QCpuQj71E71100: return "QCPU via QJ71E71-100";
        case PlcProfile::LCpu: return "LCPU";
        case PlcProfile::LCpuLj71E71100: return "LCPU via LJ71E71-100";
        case PlcProfile::QnU: return "QnU";
        case PlcProfile::QnUQj71E71100: return "QnU via QJ71E71-100";
        case PlcProfile::QnUDV: return "QnUDV";
        case PlcProfile::QnUDVQj71E71100: return "QnUDV via QJ71E71-100";
        default: return "";
    }
}

static const DeviceRangeProfileSpec* findDeviceRangeProfile(PlcProfile profile) {
    const PlcProfile rule_profile = plcProfileDefaultsImpl(profile).address_profile;
    for (size_t i = 0; i < countOf(kDeviceRangeProfiles); ++i) {
        if (kDeviceRangeProfiles[i].plc_profile == rule_profile) return &kDeviceRangeProfiles[i];
    }
    return nullptr;
}

static const DeviceRangeRuleSpec* findDeviceRangeRule(const DeviceRangeProfileSpec& profile, const char* item) {
    for (size_t i = 0; i < profile.rule_count; ++i) {
        if (strcmp(profile.rules[i].item, item) == 0) return &profile.rules[i];
    }
    return nullptr;
}

static DeviceRangeNotation resolveDeviceRangeNotation(PlcProfile profile, const char* device, DeviceRangeNotation fallback) {
    if (profile == PlcProfile::IqF &&
        (strcmp(device, "X") == 0 || strcmp(device, "Y") == 0))
        return DeviceRangeNotation::Base8;
    return fallback;
}

static bool readDeviceRangeWord(const std::vector<uint16_t>& registers, uint16_t register_start, uint16_t reg, uint32_t& out) {
    if (reg < register_start) return false;
    const size_t index = static_cast<size_t>(reg - register_start);
    if (index >= registers.size()) return false;
    out = registers[index];
    return true;
}

static bool readDeviceRangeDWord(const std::vector<uint16_t>& registers, uint16_t register_start, uint16_t reg, uint32_t& out) {
    uint32_t low = 0U;
    uint32_t high = 0U;
    if (!readDeviceRangeWord(registers, register_start, reg, low)) return false;
    if (!readDeviceRangeWord(registers, register_start, static_cast<uint16_t>(reg + 1U), high)) return false;
    out = low | (high << 16U);
    return true;
}

static Error evaluateDeviceRangePointCount(
    const DeviceRangeValueSpecInternal& spec,
    const std::vector<uint16_t>& registers,
    uint16_t register_start,
    bool& has_point_count,
    uint32_t& point_count
) {
    has_point_count = false;
    point_count = 0U;
    switch (spec.kind) {
        case DeviceRangeValueKind::Unsupported:
        case DeviceRangeValueKind::Undefined:
            return Error::Ok;
        case DeviceRangeValueKind::Fixed:
            has_point_count = true;
            point_count = spec.fixed_value;
            return Error::Ok;
        case DeviceRangeValueKind::WordRegister:
            if (!readDeviceRangeWord(registers, register_start, spec.reg, point_count)) return Error::ProtocolError;
            has_point_count = true;
            return Error::Ok;
        case DeviceRangeValueKind::DWordRegister:
            if (!readDeviceRangeDWord(registers, register_start, spec.reg, point_count)) return Error::ProtocolError;
            has_point_count = true;
            return Error::Ok;
        case DeviceRangeValueKind::WordRegisterClipped:
            if (!readDeviceRangeWord(registers, register_start, spec.reg, point_count)) return Error::ProtocolError;
            point_count = std::min(point_count, spec.clip_value);
            has_point_count = true;
            return Error::Ok;
        case DeviceRangeValueKind::DWordRegisterClipped:
            if (!readDeviceRangeDWord(registers, register_start, spec.reg, point_count)) return Error::ProtocolError;
            point_count = std::min(point_count, spec.clip_value);
            has_point_count = true;
            return Error::Ok;
        default:
            return Error::InvalidArgument;
    }
}

static void appendUnsignedTextPadded(std::string& out, uint32_t value, uint8_t radix, size_t width) {
    std::string formatted;
    appendUnsignedText(formatted, value, radix);
    if (formatted.size() < width) out.append(width - formatted.size(), '0');
    out += formatted;
}

static std::string formatDeviceRangeAddress(const char* device, DeviceRangeNotation notation, bool has_upper_bound, uint32_t upper_bound) {
    if (!has_upper_bound) return std::string();
    std::string text(device);
    if (notation == DeviceRangeNotation::Base10) {
        text.push_back('0');
        text.push_back('-');
        text += device;
        appendUnsignedText(text, upper_bound, 10U);
        return text;
    }

    const uint8_t radix = (notation == DeviceRangeNotation::Base8) ? 8U : 16U;
    std::string upper_text;
    appendUnsignedText(upper_text, upper_bound, radix);
    const size_t width = std::max<size_t>(3U, upper_text.size());

    appendUnsignedTextPadded(text, 0U, radix, width);
    text.push_back('-');
    text += device;
    appendUnsignedTextPadded(text, upper_bound, radix, width);
    return text;
}

static bool usesRuntimeRangeProbe(PlcProfile profile) {
    const PlcProfile address_profile = plcProfileDefaultsImpl(profile).address_profile;
    return address_profile == PlcProfile::QCpu ||
           address_profile == PlcProfile::LCpu ||
           address_profile == PlcProfile::QnU ||
           address_profile == PlcProfile::QnUDV;
}

static DeviceRangeEntry* findMutableDeviceRangeEntry(DeviceRangeCatalog& catalog, const char* device) {
    for (size_t i = 0; i < catalog.entries.size(); ++i) {
        if (catalog.entries[i].device == device) return &catalog.entries[i];
    }
    return nullptr;
}

static void replaceDeviceRangePointCount(
    DeviceRangeCatalog& catalog,
    const char* device,
    uint32_t point_count,
    const char* notes
) {
    DeviceRangeEntry* entry = findMutableDeviceRangeEntry(catalog, device);
    if (entry == nullptr) return;

    entry->supported = true;
    entry->lower_bound = 0U;
    entry->point_count = point_count;
    entry->has_point_count = true;
    entry->source = "Runtime access check";
    entry->notes = (notes != nullptr) ? notes : "";

    if (point_count == 0U) {
        entry->upper_bound = 0U;
        entry->has_upper_bound = false;
        entry->address_range.clear();
        return;
    }

    entry->upper_bound = point_count - 1U;
    entry->has_upper_bound = true;
    entry->address_range = formatDeviceRangeAddress(
        entry->device.c_str(),
        entry->notation,
        true,
        entry->upper_bound);
}

struct RuntimeRangeProbePlan {
    PlcProfile profile = PlcProfile::Unspecified;
    PlcProfile address_profile = PlcProfile::Unspecified;
    bool enabled = false;
    bool probe_z15 = false;
    uint32_t zr_upper_limit = 0U;
};

static Error compileRuntimeRangeProbePlan(PlcProfile profile, RuntimeRangeProbePlan& out) {
    out = RuntimeRangeProbePlan{};
    if (!isSpecifiedPlcProfile(profile)) return Error::InvalidArgument;
    out.profile = profile;
    out.address_profile = plcProfileDefaultsImpl(profile).address_profile;
    out.enabled = usesRuntimeRangeProbe(profile);
    out.probe_z15 = out.address_profile == PlcProfile::QCpu;
    out.zr_upper_limit = kMaxRuntimeRangeProbeCount - 1U;
    return Error::Ok;
}

static Error canReadOneWord(
    SlmpClient& client,
    const RuntimeRangeProbePlan& plan,
    DeviceCode code,
    uint32_t number,
    bool& readable
) {
    readable = false;
    if (!plan.enabled || plan.profile != client.plcProfile() || number > plan.zr_upper_limit) {
        return Error::InvalidArgument;
    }
    uint16_t value = 0U;
    const Error error = client.readWords({plan.profile, code, number}, 1U, &value, 1U);
    if (error == Error::Ok) {
        readable = true;
        return Error::Ok;
    }
    // An NG response is the expected negative result of this evidence probe.
    // Local validation, timeout, transport, lifecycle, and protocol failures
    // are aggregate failures and must not be converted into a smaller range.
    if (error == Error::PlcError) return Error::Ok;
    return error;
}

static Error resolveReadablePointCount(
    SlmpClient& client,
    const RuntimeRangeProbePlan& plan,
    DeviceCode code,
    uint32_t& point_count
) {
    point_count = 0U;
    bool readable = false;
    Error error = canReadOneWord(client, plan, code, 0U, readable);
    if (error != Error::Ok) return error;
    if (!readable) return Error::Ok;

    const uint32_t upper_limit = plan.zr_upper_limit;
    uint32_t low = 0U;
    uint32_t high = 1U;
    while (high < upper_limit) {
        error = canReadOneWord(client, plan, code, high, readable);
        if (error != Error::Ok) return error;
        if (!readable) break;
        low = high;
        high = std::min(upper_limit, (high * 2U) + 1U);
    }

    if (high == upper_limit) {
        error = canReadOneWord(client, plan, code, high, readable);
        if (error != Error::Ok) return error;
        if (readable) {
            point_count = kMaxRuntimeRangeProbeCount;
            return Error::Ok;
        }
    }

    uint32_t left = low + 1U;
    uint32_t right = high - 1U;
    while (left <= right) {
        const uint32_t mid = left + ((right - left) / 2U);
        error = canReadOneWord(client, plan, code, mid, readable);
        if (error != Error::Ok) return error;
        if (readable) {
            low = mid;
            left = mid + 1U;
        } else {
            if (mid == 0U) break;
            right = mid - 1U;
        }
    }

    point_count = low + 1U;
    return Error::Ok;
}

static Error resolveRuntimeRangeLimits(
    SlmpClient& client,
    const RuntimeRangeProbePlan& plan,
    DeviceRangeCatalog& catalog
) {
    if (!plan.enabled) return Error::Ok;

    if (plan.probe_z15) {
        bool z15_readable = false;
        const Error z_error = canReadOneWord(
            client, plan, DeviceCode::Z, 15U, z15_readable);
        if (z_error != Error::Ok) return z_error;
        replaceDeviceRangePointCount(
            catalog,
            "Z",
            z15_readable ? 16U : 10U,
            "QCPU Z register count is selected by probing Z15.");
    }

    uint32_t zr_count = 0U;
    const Error zr_error = resolveReadablePointCount(
        client, plan, DeviceCode::ZR, zr_count);
    if (zr_error != Error::Ok) return zr_error;
    replaceDeviceRangePointCount(
        catalog,
        "ZR",
        zr_count,
        "ZR register count is selected by probing readable ZR addresses.");
    replaceDeviceRangePointCount(
        catalog,
        "R",
        std::min(zr_count, uint32_t{32768U}),
        "R register count follows the probed ZR count and is capped at R32767.");
    return Error::Ok;
}

}  // namespace

const char* plcProfileCanonicalName(PlcProfile family) {
    switch (family) {
        case PlcProfile::Unspecified: return "";
        case PlcProfile::IqF: return "melsec:iq-f";
        case PlcProfile::IqR: return "melsec:iq-r";
        case PlcProfile::IqRRj71En71: return "melsec:iq-r:rj71en71";
        case PlcProfile::IqL: return "melsec:iq-l";
        case PlcProfile::MxF: return "melsec:mx-f";
        case PlcProfile::MxR: return "melsec:mx-r";
        case PlcProfile::MxRRj71En71: return "melsec:mx-r:rj71en71";
        case PlcProfile::QCpu: return "melsec:qcpu";
        case PlcProfile::QCpuQj71E71100: return "melsec:qcpu:qj71e71-100";
        case PlcProfile::LCpu: return "melsec:lcpu";
        case PlcProfile::LCpuLj71E71100: return "melsec:lcpu:lj71e71-100";
        case PlcProfile::QnU: return "melsec:qnu";
        case PlcProfile::QnUQj71E71100: return "melsec:qnu:qj71e71-100";
        case PlcProfile::QnUDV: return "melsec:qnudv";
        case PlcProfile::QnUDVQj71E71100: return "melsec:qnudv:qj71e71-100";
    }
    return "";
}

Error parsePlcProfile(const char* text, PlcProfile& out_profile) {
    if (text == nullptr) {
        return Error::InvalidArgument;
    }
    static const PlcProfile profiles[] = {
        PlcProfile::IqF,
        PlcProfile::IqR,
        PlcProfile::IqRRj71En71,
        PlcProfile::IqL,
        PlcProfile::MxF,
        PlcProfile::MxR,
        PlcProfile::MxRRj71En71,
        PlcProfile::QCpu,
        PlcProfile::QCpuQj71E71100,
        PlcProfile::LCpu,
        PlcProfile::LCpuLj71E71100,
        PlcProfile::QnU,
        PlcProfile::QnUQj71E71100,
        PlcProfile::QnUDV,
        PlcProfile::QnUDVQj71E71100,
    };
    for (const PlcProfile profile : profiles) {
        if (strcmp(text, plcProfileCanonicalName(profile)) == 0) {
            out_profile = profile;
            return Error::Ok;
        }
    }
    return Error::InvalidArgument;
}

const PlcProfile* availablePlcProfiles(size_t& count) {
    static const PlcProfile profiles[] = {
        PlcProfile::IqF,
        PlcProfile::IqR,
        PlcProfile::IqRRj71En71,
        PlcProfile::IqL,
        PlcProfile::MxF,
        PlcProfile::MxR,
        PlcProfile::MxRRj71En71,
        PlcProfile::QCpuQj71E71100,
        PlcProfile::LCpu,
        PlcProfile::LCpuLj71E71100,
        PlcProfile::QnU,
        PlcProfile::QnUQj71E71100,
        PlcProfile::QnUDV,
        PlcProfile::QnUDVQj71E71100,
    };
    count = sizeof(profiles) / sizeof(profiles[0]);
    return profiles;
}

const PlcProfileDescriptor* plcProfileDescriptors(size_t& count) {
    static const PlcProfileDescriptor descriptors[] = {
        {"melsec:iq-f", "MELSEC iQ-F (built-in)", true, nullptr},
        {"melsec:iq-r", "MELSEC iQ-R (built-in)", true, nullptr},
        {"melsec:iq-r:rj71en71", "MELSEC iQ-R (RJ71EN71)", true, "melsec:iq-r"},
        {"melsec:iq-l", "MELSEC iQ-L (built-in)", true, nullptr},
        {"melsec:mx-f", "MELSEC MX-F (built-in)", true, "melsec:iq-r"},
        {"melsec:mx-r", "MELSEC MX-R (built-in)", true, "melsec:iq-r"},
        {"melsec:mx-r:rj71en71", "MELSEC MX-R (RJ71EN71)", true, "melsec:mx-r"},
        {"melsec:qcpu", "MELSEC-Q (base profile)", false, "melsec:qnu"},
        {"melsec:qcpu:qj71e71-100", "MELSEC-Q (QJ71E71-100)", true, "melsec:qcpu"},
        {"melsec:lcpu", "MELSEC-L (built-in)", true, nullptr},
        {"melsec:lcpu:lj71e71-100", "MELSEC-L (LJ71E71-100)", true, "melsec:lcpu"},
        {"melsec:qnu", "MELSEC QnU (built-in)", true, nullptr},
        {"melsec:qnu:qj71e71-100", "MELSEC QnU (QJ71E71-100)", true, "melsec:qnu"},
        {"melsec:qnudv", "MELSEC QnUDV (built-in)", true, nullptr},
        {"melsec:qnudv:qj71e71-100", "MELSEC QnUDV (QJ71E71-100)", true, "melsec:qnudv"},
    };
    count = sizeof(descriptors) / sizeof(descriptors[0]);
    return descriptors;
}

const char* plcProfileDisplayName(PlcProfile family) {
    switch (family) {
        case PlcProfile::IqF: return "MELSEC iQ-F (built-in)";
        case PlcProfile::IqR: return "MELSEC iQ-R (built-in)";
        case PlcProfile::IqRRj71En71: return "MELSEC iQ-R (RJ71EN71)";
        case PlcProfile::IqL: return "MELSEC iQ-L (built-in)";
        case PlcProfile::MxF: return "MELSEC MX-F (built-in)";
        case PlcProfile::MxR: return "MELSEC MX-R (built-in)";
        case PlcProfile::MxRRj71En71: return "MELSEC MX-R (RJ71EN71)";
        case PlcProfile::QCpu: return "MELSEC-Q (base profile)";
        case PlcProfile::QCpuQj71E71100: return "MELSEC-Q (QJ71E71-100)";
        case PlcProfile::LCpu: return "MELSEC-L (built-in)";
        case PlcProfile::LCpuLj71E71100: return "MELSEC-L (LJ71E71-100)";
        case PlcProfile::QnU: return "MELSEC QnU (built-in)";
        case PlcProfile::QnUQj71E71100: return "MELSEC QnU (QJ71E71-100)";
        case PlcProfile::QnUDV: return "MELSEC QnUDV (built-in)";
        case PlcProfile::QnUDVQj71E71100: return "MELSEC QnUDV (QJ71E71-100)";
        case PlcProfile::Unspecified: break;
    }
    return "";
}

PlcProfileDefaults plcProfileDefaults(PlcProfile family) {
    return plcProfileDefaultsImpl(family);
}

const char* deviceRangeProfileLabel(PlcProfile profile) {
    return deviceRangeProfileLabelImpl(profile);
}

Error readDeviceRangeCatalogForPlcProfile(SlmpClient& client, PlcProfile profile, DeviceRangeCatalog& out) {
    if (client.isBusy()) return Error::Busy;
    if (profile != client.plcProfile()) return Error::InvalidArgument;
    const DeviceRangeProfileSpec* range_profile = findDeviceRangeProfile(profile);
    if (range_profile == nullptr) return Error::InvalidArgument;

    RuntimeRangeProbePlan probe_plan;
    const Error plan_error = compileRuntimeRangeProbePlan(profile, probe_plan);
    if (plan_error != Error::Ok) return plan_error;
    // Validate the complete fixed catalog declaration before the first send.
    // The adaptive ZR decision tree is bounded by the prevalidated plan.
    for (size_t row_index = 0; row_index < countOf(kDeviceRangeRows); ++row_index) {
        if (findDeviceRangeRule(*range_profile, kDeviceRangeRows[row_index].item) == nullptr) {
            return Error::InvalidArgument;
        }
    }

    std::vector<uint16_t> registers(range_profile->register_count);
    const Error read_error = client.readWords(
        dev::SD(profile, dev::dec(range_profile->register_start)),
        range_profile->register_count,
        registers.data(),
        registers.size());
    if (read_error != Error::Ok) return read_error;

    DeviceRangeCatalog candidate;
    candidate.model = deviceRangeProfileLabelImpl(profile);
    candidate.model_code = 0U;
    candidate.has_model_code = false;
    candidate.plc_profile = profile;
    size_t catalog_entry_count = 0U;
    for (size_t row_index = 0; row_index < countOf(kDeviceRangeRows); ++row_index) {
        catalog_entry_count += kDeviceRangeRows[row_index].device_count;
    }
    candidate.entries.reserve(catalog_entry_count);

    for (size_t row_index = 0; row_index < countOf(kDeviceRangeRows); ++row_index) {
        const DeviceRangeRowSpec& row = kDeviceRangeRows[row_index];
        const DeviceRangeRuleSpec* rule = findDeviceRangeRule(*range_profile, row.item);
        if (rule == nullptr) return Error::InvalidArgument;

        bool has_point_count = false;
        uint32_t point_count = 0U;
        const Error eval_error = evaluateDeviceRangePointCount(
            rule->value,
            registers,
            range_profile->register_start,
            has_point_count,
            point_count);
        if (eval_error != Error::Ok) return eval_error;

        const bool supported = rule->value.kind != DeviceRangeValueKind::Unsupported;
        const bool has_upper_bound = has_point_count && point_count > 0U;
        const uint32_t upper_bound = has_upper_bound ? (point_count - 1U) : 0U;

        for (size_t device_index = 0; device_index < row.device_count; ++device_index) {
            const DeviceRangeItemDevice& device = row.devices[device_index];
            DeviceRangeEntry entry;
            entry.device = device.name;
            entry.category = row.category;
            entry.is_bit_device = device.is_bit_device;
            entry.supported = supported;
            entry.lower_bound = 0U;
            entry.upper_bound = upper_bound;
            entry.has_upper_bound = has_upper_bound;
            entry.point_count = point_count;
            entry.has_point_count = has_point_count;
            entry.notation = resolveDeviceRangeNotation(profile, device.name, row.notation);
            entry.address_range = formatDeviceRangeAddress(device.name, entry.notation, has_upper_bound, upper_bound);
            entry.source = rule->value.source != nullptr ? rule->value.source : "";
            entry.notes = rule->value.notes != nullptr ? rule->value.notes : "";
            candidate.entries.push_back(std::move(entry));
        }
    }

    const Error probe_error = resolveRuntimeRangeLimits(client, probe_plan, candidate);
    if (probe_error != Error::Ok) return probe_error;
    out = std::move(candidate);
    return Error::Ok;
}

Value Value::bitValue(bool value) {
    Value out;
    out.type = ValueType::Bit;
    out.bit = value;
    return out;
}

Value Value::u16Value(uint16_t value) {
    Value out;
    out.type = ValueType::U16;
    out.u16 = value;
    return out;
}

Value Value::s16Value(int16_t value) {
    Value out;
    out.type = ValueType::S16;
    out.s16 = value;
    return out;
}

Value Value::u32Value(uint32_t value) {
    Value out;
    out.type = ValueType::U32;
    out.u32 = value;
    return out;
}

Value Value::s32Value(int32_t value) {
    Value out;
    out.type = ValueType::S32;
    out.s32 = value;
    return out;
}

Value Value::float32Value(float value) {
    Value out;
    out.type = ValueType::Float32;
    out.f32 = value;
    return out;
}

static Error readTypedImpl(SlmpClient& client, const PlcProfile* family, const char* device, const char* dtype, Value& out);
static Error readTypedImpl(SlmpClient& client, const PlcProfile* family, const char* address, Value& out);
static Error writeBitInWordImpl(SlmpClient& client, const PlcProfile* family, const char* device, int bit_index, bool value);
static Error writeTypedImpl(SlmpClient& client, const PlcProfile* family, const char* device, const char* dtype, const Value& value);
static Error writeTypedImpl(SlmpClient& client, const PlcProfile* family, const char* address, const Value& value);

static Error parseAddressSpecImpl(const char* address, const PlcProfile* family, AddressSpec& out) {
    const std::string text = trimAscii(address);
    if (text.empty()) return Error::InvalidArgument;

    const size_t colon = text.find(':');
    if (colon != std::string::npos) {
        DeviceAddress device{PlcProfile::Unspecified, DeviceCode::D, 0U};
        const DeviceMeta* meta = nullptr;
        const Error err = parseDeviceOnly(text.substr(0, colon).c_str(), device, &meta, family);
        if (err != Error::Ok) return err;

        ValueType type = ValueType::U16;
        if (!parseTypeText(text.substr(colon + 1U), type)) return Error::InvalidArgument;
        if (!normalizeRequestedType(*meta, type)) return Error::InvalidArgument;
        if (!validateLongReadType(device.code(), type)) return Error::InvalidArgument;

        out.device = device;
        out.type = type;
        out.bit_index = -1;
        out.explicit_type = true;
        return Error::Ok;
    }

    const size_t dot = text.find('.');
    if (dot != std::string::npos) {
        DeviceAddress device{PlcProfile::Unspecified, DeviceCode::D, 0U};
        const DeviceMeta* meta = nullptr;
        const Error err = parseDeviceOnly(text.substr(0, dot).c_str(), device, &meta, family);
        if (err != Error::Ok) return err;
        if (isBitDeviceCode(meta->code)) return Error::InvalidArgument;

        const std::string bit_text = trimAscii(text.substr(dot + 1U).c_str());
        uint32_t bit_index = 0U;
        if (bit_text.size() != 1U || !parseUnsignedNumber(bit_text, 16U, bit_index) || bit_index > 15U)
            return Error::InvalidArgument;

        out.device = device;
        out.type = ValueType::Bit;
        out.bit_index = static_cast<int>(bit_index);
        out.explicit_type = false;
        return Error::Ok;
    }

    return Error::InvalidArgument;
}

Error parseAddressSpec(const char* address, PlcProfile family, AddressSpec& out) {
    if (!isSpecifiedPlcProfile(family)) return Error::InvalidArgument;
    return parseAddressSpecImpl(address, &family, out);
}

static Error formatAddressSpecImpl(const AddressSpec& spec, const PlcProfile* family, char* out, size_t out_size) {
    const DeviceMeta* meta = findDeviceMetaByCode(spec.device.code());
    if (meta == nullptr) return Error::UnsupportedDevice;
    if (!isDeviceSupportedForPlcProfile(*meta, family)) return Error::UnsupportedDevice;
    if (spec.bit_index < -1 || spec.bit_index > 15) return Error::InvalidArgument;
    if (family == nullptr && requiresExplicitPlcProfile(*meta)) return Error::InvalidArgument;

    if (spec.bit_index >= 0) {
        if (isBitDeviceCode(meta->code) || spec.type != ValueType::Bit) return Error::InvalidArgument;
    } else {
        ValueType normalized_type = spec.type;
        if (!normalizeRequestedType(*meta, normalized_type)) return Error::InvalidArgument;
        if (normalized_type != spec.type) return Error::InvalidArgument;
        if (!validateLongReadType(spec.device.code(), spec.type)) return Error::InvalidArgument;
    }

    std::string formatted(meta->name);
    appendUnsignedText(formatted, spec.device.number(), effectiveDeviceRadix(*meta, family));

    if (spec.bit_index >= 0) {
        formatted.push_back('.');
        appendUnsignedText(formatted, static_cast<uint32_t>(spec.bit_index), 16U);
        return copyTextToBuffer(formatted, out, out_size);
    }

    const char* suffix = valueTypeSuffix(spec.type);
    if (suffix == nullptr) return Error::InvalidArgument;
    formatted.push_back(':');
    formatted += suffix;

    return copyTextToBuffer(formatted, out, out_size);
}

Error formatAddressSpec(const AddressSpec& spec, PlcProfile family, char* out, size_t out_size) {
    if (!isSpecifiedPlcProfile(family)) return Error::InvalidArgument;
    if (spec.device.profile() != family) return Error::InvalidArgument;
    return formatAddressSpecImpl(spec, &family, out, out_size);
}

Error normalizeAddress(const char* address, PlcProfile family, char* out, size_t out_size) {
    if (!isSpecifiedPlcProfile(family)) return Error::InvalidArgument;
    AddressSpec spec{};
    const Error err = parseAddressSpecImpl(address, &family, spec);
    if (err != Error::Ok) return err;
    return formatAddressSpecImpl(spec, &family, out, out_size);
}

Error readWordsSingleRequest(SlmpClient& client, const DeviceAddress& start, uint16_t points, uint16_t* values, size_t value_capacity) {
    return client.readWords(start, points, values, value_capacity);
}

Error readWordsSingleRequest(SlmpClient& client, const char* start, uint16_t points, uint16_t* values, size_t value_capacity) {
    const PlcProfile family = client.plcProfile();
    DeviceAddress parsed{PlcProfile::Unspecified, DeviceCode::D, 0U};
    const Error error = parseDeviceOnly(start, parsed, nullptr, &family);
    return error == Error::Ok ? readWordsSingleRequest(client, parsed, points, values, value_capacity) : error;
}

Error writeWordsSingleRequest(SlmpClient& client, const DeviceAddress& start, const uint16_t* values, size_t count) {
    return client.writeWords(start, values, count);
}

Error writeWordsSingleRequest(SlmpClient& client, const char* start, const uint16_t* values, size_t count) {
    const PlcProfile family = client.plcProfile();
    DeviceAddress parsed{PlcProfile::Unspecified, DeviceCode::D, 0U};
    const Error error = parseDeviceOnly(start, parsed, nullptr, &family);
    return error == Error::Ok ? writeWordsSingleRequest(client, parsed, values, count) : error;
}

Error readBitsSingleRequest(SlmpClient& client, const DeviceAddress& start, uint16_t points, bool* values, size_t value_capacity) {
    return client.readBits(start, points, values, value_capacity);
}

Error readBitsSingleRequest(SlmpClient& client, const char* start, uint16_t points, bool* values, size_t value_capacity) {
    const PlcProfile family = client.plcProfile();
    DeviceAddress parsed{PlcProfile::Unspecified, DeviceCode::M, 0U};
    const Error error = parseDeviceOnly(start, parsed, nullptr, &family);
    return error == Error::Ok ? readBitsSingleRequest(client, parsed, points, values, value_capacity) : error;
}

Error writeBitsSingleRequest(SlmpClient& client, const DeviceAddress& start, const bool* values, size_t count) {
    return client.writeBits(start, values, count);
}

Error writeBitsSingleRequest(SlmpClient& client, const char* start, const bool* values, size_t count) {
    const PlcProfile family = client.plcProfile();
    DeviceAddress parsed{PlcProfile::Unspecified, DeviceCode::M, 0U};
    const Error error = parseDeviceOnly(start, parsed, nullptr, &family);
    return error == Error::Ok ? writeBitsSingleRequest(client, parsed, values, count) : error;
}

Error readTyped(SlmpClient& client, const char* device, const char* dtype, Value& out) {
    if (client.isBusy()) return Error::Busy;
    PlcProfile family = PlcProfile::Unspecified;
    const Error err = clientPlcProfile(client, family);
    if (err != Error::Ok) return err;
    return readTypedImpl(client, &family, device, dtype, out);
}

static Error readAddressSpecValue(SlmpClient& client, const AddressSpec& spec, Value& out) {
    if (spec.bit_index >= 0) {
        uint16_t word = 0U;
        const Error err = client.readOneWord(spec.device, word);
        if (err != Error::Ok) return err;
        out = Value::bitValue(((word >> spec.bit_index) & 1U) != 0U);
        return Error::Ok;
    }

    LongReadAccess long_read{};
    if (getLongReadAccess(spec.device.code(), long_read)) {
        if (long_read.base_code == DeviceCode::LCN && long_read.role == LongReadRole::Current) {
            uint32_t raw = 0UL;
            const Error err = readRandomDwordScalar(client, spec.device, raw);
            if (err != Error::Ok) return err;
            out = decodeDwordValue(raw, spec.type);
            return Error::Ok;
        }
        if (isLongCounterStateDevice(spec.device.code())) {
            bool value = false;
            const Error err = client.readOneBit(spec.device, value);
            if (err != Error::Ok) return err;
            out = Value::bitValue(value);
            return Error::Ok;
        }
        LongTimerResult raw{};
        const Error err = readLongLikePoint(client, long_read, spec.device.number(), raw);
        if (err != Error::Ok) return err;
        out = decodeLongReadValue(raw, long_read, spec.type);
        return Error::Ok;
    }

    if (spec.type == ValueType::Bit) {
        bool value = false;
        const Error err = client.readOneBit(spec.device, value);
        if (err != Error::Ok) return err;
        out = Value::bitValue(value);
        return Error::Ok;
    }

    if (valueTypeUsesDword(spec.type)) {
        uint32_t raw = 0UL;
        const Error err = isRandomDwordScalarDevice(spec.device.code())
            ? readRandomDwordScalar(client, spec.device, raw)
            : client.readOneDWord(spec.device, raw);
        if (err != Error::Ok) return err;
        out = decodeDwordValue(raw, spec.type);
        return Error::Ok;
    }

    uint16_t raw = 0U;
    const Error err = client.readOneWord(spec.device, raw);
    if (err != Error::Ok) return err;
    out = decodeWordValue(raw, spec.type);
    return Error::Ok;
}

static Error readTypedImpl(SlmpClient& client, const PlcProfile* family, const char* device, const char* dtype, Value& out) {
    if (device == nullptr || dtype == nullptr) return Error::InvalidArgument;
    const std::string address = trimAscii(device);
    const std::string suffix = trimAscii(dtype);
    if (address.empty() || suffix.empty()) return Error::InvalidArgument;

    AddressSpec spec{};
    const std::string merged = address + ":" + suffix;
    Error err = parseAddressSpecImpl(merged.c_str(), family, spec);
    if (err != Error::Ok) return err;
    if (spec.bit_index >= 0) return Error::InvalidArgument;

    return readAddressSpecValue(client, spec, out);
}

Error readTyped(SlmpClient& client, const char* address, Value& out) {
    if (client.isBusy()) return Error::Busy;
    PlcProfile family = PlcProfile::Unspecified;
    const Error err = clientPlcProfile(client, family);
    if (err != Error::Ok) return err;
    return readTypedImpl(client, &family, address, out);
}

static Error readTypedImpl(SlmpClient& client, const PlcProfile* family, const char* address, Value& out) {
    AddressSpec spec{};
    Error err = parseAddressSpecImpl(address, family, spec);
    if (err != Error::Ok) return err;

    return readAddressSpecValue(client, spec, out);
}

Error writeBitInWord(SlmpClient& client, const char* device, int bit_index, bool value) {
    if (client.isBusy()) return Error::Busy;
    PlcProfile family = PlcProfile::Unspecified;
    const Error err = clientPlcProfile(client, family);
    if (err != Error::Ok) return err;
    return writeBitInWordImpl(client, &family, device, bit_index, value);
}

BitInWordWriteOperation::~BitInWordWriteOperation() {
    if (isBusy()) cancel();
}

Error BitInWordWriteOperation::begin(
    SlmpClient& client,
    const char* device,
    int bit_index,
    bool value,
    uint32_t now_ms) {
    if (isBusy() || client.isBusy()) return Error::Busy;
    if (device == nullptr || bit_index < 0 || bit_index > 15) return Error::InvalidArgument;
    PlcProfile family = PlcProfile::Unspecified;
    Error error = clientPlcProfile(client, family);
    if (error != Error::Ok) return error;
    const DeviceMeta* meta = nullptr;
    DeviceAddress parsed{PlcProfile::Unspecified, DeviceCode::D, 0U};
    error = parseDeviceOnly(device, parsed, &meta, &family);
    if (error != Error::Ok || isBitDeviceCode(meta->code)) return Error::InvalidArgument;
    error = detail::SlmpClientAccess::validateWordReadWriteAdmission(client, parsed);
    if (error != Error::Ok) return error;
    device_ = parsed;
    return start(client, Route::Direct, bit_index, value, now_ms);
}

Error BitInWordWriteOperation::beginModuleBuf(
    SlmpClient& client,
    uint16_t slot,
    bool use_hg,
    uint32_t dev_no,
    int bit_index,
    bool value,
    uint32_t now_ms) {
    if (isBusy() || client.isBusy()) return Error::Busy;
    if (bit_index < 0 || bit_index > 15) return Error::InvalidArgument;
    const Error error = detail::SlmpClientAccess::validateModuleBufWordReadWriteAdmission(
        client, slot, use_hg, dev_no);
    if (error != Error::Ok) return error;
    slot_ = slot;
    use_hg_ = use_hg;
    route_device_no_ = dev_no;
    return start(client, Route::ModuleBuf, bit_index, value, now_ms);
}

Error BitInWordWriteOperation::beginLinkDirect(
    SlmpClient& client,
    uint8_t j_net,
    DeviceCode code,
    uint32_t dev_no,
    int bit_index,
    bool value,
    uint32_t now_ms) {
    if (isBusy() || client.isBusy()) return Error::Busy;
    if (bit_index < 0 || bit_index > 15) return Error::InvalidArgument;
    const Error error = detail::SlmpClientAccess::validateLinkDirectWordReadWriteAdmission(
        client, j_net, code, dev_no);
    if (error != Error::Ok) return error;
    j_net_ = j_net;
    device_ = DeviceAddress{client.plcProfile(), code, dev_no};
    route_device_no_ = dev_no;
    return start(client, Route::LinkDirect, bit_index, value, now_ms);
}

Error BitInWordWriteOperation::start(
    SlmpClient& client,
    Route route,
    int bit_index,
    bool value,
    uint32_t now_ms) {
    Error error = detail::SlmpClientAccess::beginCompoundDeadline(client, now_ms);
    if (error != Error::Ok) return error;
    client_ = &client;
    route_ = route;
    word_ = 0U;
    bit_index_ = bit_index;
    value_ = value;
    result_ = Error::Busy;
    switch (route_) {
        case Route::Direct:
            error = client.beginReadWords(device_, 1U, &word_, 1U, now_ms);
            break;
        case Route::ModuleBuf:
            error = client.beginReadWordsModuleBuf(
                slot_, use_hg_, route_device_no_, 1U, &word_, 1U, now_ms);
            break;
        case Route::LinkDirect:
            error = client.beginReadWordsLinkDirect(
                j_net_, device_.code(), route_device_no_, 1U, &word_, 1U, now_ms);
            break;
    }
    if (error != Error::Ok) {
        finish(error);
        return error;
    }
    state_ = State::Reading;
    return Error::Ok;
}

void BitInWordWriteOperation::update(uint32_t now_ms) {
    if (!isBusy() || client_ == nullptr) return;
    client_->update(now_ms);
    if (client_->isBusy()) return;
    const Error request_result = client_->lastError();
    if (request_result != Error::Ok) {
        finish(request_result);
        return;
    }
    if (state_ == State::Reading) {
        const uint16_t mask = static_cast<uint16_t>(1U << bit_index_);
        word_ = value_ ? static_cast<uint16_t>(word_ | mask)
                       : static_cast<uint16_t>(word_ & static_cast<uint16_t>(~mask));
        Error error = Error::InvalidArgument;
        switch (route_) {
            case Route::Direct:
                error = client_->beginWriteWords(device_, &word_, 1U, now_ms);
                break;
            case Route::ModuleBuf:
                error = client_->beginWriteWordsModuleBuf(
                    slot_, use_hg_, route_device_no_, &word_, 1U, now_ms);
                break;
            case Route::LinkDirect:
                error = client_->beginWriteWordsLinkDirect(
                    j_net_, device_.code(), route_device_no_, &word_, 1U, now_ms);
                break;
        }
        if (error != Error::Ok) {
            finish(error);
            return;
        }
        state_ = State::Writing;
        return;
    }
    finish(Error::Ok);
}

void BitInWordWriteOperation::cancel() {
    if (!isBusy() || client_ == nullptr) return;
    client_->close();
    finish(client_->lastError());
}

bool BitInWordWriteOperation::isBusy() const {
    return state_ == State::Reading || state_ == State::Writing;
}

Error BitInWordWriteOperation::result() const {
    return isBusy() ? Error::Busy : result_;
}

void BitInWordWriteOperation::finish(Error result) {
    if (client_ != nullptr) detail::SlmpClientAccess::endCompoundDeadline(*client_);
    result_ = result;
    state_ = State::Complete;
}

static Error writeBitInWordImpl(SlmpClient& client, const PlcProfile* family, const char* device, int bit_index, bool value) {
    if (device == nullptr || bit_index < 0 || bit_index > 15) return Error::InvalidArgument;
    DeviceAddress base{PlcProfile::Unspecified, DeviceCode::D, 0U};
    const DeviceMeta* meta = nullptr;
    Error err = parseDeviceOnly(device, base, &meta, family);
    if (err != Error::Ok) return err;
    if (isBitDeviceCode(meta->code)) return Error::InvalidArgument;
    err = detail::SlmpClientAccess::validateWordReadWriteAdmission(client, base);
    if (err != Error::Ok) return err;
    err = detail::SlmpClientAccess::beginCompoundDeadlineNow(client);
    if (err != Error::Ok) return err;
    uint16_t word = 0U;
    err = client.readOneWord(base, word);
    if (err == Error::Ok) {
        if (value) word = static_cast<uint16_t>(word | (1U << bit_index));
        else word = static_cast<uint16_t>(word & ~(1U << bit_index));
        err = client.writeOneWord(base, word);
    }
    detail::SlmpClientAccess::endCompoundDeadline(client);
    return err;
}

Error writeBitInWordModuleBuf(
    SlmpClient& client,
    uint16_t slot,
    bool use_hg,
    uint32_t dev_no,
    int bit_index,
    bool value) {
    if (client.isBusy()) return Error::Busy;
    if (bit_index < 0 || bit_index > 15) return Error::InvalidArgument;
    Error error = detail::SlmpClientAccess::validateModuleBufWordReadWriteAdmission(
        client, slot, use_hg, dev_no);
    if (error != Error::Ok) return error;
    error = detail::SlmpClientAccess::beginCompoundDeadlineNow(client);
    if (error != Error::Ok) return error;
    uint16_t word = 0U;
    error = client.readWordsModuleBuf(slot, use_hg, dev_no, 1U, &word, 1U);
    if (error == Error::Ok) {
        const uint16_t mask = static_cast<uint16_t>(1U << bit_index);
        word = value ? static_cast<uint16_t>(word | mask)
                     : static_cast<uint16_t>(word & static_cast<uint16_t>(~mask));
        error = client.writeWordsModuleBuf(slot, use_hg, dev_no, &word, 1U);
    }
    detail::SlmpClientAccess::endCompoundDeadline(client);
    return error;
}

Error writeBitInWordLinkDirect(
    SlmpClient& client,
    uint8_t j_net,
    DeviceCode code,
    uint32_t dev_no,
    int bit_index,
    bool value) {
    if (client.isBusy()) return Error::Busy;
    if (bit_index < 0 || bit_index > 15) return Error::InvalidArgument;
    Error error = detail::SlmpClientAccess::validateLinkDirectWordReadWriteAdmission(
        client, j_net, code, dev_no);
    if (error != Error::Ok) return error;
    error = detail::SlmpClientAccess::beginCompoundDeadlineNow(client);
    if (error != Error::Ok) return error;
    uint16_t word = 0U;
    error = client.readWordsLinkDirect(j_net, code, dev_no, 1U, &word, 1U);
    if (error == Error::Ok) {
        const uint16_t mask = static_cast<uint16_t>(1U << bit_index);
        word = value ? static_cast<uint16_t>(word | mask)
                     : static_cast<uint16_t>(word & static_cast<uint16_t>(~mask));
        error = client.writeWordsLinkDirect(j_net, code, dev_no, &word, 1U);
    }
    detail::SlmpClientAccess::endCompoundDeadline(client);
    return error;
}

Error writeTyped(SlmpClient& client, const char* device, const char* dtype, const Value& value) {
    if (client.isBusy()) return Error::Busy;
    PlcProfile family = PlcProfile::Unspecified;
    const Error err = clientPlcProfile(client, family);
    if (err != Error::Ok) return err;
    return writeTypedImpl(client, &family, device, dtype, value);
}

static Error writeTypedImpl(SlmpClient& client, const PlcProfile* family, const char* device, const char* dtype, const Value& value) {
    if (device == nullptr || dtype == nullptr) return Error::InvalidArgument;
    const std::string merged = trimAscii(device) + ":" + trimAscii(dtype);
    AddressSpec spec{};
    Error err = parseAddressSpecImpl(merged.c_str(), family, spec);
    if (err != Error::Ok) return err;
    if (spec.bit_index >= 0 || spec.type != value.type) return Error::InvalidArgument;

    switch (resolveWriteRoute(spec)) {
        case WriteRoute::RandomBit: {
            const DeviceAddress devices[] = {spec.device};
            const bool values[] = {value.bit};
            return client.writeRandomBits(devices, values, 1);
        }
        case WriteRoute::Bit:
            return client.writeOneBit(spec.device, value.bit);
        case WriteRoute::RandomDword: {
            const DeviceAddress devices[] = {spec.device};
            const uint32_t values[] = {encodeDwordValue(value)};
            return client.writeRandomWords(nullptr, nullptr, 0, devices, values, 1);
        }
        case WriteRoute::Dword:
            return client.writeOneDWord(spec.device, encodeDwordValue(value));
        default:
            return client.writeOneWord(spec.device, encodeWordValue(value));
    }
}

Error writeTyped(SlmpClient& client, const char* address, const Value& value) {
    if (client.isBusy()) return Error::Busy;
    PlcProfile family = PlcProfile::Unspecified;
    const Error err = clientPlcProfile(client, family);
    if (err != Error::Ok) return err;
    return writeTypedImpl(client, &family, address, value);
}

static Error writeTypedImpl(SlmpClient& client, const PlcProfile* family, const char* address, const Value& value) {
    AddressSpec spec{};
    Error err = parseAddressSpecImpl(address, family, spec);
    if (err != Error::Ok) return err;
    if (spec.bit_index >= 0) {
        if (value.type != ValueType::Bit) return Error::InvalidArgument;
        const std::string base_device = trimAscii(address).substr(0, trimAscii(address).find('.'));
        return writeBitInWord(client, base_device.c_str(), spec.bit_index, value.bit);
    }
    if (spec.type != value.type) return Error::InvalidArgument;
    switch (resolveWriteRoute(spec)) {
        case WriteRoute::RandomBit: {
            const DeviceAddress devices[] = {spec.device};
            const bool values[] = {value.bit};
            return client.writeRandomBits(devices, values, 1);
        }
        case WriteRoute::Bit:
            return client.writeOneBit(spec.device, value.bit);
        case WriteRoute::RandomDword: {
            const DeviceAddress devices[] = {spec.device};
            const uint32_t values[] = {encodeDwordValue(value)};
            return client.writeRandomWords(nullptr, nullptr, 0, devices, values, 1);
        }
        case WriteRoute::Dword:
            return client.writeOneDWord(spec.device, encodeDwordValue(value));
        default:
            return client.writeOneWord(spec.device, encodeWordValue(value));
    }
}

static Error compileReadPlanImpl(const std::vector<std::string>& addresses, const PlcProfile* family, ReadPlan& out) {
    if (family == nullptr || !isSpecifiedPlcProfile(*family)) return Error::InvalidArgument;
    if (addresses.empty()) return Error::InvalidArgument;
    ReadPlan compiled;
    compiled.profile = *family;
    compiled.entries.reserve(addresses.size());
    size_t batch_limit = 0U;
    if (!randomReadBatchLimit(
            *family,
            plcProfileDefaultsImpl(*family).compatibility_mode,
            batch_limit)) {
        return Error::InvalidArgument;
    }
    const auto append_unique_device = [&compiled, batch_limit](
        std::vector<DeviceAddress>& devices,
        const DeviceAddress& device) -> Error {
        if (containsDevice(devices, device)) return Error::Ok;
        if (compiled.word_devices.size() + compiled.dword_devices.size() >= batch_limit) {
            return Error::InvalidArgument;
        }
        devices.push_back(device);
        return Error::Ok;
    };

    for (size_t i = 0; i < addresses.size(); ++i) {
        AddressSpec spec{};
        Error err = parseAddressSpecImpl(addresses[i].c_str(), family, spec);
        if (err != Error::Ok) return err;

        const DeviceMeta* meta = nullptr;
        DeviceAddress verified{PlcProfile::Unspecified, DeviceCode::D, 0U};
        err = parseDeviceOnly(addresses[i].find('.') != std::string::npos
                ? addresses[i].substr(0, addresses[i].find('.')).c_str()
                : addresses[i].find(':') != std::string::npos
                    ? addresses[i].substr(0, addresses[i].find(':')).c_str()
                    : addresses[i].c_str(),
            verified,
            &meta,
            family);
        if (err != Error::Ok) return err;

        BatchKind kind = BatchKind::None;
        AddressSpec plan_spec = spec;
        LongReadAccess long_read{};
        if (spec.bit_index >= 0) {
            if (meta->batchable_word) {
                kind = BatchKind::BitInWord;
                err = append_unique_device(compiled.word_devices, spec.device);
                if (err != Error::Ok) return err;
            }
        } else if (getLongReadAccess(spec.device.code(), long_read) &&
                   !isRandomDwordScalarDevice(spec.device.code())) {
            return Error::InvalidArgument;
        } else if (isBitDeviceCode(meta->code) && spec.type == ValueType::Bit) {
            DeviceAddress word_device{spec.device.profile(), DeviceCode::D, 0U};
            int bit_index = -1;
            if (plainBitWordRead(spec.device, word_device, bit_index)) {
                kind = BatchKind::BitInWord;
                plan_spec.device = word_device;
                plan_spec.bit_index = bit_index;
                err = append_unique_device(compiled.word_devices, word_device);
                if (err != Error::Ok) return err;
            }
        } else if (isWordDeviceCode(meta->code) && meta->batchable_word) {
            if (valueTypeUsesDword(spec.type)) {
                kind = BatchKind::Dword;
                err = append_unique_device(compiled.dword_devices, spec.device);
                if (err != Error::Ok) return err;
            } else {
                kind = BatchKind::Word;
                err = append_unique_device(compiled.word_devices, spec.device);
                if (err != Error::Ok) return err;
            }
        }
        if (kind == BatchKind::None) return Error::InvalidArgument;

        ReadPlanEntry entry;
        entry.address = addresses[i];
        entry.spec = plan_spec;
        entry.kind = kind;
        compiled.entries.push_back(std::move(entry));
    }
    out = std::move(compiled);
    return Error::Ok;
}

Error compileReadPlan(const std::vector<std::string>& addresses, PlcProfile family, ReadPlan& out) {
    if (!isSpecifiedPlcProfile(family)) return Error::InvalidArgument;
    return compileReadPlanImpl(addresses, &family, out);
}

static Error validatePreparedReadPlan(
    const ReadPlan& plan,
    PlcProfile family,
    std::vector<size_t>& value_indexes) {
    if (plan.profile != family || plan.entries.empty()) return Error::InvalidArgument;
    const CompatibilityMode mode = plcProfileDefaultsImpl(family).compatibility_mode;
    const size_t total_devices = plan.word_devices.size() + plan.dword_devices.size();
    size_t batch_limit = 0U;
    if (!randomReadBatchLimit(family, mode, batch_limit) ||
        total_devices == 0U || total_devices > batch_limit ||
        plan.word_devices.size() > 0xFFU || plan.dword_devices.size() > 0xFFU) {
        return Error::InvalidArgument;
    }
    const uint64_t maximum_device_number =
        mode == CompatibilityMode::Legacy ? 0xFFFFFFULL : 0xFFFFFFFFULL;
    const auto validate_batch = [family, maximum_device_number](
        const std::vector<DeviceAddress>& devices,
        bool dword) -> Error {
        for (const DeviceAddress& device : devices) {
            const DeviceMeta* meta = findDeviceMetaByCode(device.code());
            if (meta == nullptr || device.profile() != family ||
                !isDeviceSupportedForPlcProfile(*meta, &family) ||
                (!meta->batchable_word &&
                 !(dword == false && isPlainBitWordBatchable(device.code())))) {
                return Error::InvalidArgument;
            }
            if (dword && !isWordDeviceCode(device.code())) return Error::InvalidArgument;
            LongReadAccess long_read{};
            if (getLongReadAccess(device.code(), long_read) &&
                !isRandomDwordScalarDevice(device.code())) {
                return Error::InvalidArgument;
            }
            if (!dword && isRandomDwordScalarDevice(device.code())) {
                return Error::InvalidArgument;
            }
            const uint64_t consumed_points = dword && !isRandomDwordScalarDevice(device.code())
                ? 2U
                : 1U;
            const uint64_t start = static_cast<uint64_t>(device.number());
            if (start > maximum_device_number ||
                consumed_points - 1U > maximum_device_number - start) {
                return Error::InvalidArgument;
            }
        }
        return Error::Ok;
    };
    if (validate_batch(plan.word_devices, false) != Error::Ok ||
        validate_batch(plan.dword_devices, true) != Error::Ok) {
        return Error::InvalidArgument;
    }
    value_indexes.clear();
    value_indexes.reserve(plan.entries.size());
    for (size_t i = 0; i < plan.entries.size(); ++i) {
        const ReadPlanEntry& entry = plan.entries[i];
        const DeviceMeta* meta = findDeviceMetaByCode(entry.spec.device.code());
        LongReadAccess long_read{};
        if (meta == nullptr || entry.spec.device.profile() != family ||
            (getLongReadAccess(entry.spec.device.code(), long_read) &&
             !isRandomDwordScalarDevice(entry.spec.device.code()))) {
            return Error::InvalidArgument;
        }
        const std::vector<DeviceAddress>* batch = nullptr;
        switch (entry.kind) {
            case BatchKind::Word:
                if (!isWordDeviceCode(entry.spec.device.code()) || !meta->batchable_word ||
                    entry.spec.bit_index != -1 ||
                    (entry.spec.type != ValueType::U16 && entry.spec.type != ValueType::S16)) {
                    return Error::InvalidArgument;
                }
                batch = &plan.word_devices;
                break;
            case BatchKind::Dword:
                if (!isWordDeviceCode(entry.spec.device.code()) || !meta->batchable_word ||
                    entry.spec.bit_index != -1 || !valueTypeUsesDword(entry.spec.type)) {
                    return Error::InvalidArgument;
                }
                batch = &plan.dword_devices;
                break;
            case BatchKind::BitInWord:
                if (entry.spec.type != ValueType::Bit || entry.spec.bit_index < 0 ||
                    entry.spec.bit_index > 15 ||
                    (!meta->batchable_word && !isPlainBitWordBatchable(entry.spec.device.code()))) {
                    return Error::InvalidArgument;
                }
                batch = &plan.word_devices;
                break;
            case BatchKind::None:
            default:
                return Error::InvalidArgument;
        }
        const uint64_t expected_key = deviceKey(entry.spec.device);
        size_t found_index = batch->size();
        for (size_t j = 0; j < batch->size(); ++j) {
            if (deviceKey((*batch)[j]) == expected_key) {
                found_index = j;
                break;
            }
        }
        if (found_index == batch->size()) return Error::InvalidArgument;
        value_indexes.push_back(found_index);
    }
    return Error::Ok;
}

static void appendPreparedDevice(
    std::vector<uint8_t>& payload,
    const DeviceAddress& device,
    CompatibilityMode mode) {
    const uint32_t number = device.number();
    payload.push_back(static_cast<uint8_t>(number & 0xFFU));
    payload.push_back(static_cast<uint8_t>((number >> 8U) & 0xFFU));
    payload.push_back(static_cast<uint8_t>((number >> 16U) & 0xFFU));
    if (mode == CompatibilityMode::Legacy) {
        payload.push_back(static_cast<uint8_t>(static_cast<uint16_t>(device.code()) & 0xFFU));
        return;
    }
    payload.push_back(static_cast<uint8_t>((number >> 24U) & 0xFFU));
    const uint16_t code = static_cast<uint16_t>(device.code());
    payload.push_back(static_cast<uint8_t>(code & 0xFFU));
    payload.push_back(static_cast<uint8_t>((code >> 8U) & 0xFFU));
}

Error readNamed(SlmpClient& client, const std::vector<std::string>& addresses, Snapshot& out) {
    if (client.isBusy()) return Error::Busy;
    PlcProfile family = PlcProfile::Unspecified;
    Error err = clientPlcProfile(client, family);
    if (err != Error::Ok) return err;
    ReadPlan plan;
    err = compileReadPlanImpl(addresses, &family, plan);
    if (err != Error::Ok) return err;
    return readNamed(client, plan, out);
}

Error readNamed(SlmpClient& client, const ReadPlan& plan, Snapshot& out) {
    if (client.isBusy()) return Error::Busy;
    PlcProfile family = PlcProfile::Unspecified;
    const Error profile_error = clientPlcProfile(client, family);
    if (profile_error != Error::Ok) return profile_error;
    if (plan.profile != family) return Error::InvalidArgument;
    if (plan.entries.empty()) return Error::InvalidArgument;
    for (size_t i = 0; i < plan.entries.size(); ++i) {
        const ReadPlanEntry& entry = plan.entries[i];
        const DeviceMeta* meta = findDeviceMetaByCode(entry.spec.device.code());
        LongReadAccess long_read{};
        if (meta == nullptr || entry.spec.device.profile() != family ||
            (getLongReadAccess(entry.spec.device.code(), long_read) &&
             !isRandomDwordScalarDevice(entry.spec.device.code()))) {
            return Error::InvalidArgument;
        }
        const std::vector<DeviceAddress>* batch = nullptr;
        switch (entry.kind) {
            case BatchKind::Word:
                if (!isWordDeviceCode(entry.spec.device.code()) || !meta->batchable_word ||
                    entry.spec.bit_index != -1 ||
                    (entry.spec.type != ValueType::U16 && entry.spec.type != ValueType::S16)) {
                    return Error::InvalidArgument;
                }
                batch = &plan.word_devices;
                break;
            case BatchKind::Dword:
                if (!isWordDeviceCode(entry.spec.device.code()) || !meta->batchable_word ||
                    entry.spec.bit_index != -1 || !valueTypeUsesDword(entry.spec.type)) {
                    return Error::InvalidArgument;
                }
                batch = &plan.dword_devices;
                break;
            case BatchKind::BitInWord:
                if (entry.spec.type != ValueType::Bit || entry.spec.bit_index < 0 ||
                    entry.spec.bit_index > 15 ||
                    (!meta->batchable_word && !isPlainBitWordBatchable(entry.spec.device.code()))) {
                    return Error::InvalidArgument;
                }
                batch = &plan.word_devices;
                break;
            case BatchKind::None:
            default:
                return Error::InvalidArgument;
        }
        const uint64_t expected_key = deviceKey(entry.spec.device);
        bool found = false;
        for (size_t j = 0; j < batch->size(); ++j) {
            if (deviceKey((*batch)[j]) == expected_key) {
                found = true;
                break;
            }
        }
        if (!found) return Error::InvalidArgument;
    }

    out.clear();
    out.reserve(plan.entries.size());

    std::unordered_map<uint64_t, uint16_t> word_values;
    std::unordered_map<uint64_t, uint32_t> dword_values;
    Error err = readRandomMaps(client, plan.word_devices, plan.dword_devices, word_values, dword_values);
    if (err != Error::Ok) return err;

    for (size_t i = 0; i < plan.entries.size(); ++i) {
        const ReadPlanEntry& entry = plan.entries[i];
        NamedValue item;
        item.address = entry.address;

        switch (entry.kind) {
            case BatchKind::Word: {
                const auto found = word_values.find(deviceKey(entry.spec.device));
                if (found == word_values.end()) return Error::InvalidArgument;
                item.value = decodeWordValue(found->second, entry.spec.type);
                break;
            }
            case BatchKind::BitInWord: {
                const auto found = word_values.find(deviceKey(entry.spec.device));
                if (found == word_values.end()) return Error::InvalidArgument;
                const uint16_t word = found->second;
                item.value = Value::bitValue(((word >> entry.spec.bit_index) & 1U) != 0U);
                break;
            }
            case BatchKind::Dword: {
                const auto found = dword_values.find(deviceKey(entry.spec.device));
                if (found == dword_values.end()) return Error::InvalidArgument;
                item.value = decodeDwordValue(found->second, entry.spec.type);
                break;
            }
            case BatchKind::None:
            default:
                return Error::InvalidArgument;
        }

        out.push_back(item);
    }

    return Error::Ok;
}

Error writeNamed(SlmpClient& client, const Snapshot& updates) {
    if (client.isBusy()) return Error::Busy;
    PlcProfile family = PlcProfile::Unspecified;
    const Error profile_error = clientPlcProfile(client, family);
    if (profile_error != Error::Ok) return profile_error;

    if (updates.empty()) return Error::InvalidArgument;
    std::vector<DeviceAddress> word_devices;
    std::vector<uint16_t> word_values;
    std::vector<DeviceAddress> dword_devices;
    std::vector<uint32_t> dword_values;
    std::vector<DeviceAddress> bit_devices;
    std::unique_ptr<bool[]> bit_values(new bool[updates.size()]);
    size_t bit_count = 0U;

    for (size_t i = 0; i < updates.size(); ++i) {
        AddressSpec spec{};
        const Error err = parseAddressSpecImpl(updates[i].address.c_str(), &family, spec);
        if (err != Error::Ok) return err;
        if (spec.bit_index >= 0 || spec.type != updates[i].value.type) return Error::InvalidArgument;
        (void)resolveWriteRoute(spec);

        if (spec.type == ValueType::Bit) {
            bit_devices.push_back(spec.device);
            bit_values[bit_count++] = updates[i].value.bit;
        } else if (valueTypeUsesDword(spec.type)) {
            dword_devices.push_back(spec.device);
            dword_values.push_back(encodeDwordValue(updates[i].value));
        } else {
            word_devices.push_back(spec.device);
            word_values.push_back(encodeWordValue(updates[i].value));
        }
    }

    if (bit_count != 0U && (!word_devices.empty() || !dword_devices.empty())) {
        return Error::InvalidArgument;
    }
    if (bit_count != 0U) {
        return client.writeRandomBits(bit_devices.data(), bit_values.get(), bit_count);
    }
    return client.writeRandomWords(
        word_devices.empty() ? nullptr : word_devices.data(),
        word_values.empty() ? nullptr : word_values.data(),
        word_devices.size(),
        dword_devices.empty() ? nullptr : dword_devices.data(),
        dword_values.empty() ? nullptr : dword_values.data(),
        dword_devices.size());
}

Poller::Poller(const ReadPlan& plan) {
    (void)prepare(plan);
}

Error Poller::prepare(const ReadPlan& plan) {
    if (!isSpecifiedPlcProfile(plan.profile)) return Error::InvalidArgument;
    std::vector<size_t> value_indexes;
    Error error = validatePreparedReadPlan(plan, plan.profile, value_indexes);
    if (error != Error::Ok) return error;

    const PlcProfileDefaults defaults = plcProfileDefaultsImpl(plan.profile);
    const size_t spec_size = defaults.compatibility_mode == CompatibilityMode::Legacy ? 4U : 6U;
    std::vector<uint8_t> payload;
    payload.reserve(2U + (plan.word_devices.size() + plan.dword_devices.size()) * spec_size);
    payload.push_back(static_cast<uint8_t>(plan.word_devices.size()));
    payload.push_back(static_cast<uint8_t>(plan.dword_devices.size()));
    for (const DeviceAddress& device : plan.word_devices) {
        appendPreparedDevice(payload, device, defaults.compatibility_mode);
    }
    for (const DeviceAddress& device : plan.dword_devices) {
        appendPreparedDevice(payload, device, defaults.compatibility_mode);
    }

    plan_ = plan;
    prepared_payload_ = std::move(payload);
    prepared_value_indexes_ = std::move(value_indexes);
    prepared_word_values_.assign(plan.word_devices.size(), 0U);
    prepared_dword_values_.assign(plan.dword_devices.size(), 0U);
    prepared_frame_type_ = defaults.frame_type;
    prepared_compatibility_mode_ = defaults.compatibility_mode;
    bound_client_ = nullptr;
    prepared_ = true;
    return Error::Ok;
}

Error Poller::compile(const std::vector<std::string>& addresses, PlcProfile family) {
    if (!isSpecifiedPlcProfile(family)) return Error::InvalidArgument;
    ReadPlan compiled;
    const Error error = compileReadPlanImpl(addresses, &family, compiled);
    if (error != Error::Ok) return error;
    return prepare(compiled);
}

Error Poller::readOnce(SlmpClient& client, Snapshot& out) const {
    if (client.isBusy()) return Error::Busy;
    if (!prepared_ || client.plcProfile() != plan_.profile ||
        client.frameType() != prepared_frame_type_ ||
        client.compatibilityMode() != prepared_compatibility_mode_) {
        return Error::InvalidArgument;
    }
    if (bound_client_ != nullptr && bound_client_ != &client) {
        return Error::InvalidArgument;
    }
    bound_client_ = &client;
    Error error = detail::SlmpClientAccess::readRandomPrepared(
        client,
        prepared_payload_.data(),
        prepared_payload_.size(),
        prepared_word_values_.empty() ? nullptr : prepared_word_values_.data(),
        prepared_word_values_.size(),
        prepared_dword_values_.empty() ? nullptr : prepared_dword_values_.data(),
        prepared_dword_values_.size());
    if (error != Error::Ok) {
        out.clear();
        return error;
    }

    bool output_layout_matches = out.size() == plan_.entries.size();
    if (output_layout_matches) {
        for (size_t i = 0; i < plan_.entries.size(); ++i) {
            if (out[i].address != plan_.entries[i].address) {
                output_layout_matches = false;
                break;
            }
        }
    }
    if (!output_layout_matches) {
        Snapshot prepared_output;
        prepared_output.reserve(plan_.entries.size());
        for (const ReadPlanEntry& entry : plan_.entries) {
            NamedValue item;
            item.address = entry.address;
            prepared_output.push_back(std::move(item));
        }
        out = std::move(prepared_output);
    }

    for (size_t i = 0; i < plan_.entries.size(); ++i) {
        const ReadPlanEntry& entry = plan_.entries[i];
        const size_t value_index = prepared_value_indexes_[i];
        switch (entry.kind) {
            case BatchKind::Word:
                out[i].value = decodeWordValue(prepared_word_values_[value_index], entry.spec.type);
                break;
            case BatchKind::BitInWord: {
                const uint16_t word = prepared_word_values_[value_index];
                out[i].value = Value::bitValue(((word >> entry.spec.bit_index) & 1U) != 0U);
                break;
            }
            case BatchKind::Dword:
                out[i].value = decodeDwordValue(prepared_dword_values_[value_index], entry.spec.type);
                break;
            case BatchKind::None:
            default:
                return Error::InvalidArgument;
        }
    }
    return Error::Ok;
}

}  // namespace highlevel
}  // namespace slmp

#endif
