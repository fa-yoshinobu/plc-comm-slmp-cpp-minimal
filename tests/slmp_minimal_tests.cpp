// The test runner uses assert() as its check primitive. Keep it active even
// when a Release CMake configuration defines NDEBUG; otherwise test calls with
// side effects would be compiled out and the run would not validate anything.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdint.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "slmp_error_codes.h"
#include "slmp_high_level.h"
#include "slmp_minimal.h"
#include "slmp_utility.h"

namespace {

uint16_t readLe16(const uint8_t* data) {
    return static_cast<uint16_t>(data[0]) | (static_cast<uint16_t>(data[1]) << 8);
}

uint32_t readLe24(const uint8_t* data) {
    return static_cast<uint32_t>(data[0]) |
           (static_cast<uint32_t>(data[1]) << 8) |
           (static_cast<uint32_t>(data[2]) << 16);
}

uint32_t readLe32(const uint8_t* data) {
    return static_cast<uint32_t>(data[0]) |
           (static_cast<uint32_t>(data[1]) << 8) |
           (static_cast<uint32_t>(data[2]) << 16) |
           (static_cast<uint32_t>(data[3]) << 24);
}

std::string readTextFile(const char* path) {
    std::ifstream in(path, std::ios::binary);
    assert(in.good());
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void assertContains(const std::string& text, const char* needle) {
    assert(text.find(needle) != std::string::npos);
}

size_t countOccurrences(const std::string& text, const char* needle) {
    size_t count = 0U;
    size_t offset = 0U;
    const size_t needle_length = std::strlen(needle);
    assert(needle_length > 0U);
    while ((offset = text.find(needle, offset)) != std::string::npos) {
        ++count;
        offset += needle_length;
    }
    return count;
}

void assertProfileDisplayName(const std::string& json, const char* profile_id, slmp::highlevel::PlcProfile profile) {
    const std::string marker = std::string("\"") + profile_id + "\": {";
    const size_t marker_pos = json.find(marker);
    assert(marker_pos != std::string::npos);
    const size_t next_profile_pos = json.find("\n    \"", marker_pos + marker.size());
    const size_t block_end = next_profile_pos == std::string::npos ? json.size() : next_profile_pos;
    const std::string expected = std::string("\"display_name\": \"") +
                                 slmp::highlevel::plcProfileDisplayName(profile) + "\"";
    assert(json.find(expected, marker_pos) < block_end);
}

std::vector<std::string> extractProfileIds(const std::string& json) {
    const size_t profiles_key = json.find("\"profiles\": {");
    assert(profiles_key != std::string::npos);
    const size_t profiles_start = json.find('{', profiles_key);
    assert(profiles_start != std::string::npos);

    std::vector<std::string> profiles;
    int depth = 0;
    bool in_string = false;
    bool escaping = false;
    for (size_t i = profiles_start; i < json.size(); ++i) {
        const char ch = json[i];
        if (in_string) {
            if (escaping) {
                escaping = false;
            } else if (ch == '\\') {
                escaping = true;
            } else if (ch == '"') {
                in_string = false;
            }
            continue;
        }

        if (ch == '"') {
            if (depth == 1) {
                const size_t key_start = i + 1U;
                const size_t key_end = json.find('"', key_start);
                assert(key_end != std::string::npos);
                const size_t colon = json.find(':', key_end + 1U);
                assert(colon != std::string::npos);
                if (json.find_first_not_of(" \t\r\n", key_end + 1U) == colon) {
                    profiles.push_back(json.substr(key_start, key_end - key_start));
                }
                i = key_end;
            } else {
                in_string = true;
            }
        } else if (ch == '{') {
            ++depth;
        } else if (ch == '}') {
            --depth;
            if (depth == 0) break;
        }
    }
    return profiles;
}

void appendLe16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value & 0xFFU));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFFU));
}

void appendLe32(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value & 0xFFU));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFFU));
    out.push_back(static_cast<uint8_t>((value >> 16) & 0xFFU));
    out.push_back(static_cast<uint8_t>((value >> 24) & 0xFFU));
}

std::vector<uint8_t> makeWordPayload(const std::vector<uint16_t>& words) {
    std::vector<uint8_t> data;
    data.reserve(words.size() * 2U);
    for (size_t i = 0; i < words.size(); ++i) {
        appendLe16(data, words[i]);
    }
    return data;
}

std::vector<uint8_t> makeResponse(const std::vector<uint8_t>& request, uint16_t end_code, const std::vector<uint8_t>& data) {
    std::vector<uint8_t> out;
    out.reserve(15U + data.size());
    out.push_back(0xD4);
    out.push_back(0x00);
    out.push_back(request[2]);
    out.push_back(request[3]);
    out.push_back(0x00);
    out.push_back(0x00);
    out.push_back(request[6]);
    out.push_back(request[7]);
    out.push_back(request[8]);
    out.push_back(request[9]);
    out.push_back(request[10]);
    appendLe16(out, static_cast<uint16_t>(2U + data.size()));
    appendLe16(out, end_code);
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

std::vector<uint8_t> makeResponse3E(const std::vector<uint8_t>& request, uint16_t end_code, const std::vector<uint8_t>& data) {
    std::vector<uint8_t> out;
    out.reserve(11U + data.size());
    out.push_back(0xD0);
    out.push_back(0x00);
    out.push_back(request[2]);
    out.push_back(request[3]);
    out.push_back(request[4]);
    out.push_back(request[5]);
    out.push_back(request[6]);
    appendLe16(out, static_cast<uint16_t>(2U + data.size()));
    appendLe16(out, end_code);
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

std::vector<uint8_t> makeResponseForRequest(
    const std::vector<uint8_t>& request,
    uint16_t end_code,
    const std::vector<uint8_t>& data
) {
    assert(request.size() >= 2U);
    if (request[0] == 0x50U && request[1] == 0x00U) {
        return makeResponse3E(request, end_code, data);
    }
    assert(request[0] == 0x54U && request[1] == 0x00U);
    return makeResponse(request, end_code, data);
}

void driveAsyncUntilIdle(slmp::SlmpClient& plc, uint32_t now_ms, int max_steps = 32) {
    for (int i = 0; i < max_steps && plc.isBusy(); ++i) {
        plc.update(now_ms);
    }
    assert(!plc.isBusy());
}

class TransportWithoutCooperativeWait final : public slmp::ITransport {
  public:
    bool connect(const char*, uint16_t) override { return false; }
    void close() override {}
    bool connected() const override { return false; }
    size_t maximumRequestFrameSize() const override { return static_cast<size_t>(-1); }
    bool writeAll(const uint8_t*, size_t) override { return false; }
    bool readExact(uint8_t*, size_t, uint32_t) override { return false; }
    size_t write(const uint8_t*, size_t) override { return 0U; }
    size_t read(uint8_t*, size_t) override { return 0U; }
    size_t available() override { return 0U; }
    bool currentDatagramBytesRemaining(size_t& bytes) const override {
        (void)bytes;
        return false;
    }
};

static_assert(
    std::is_abstract<TransportWithoutCooperativeWait>::value,
    "ITransport implementations must provide cooperativeWait"
);

class MockTransport : public slmp::ITransport {
  public:
    bool connect(const char* host, uint16_t port) override {
        ++connect_calls_;
        if (!connect_results_.empty()) {
            connected_ = connect_results_.front();
            connect_results_.pop_front();
            return connected_;
        }
        connected_ = (host != nullptr && port != 0U);
        return connected_;
    }

    void close() override {
        ++close_calls_;
        connected_ = false;
    }

    bool connected() const override {
        ++connected_calls_;
        return connected_ && connected_calls_ <= connected_true_call_limit_;
    }

    size_t maximumRequestFrameSize() const override {
        return maximum_request_frame_size_;
    }

    bool writeAll(const uint8_t* data, size_t length) override {
        ++write_all_calls_;
        if (fail_next_write_) {
            fail_next_write_ = false;
            connected_ = false;
            return false;
        }
        last_write_.assign(data, data + length);
        write_history_.push_back(last_write_);
        return true;
    }

    bool readExact(uint8_t* data, size_t length, uint32_t) override {
        ++read_exact_calls_;
        normalizeQueuedResponses();
        if (fail_next_read_) {
            fail_next_read_ = false;
            connected_ = false;
            return false;
        }
        if (queued_responses_.empty() || read_offset_ + length > queued_responses_.front().size()) {
            return false;
        }
        memcpy(data, queued_responses_.front().data() + read_offset_, length);
        read_offset_ += length;
        normalizeQueuedResponses();
        return true;
    }

    size_t write(const uint8_t* data, size_t length) override {
        ++write_calls_;
        if (write_hook_) {
            write_hook_();
        }
        if (stalled_write_calls_remaining_ > 0U) {
            --stalled_write_calls_remaining_;
            return 0U;
        }
        if (fail_write_call_ != 0U && write_calls_ == fail_write_call_) {
            connected_ = false;
            return 0U;
        }
        if (fail_next_write_) {
            fail_next_write_ = false;
            connected_ = false;
            return 0;
        }
        const size_t written = length < max_write_size_ ? length : max_write_size_;
        if (written > 0U) {
            last_write_.assign(data, data + written);
            write_history_.push_back(last_write_);
        }
        return written;
    }

    size_t read(uint8_t* data, size_t length) override {
        ++read_calls_;
        normalizeQueuedResponses();
        if (stalled_read_calls_remaining_ > 0U) {
            --stalled_read_calls_remaining_;
            return 0U;
        }
        if (fail_next_read_) {
            fail_next_read_ = false;
            connected_ = false;
            return 0;
        }
        if (queued_responses_.empty()) {
            return 0;
        }
        size_t avail = queued_responses_.front().size() - read_offset_;
        size_t to_read = (length < avail) ? length : avail;
        if (to_read > max_read_size_) to_read = max_read_size_;
        memcpy(data, queued_responses_.front().data() + read_offset_, to_read);
        read_offset_ += to_read;
        normalizeQueuedResponses();
        return to_read;
    }

    size_t available() override {
        normalizeQueuedResponses();
        if (queued_responses_.empty()) {
            return 0;
        }
        return queued_responses_.front().size() - read_offset_;
    }

    void cooperativeWait(uint32_t maximum_wait_ms) override {
        ++cooperative_wait_calls_;
        cooperative_wait_bounds_.push_back(maximum_wait_ms);
        if (sleep_for_wait_bound_ && maximum_wait_ms > 0U) {
            std::this_thread::sleep_for(std::chrono::milliseconds(maximum_wait_ms));
        } else {
            std::this_thread::yield();
        }
    }

    bool currentDatagramBytesRemaining(size_t& bytes) const override {
        (void)bytes;
        return false;
    }

    void queueConnectResult(bool result) {
        connect_results_.push_back(result);
    }

    void queueResponse(const std::vector<uint8_t>& response) {
        normalizeQueuedResponses();
        queued_responses_.push_back(response);
    }

    void setFailNextWrite(bool value = true) {
        fail_next_write_ = value;
    }

    void setFailWriteOnCall(size_t call) {
        fail_write_call_ = call;
    }

    void setFailNextRead(bool value = true) {
        fail_next_read_ = value;
    }

    void setMaxWriteSize(size_t value) {
        max_write_size_ = value;
    }

    void setMaxReadSize(size_t value) {
        max_read_size_ = value;
    }

    void setMaximumRequestFrameSize(size_t value) {
        maximum_request_frame_size_ = value;
    }

    void setStalledWriteCalls(size_t value) {
        stalled_write_calls_remaining_ = value;
    }

    void setStalledReadCalls(size_t value) {
        stalled_read_calls_remaining_ = value;
    }

    void setSleepForWaitBound(bool value = true) {
        sleep_for_wait_bound_ = value;
    }

    void setConnectedTrueCallLimit(size_t value) {
        connected_true_call_limit_ = value;
    }

    size_t connectedCalls() const {
        return connected_calls_;
    }

    void setWriteHook(std::function<void()> hook) {
        write_hook_ = std::move(hook);
    }

    const std::vector<uint8_t>& lastWrite() const {
        return last_write_;
    }

    const std::vector<std::vector<uint8_t>>& writeHistory() const {
        return write_history_;
    }

    size_t connectCalls() const {
        return connect_calls_;
    }

    size_t closeCalls() const {
        return close_calls_;
    }

    size_t writeCalls() const {
        return write_all_calls_ + write_calls_;
    }

    size_t readCalls() const {
        return read_exact_calls_ + read_calls_;
    }

    size_t cooperativeWaitCalls() const {
        return cooperative_wait_calls_;
    }

    const std::vector<uint32_t>& cooperativeWaitBounds() const {
        return cooperative_wait_bounds_;
    }

  private:
    void normalizeQueuedResponses() {
        while (!queued_responses_.empty() && read_offset_ >= queued_responses_.front().size()) {
            queued_responses_.pop_front();
            read_offset_ = 0;
        }
    }

    bool connected_ = true;
    mutable size_t connected_calls_ = 0U;
    size_t connected_true_call_limit_ = static_cast<size_t>(-1);
    size_t connect_calls_ = 0;
    size_t close_calls_ = 0;
    std::deque<bool> connect_results_;
    std::vector<uint8_t> last_write_;
    std::vector<std::vector<uint8_t>> write_history_;
    std::deque<std::vector<uint8_t>> queued_responses_;
    size_t read_offset_ = 0;
    bool fail_next_write_ = false;
    size_t write_all_calls_ = 0U;
    size_t write_calls_ = 0U;
    size_t fail_write_call_ = 0U;
    bool fail_next_read_ = false;
    size_t read_exact_calls_ = 0U;
    size_t read_calls_ = 0U;
    size_t max_write_size_ = static_cast<size_t>(-1);
    size_t max_read_size_ = static_cast<size_t>(-1);
    size_t maximum_request_frame_size_ = static_cast<size_t>(-1);
    size_t stalled_write_calls_remaining_ = 0U;
    size_t stalled_read_calls_remaining_ = 0U;
    size_t cooperative_wait_calls_ = 0U;
    std::vector<uint32_t> cooperative_wait_bounds_;
    bool sleep_for_wait_bound_ = false;
    std::function<void()> write_hook_;
};

static_assert(!std::is_abstract<MockTransport>::value, "MockTransport must satisfy ITransport");
static_assert(
    std::is_nothrow_move_assignable<slmp::highlevel::ReadPlan>::value,
    "ReadPlan publication must not copy or allocate after candidate completion");
static_assert(
    std::is_nothrow_move_assignable<slmp::highlevel::DeviceRangeCatalog>::value,
    "DeviceRangeCatalog publication must not copy or allocate after candidate completion");

struct DirectFunctionCase {
    const char* name;
    slmp::DeviceCode code;
    uint32_t number;
    bool bit_access;
    bool read_supported;
    bool write_supported;
};

const DirectFunctionCase kDirectFunctionCases[] = {
    {"SM", slmp::DeviceCode::SM, 100, true, true, true},
    {"SD", slmp::DeviceCode::SD, 100, false, true, true},
    {"X", slmp::DeviceCode::X, 0x10, true, true, true},
    {"Y", slmp::DeviceCode::Y, 0x10, true, true, true},
    {"M", slmp::DeviceCode::M, 100, true, true, true},
    {"L", slmp::DeviceCode::L, 100, true, true, true},
    {"F", slmp::DeviceCode::F, 100, true, true, true},
    {"V", slmp::DeviceCode::V, 100, true, true, true},
    {"B", slmp::DeviceCode::B, 0x100, true, true, true},
    {"S", slmp::DeviceCode::S, 100, true, true, false},
    {"D", slmp::DeviceCode::D, 100, false, true, true},
    {"W", slmp::DeviceCode::W, 0x100, false, true, true},
    {"TS", slmp::DeviceCode::TS, 100, true, true, true},
    {"TC", slmp::DeviceCode::TC, 100, true, true, true},
    {"TN", slmp::DeviceCode::TN, 100, false, true, true},
    {"LTS", slmp::DeviceCode::LTS, 100, true, false, false},
    {"LTC", slmp::DeviceCode::LTC, 100, true, false, false},
    {"LTN", slmp::DeviceCode::LTN, 100, false, false, false},
    {"STS", slmp::DeviceCode::STS, 100, true, true, true},
    {"STC", slmp::DeviceCode::STC, 100, true, true, true},
    {"STN", slmp::DeviceCode::STN, 100, false, true, true},
    {"LSTS", slmp::DeviceCode::LSTS, 100, true, false, false},
    {"LSTC", slmp::DeviceCode::LSTC, 100, true, false, false},
    {"LSTN", slmp::DeviceCode::LSTN, 100, false, false, false},
    {"CS", slmp::DeviceCode::CS, 100, true, true, true},
    {"CC", slmp::DeviceCode::CC, 100, true, true, true},
    {"CN", slmp::DeviceCode::CN, 100, false, true, true},
    {"LCS", slmp::DeviceCode::LCS, 100, true, true, false},
    {"LCC", slmp::DeviceCode::LCC, 100, true, true, false},
    {"LCN", slmp::DeviceCode::LCN, 100, false, false, false},
    {"SB", slmp::DeviceCode::SB, 0x100, true, true, true},
    {"SW", slmp::DeviceCode::SW, 0x100, false, true, true},
    {"DX", slmp::DeviceCode::DX, 0x10, true, true, true},
    {"DY", slmp::DeviceCode::DY, 0x10, true, true, true},
    {"Z", slmp::DeviceCode::Z, 100, false, true, true},
    {"LZ", slmp::DeviceCode::LZ, 100, false, false, false},
    {"R", slmp::DeviceCode::R, 200, false, true, true},
    {"ZR", slmp::DeviceCode::ZR, 300, false, true, true},
    {"RD", slmp::DeviceCode::RD, 100, false, true, true},
    {"G", slmp::DeviceCode::G, 100, false, false, false},
    {"HG", slmp::DeviceCode::HG, 100, false, false, false},
};

std::vector<uint8_t> makeGenericRequest(uint16_t command, uint16_t subcommand) {
    return {
        0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0C, 0x00, 0x10, 0x00,
        static_cast<uint8_t>(command & 0xFFU), static_cast<uint8_t>((command >> 8) & 0xFFU),
        static_cast<uint8_t>(subcommand & 0xFFU), static_cast<uint8_t>((subcommand >> 8) & 0xFFU)
    };
}

std::vector<uint8_t> makeGenericRequestWithSerial(uint16_t serial, uint16_t command, uint16_t subcommand) {
    std::vector<uint8_t> request = makeGenericRequest(command, subcommand);
    request[2] = static_cast<uint8_t>(serial & 0xFFU);
    request[3] = static_cast<uint8_t>((serial >> 8) & 0xFFU);
    return request;
}

std::vector<uint8_t> makeGenericRequest3E(uint16_t command, uint16_t subcommand) {
    return {
        0x50, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0C, 0x00, 0x10, 0x00,
        static_cast<uint8_t>(command & 0xFFU), static_cast<uint8_t>((command >> 8) & 0xFFU),
        static_cast<uint8_t>(subcommand & 0xFFU), static_cast<uint8_t>((subcommand >> 8) & 0xFFU)
    };
}

std::vector<uint8_t> makeErrorInformationForRequest(const std::vector<uint8_t>& request) {
    const bool frame3e = request.size() >= 15U && request[0] == 0x50U && request[1] == 0x00U;
    const size_t route_offset = frame3e ? 2U : 6U;
    const size_t command_offset = frame3e ? 11U : 15U;
    assert(request.size() >= command_offset + 4U);
    std::vector<uint8_t> info;
    info.insert(info.end(), request.begin() + route_offset, request.begin() + route_offset + 5U);
    info.insert(info.end(), request.begin() + command_offset, request.begin() + command_offset + 4U);
    assert(info.size() == 9U);
    return info;
}

void assertDirectRequestHeader(
    const std::vector<uint8_t>& request,
    uint16_t command,
    uint16_t subcommand,
    const slmp::DeviceAddress& device,
    uint16_t expected_points = 1U
) {
    const size_t header_size = (request.size() >= 2U && request[0] == 0x50U && request[1] == 0x00U) ? 15U : 19U;
    assert(readLe16(request.data() + header_size - 4U) == command);
    assert(readLe16(request.data() + header_size - 2U) == subcommand);
    const size_t payload_offset = header_size;
    const bool legacy_spec = (subcommand == 0x0000U || subcommand == 0x0001U);
    assert(request.size() >= payload_offset + (legacy_spec ? 6U : 8U));
    if (legacy_spec) {
        assert(readLe24(request.data() + payload_offset) == device.number());
        assert(static_cast<uint16_t>(request[payload_offset + 3U]) == static_cast<uint16_t>(device.code()));
        assert(readLe16(request.data() + payload_offset + 4U) == expected_points);
        return;
    }

    assert(readLe32(request.data() + payload_offset) == device.number());
    assert(readLe16(request.data() + payload_offset + 4U) == static_cast<uint16_t>(device.code()));
    assert(readLe16(request.data() + payload_offset + 6U) == expected_points);
}

const slmp::highlevel::DeviceRangeEntry* findDeviceRangeEntry(
    const slmp::highlevel::DeviceRangeCatalog& catalog,
    const char* device
) {
    for (size_t i = 0; i < catalog.entries.size(); ++i) {
        if (catalog.entries[i].device == device) return &catalog.entries[i];
    }
    return nullptr;
}

void testAdditionalDeviceHelpers() {
    const slmp::DeviceAddress z = slmp::dev::Z(slmp::PlcProfile::IqR, slmp::dev::dec(10));
    assert(z.code() == slmp::DeviceCode::Z);
    assert(z.number() == 10U);

    const slmp::DeviceAddress lz = slmp::dev::LZ(slmp::PlcProfile::IqR, slmp::dev::dec(11));
    assert(lz.code() == slmp::DeviceCode::LZ);
    assert(lz.number() == 11U);

    const slmp::DeviceAddress rd = slmp::dev::RD(slmp::PlcProfile::IqR, slmp::dev::dec(12));
    assert(rd.code() == slmp::DeviceCode::RD);
    assert(rd.number() == 12U);

    const slmp::DeviceAddress ltn = slmp::dev::LTN(slmp::PlcProfile::IqR, slmp::dev::dec(13));
    assert(ltn.code() == slmp::DeviceCode::LTN);
    assert(ltn.number() == 13U);

    const slmp::DeviceAddress lstn = slmp::dev::LSTN(slmp::PlcProfile::IqR, slmp::dev::dec(14));
    assert(lstn.code() == slmp::DeviceCode::LSTN);
    assert(lstn.number() == 14U);

    const slmp::DeviceAddress lts = slmp::dev::LTS(slmp::PlcProfile::IqR, slmp::dev::dec(15));
    assert(lts.code() == slmp::DeviceCode::LTS);
    assert(lts.number() == 15U);

    const slmp::DeviceAddress lsts = slmp::dev::LSTS(slmp::PlcProfile::IqR, slmp::dev::dec(16));
    assert(lsts.code() == slmp::DeviceCode::LSTS);
    assert(lsts.number() == 16U);

    const slmp::DeviceAddress s = slmp::dev::S(slmp::PlcProfile::IqR, slmp::dev::dec(17));
    assert(s.code() == slmp::DeviceCode::S);
    assert(s.number() == 17U);
}

void testReadWordsAndFrames() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);

    const std::vector<uint8_t> provisional_request = {
        0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0E, 0x00, 0x10, 0x00,
        0x01, 0x04, 0x02, 0x00, 0x64, 0x00, 0x00, 0x00, 0xA8, 0x00, 0x02, 0x00
    };
    transport.queueResponse(makeResponse(provisional_request, 0x0000, {0x34, 0x12, 0x78, 0x56}));

    uint16_t words[2] = {};
    assert(plc.readWords(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)), 2, words, 2) == slmp::Error::Ok);
    assert(words[0] == 0x1234U);
    assert(words[1] == 0x5678U);
    assert(plc.lastRequestFrameLength() == 27U);
    assert(plc.lastResponseFrameLength() == 19U);
    assert(readLe16(transport.lastWrite().data() + 15) == 0x0401U);
    assert(readLe16(transport.lastWrite().data() + 17) == 0x0002U);
    assert(plc.lastRequestFrame() == tx_buffer);
    assert(plc.lastResponseFrame() == rx_buffer);
    const slmp::TrafficStats stats = plc.trafficStats();
    assert(stats.request_count == 1U);
    assert(stats.tx_bytes == plc.lastRequestFrameLength());
    assert(stats.rx_bytes == plc.lastResponseFrameLength());
    plc.close();
    assert(plc.trafficStats().request_count == stats.request_count);

    char hex[64] = {};
    assert(slmp::formatHexBytes(transport.lastWrite().data(), 4, hex, sizeof(hex)) == 11U);
    assert(std::string(hex) == "54 00 00 00");
}

void testHighLevelSingleRequestContiguousHelpers() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    transport.queueResponse(makeResponse(makeGenericRequest(0x0401, 0x0002), 0x0000, {0x34, 0x12}));
    transport.queueResponse(makeResponse(makeGenericRequestWithSerial(1, 0x1401, 0x0002), 0x0000, {}));
    transport.queueResponse(makeResponse(makeGenericRequestWithSerial(2, 0x0401, 0x0003), 0x0000, {0x10}));
    transport.queueResponse(makeResponse(makeGenericRequestWithSerial(3, 0x1401, 0x0003), 0x0000, {}));
    uint16_t word = 0U;
    assert(slmp::highlevel::readWordsSingleRequest(plc, "D100", 1U, &word, 1U) == slmp::Error::Ok);
    assert(word == 0x1234U);
    assert(slmp::highlevel::writeWordsSingleRequest(plc, "D100", &word, 1U) == slmp::Error::Ok);

    bool bit = false;
    assert(slmp::highlevel::readBitsSingleRequest(plc, "M0", 1U, &bit, 1U) == slmp::Error::Ok);
    assert(bit);
    assert(slmp::highlevel::writeBitsSingleRequest(plc, "M0", &bit, 1U) == slmp::Error::Ok);
    assert(plc.trafficStats().request_count == 4U);

    assert(slmp::highlevel::readBitsSingleRequest(plc, "D100", 1U, &bit, 1U) == slmp::Error::UnsupportedDevice);
    assert(slmp::highlevel::writeBitsSingleRequest(plc, "M0", &bit, 7169U) == slmp::Error::InvalidArgument);
    assert(plc.trafficStats().request_count == 4U);
}

std::vector<uint8_t> makeGenericRequestForTarget(
    uint16_t command,
    uint16_t subcommand,
    const slmp::TargetAddress& target
) {
    std::vector<uint8_t> request = makeGenericRequest(command, subcommand);
    request[6] = target.network;
    request[7] = target.station;
    request[8] = static_cast<uint8_t>(target.module_io & 0xFFU);
    request[9] = static_cast<uint8_t>((target.module_io >> 8) & 0xFFU);
    request[10] = target.multidrop;
    return request;
}

void testTrafficStatsPreSendFailure() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    uint16_t value = 0U;
    assert(plc.readWords(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(0)), 0U, &value, 1U) == slmp::Error::InvalidArgument);
    const slmp::TrafficStats stats = plc.trafficStats();
    assert(stats.request_count == 0U && stats.tx_bytes == 0U && stats.rx_bytes == 0U);

    assert(plc.beginReadWords(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(0)), 1U, &value, 1U, 1000U) == slmp::Error::Ok);
    plc.update(1000U);
    assert(plc.trafficStats().request_count == 1U);
    assert(plc.trafficStats().tx_bytes == plc.lastRequestFrameLength());
    assert(plc.trafficStats().rx_bytes == 0U);
    plc.update(5000U);
    assert(plc.lastError() == slmp::Error::Timeout);
}

void testAllDirectDeviceFamilies() {
    for (const DirectFunctionCase& test_case : kDirectFunctionCases) {
        const slmp::DeviceAddress device = {slmp::PlcProfile::IqR, test_case.code, test_case.number};

        {
            MockTransport transport;
            uint8_t tx_buffer[128] = {};
            uint8_t rx_buffer[128] = {};
            slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
            plc.setPlcProfile(slmp::PlcProfile::IqR);

            if (test_case.bit_access) {
                transport.queueResponse(makeResponse(makeGenericRequest(0x0401, 0x0003), 0x0000, {0x10}));
                bool value = false;
                const slmp::Error error = plc.readOneBit(device, value);
                if (!test_case.read_supported) {
                    assert(error == slmp::Error::UnsupportedDevice);
                    assert(transport.lastWrite().empty());
                } else {
                    assert(error == slmp::Error::Ok);
                    assert(value);
                    assertDirectRequestHeader(transport.lastWrite(), 0x0401, 0x0003, device);
                }
            } else {
                transport.queueResponse(makeResponse(makeGenericRequest(0x0401, 0x0002), 0x0000, {0x34, 0x12}));
                uint16_t value = 0;
                const slmp::Error error = plc.readOneWord(device, value);
                if (!test_case.read_supported) {
                    assert(error == slmp::Error::UnsupportedDevice);
                    assert(transport.lastWrite().empty());
                } else {
                    assert(error == slmp::Error::Ok);
                    assert(value == 0x1234U);
                    assertDirectRequestHeader(transport.lastWrite(), 0x0401, 0x0002, device);
                }
            }
        }

        {
            MockTransport transport;
            uint8_t tx_buffer[128] = {};
            uint8_t rx_buffer[128] = {};
            slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
            plc.setPlcProfile(slmp::PlcProfile::IqR);

            if (test_case.bit_access) {
                transport.queueResponse(makeResponse(makeGenericRequest(0x1401, 0x0003), 0x0000, {}));
                const slmp::Error error = plc.writeOneBit(device, true);
                if (!test_case.write_supported) {
                    assert(error == slmp::Error::UnsupportedDevice || error == slmp::Error::ProfileFeatureBlocked);
                    assert(transport.lastWrite().empty());
                } else {
                    assert(error == slmp::Error::Ok);
                    assertDirectRequestHeader(transport.lastWrite(), 0x1401, 0x0003, device);
                    assert(transport.lastWrite()[27] == 0x10U);
                }
            } else {
                transport.queueResponse(makeResponse(makeGenericRequest(0x1401, 0x0002), 0x0000, {}));
                const slmp::Error error = plc.writeOneWord(device, 0x1234U);
                if (!test_case.write_supported) {
                    assert(error == slmp::Error::UnsupportedDevice || error == slmp::Error::ProfileFeatureBlocked);
                    assert(transport.lastWrite().empty());
                } else {
                    assert(error == slmp::Error::Ok);
                    assertDirectRequestHeader(transport.lastWrite(), 0x1401, 0x0002, device);
                    assert(readLe16(transport.lastWrite().data() + 27) == 0x1234U);
                }
            }
        }
    }
}

void testDirectAccessDoesNotUseDeviceRangeUpperBoundsAsSendGuard() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);
    const slmp::DeviceAddress device = slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(999999));

    transport.queueResponse(makeResponse(makeGenericRequest(0x0401, 0x0002), 0x0000, {0x34, 0x12}));
    uint16_t value = 0;
    assert(plc.readWords(device, 1, &value, 1) == slmp::Error::Ok);
    assert(value == 0x1234U);

    transport.queueResponse(makeResponse(makeGenericRequestWithSerial(1, 0x1401, 0x0002), 0x0000, {}));
    uint16_t write_value = 0x5678U;
    assert(plc.writeWords(device, &write_value, 1) == slmp::Error::Ok);
    assert(transport.writeHistory().size() == 2U);
}

void testDWordAndOneShotHelpers() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);

    const std::vector<uint8_t> provisional_request = {
        0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0E, 0x00, 0x10, 0x00,
        0x01, 0x04, 0x02, 0x00, 0xC8, 0x00, 0x00, 0x00, 0xA8, 0x00, 0x02, 0x00
    };
    transport.queueResponse(makeResponse(provisional_request, 0x0000, {0x78, 0x56, 0x34, 0x12}));

    uint32_t dword = 0;
    assert(plc.readOneDWord(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(200)), dword) == slmp::Error::Ok);
    assert(dword == 0x12345678UL);

    std::vector<uint8_t> second_request = provisional_request;
    second_request[2] = 0x01;
    second_request[15] = 0x01;
    second_request[16] = 0x14;
    second_request[17] = 0x03;
    second_request[18] = 0x00;
    transport.queueResponse(makeResponse(second_request, 0x0000, {}));
    assert(plc.writeOneBit(slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(101)), true) == slmp::Error::Ok);
    assert(readLe16(transport.lastWrite().data() + 15) == 0x1401U);
    assert(readLe16(transport.lastWrite().data() + 17) == 0x0003U);
}

void testWriteDWordsAndRandomWords() {
    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1401, 0x0002), 0x0000, {}));
        const slmp::DeviceAddress device = slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(200));
        assert(plc.writeOneDWord(device, 0x12345678UL) == slmp::Error::Ok);
        assertDirectRequestHeader(transport.lastWrite(), 0x1401, 0x0002, device, 2U);
        assert(readLe32(transport.lastWrite().data() + 27) == 0x12345678UL);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1401, 0x0002), 0x0000, {}));
        const uint32_t values[] = {0x89ABCDEFUL, 0x01234567UL};
        const slmp::DeviceAddress device = slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(300));
        assert(plc.writeDWords(device, values, 2) == slmp::Error::Ok);
        assertDirectRequestHeader(transport.lastWrite(), 0x1401, 0x0002, device, 4U);
        assert(readLe32(transport.lastWrite().data() + 27) == values[0]);
        assert(readLe32(transport.lastWrite().data() + 31) == values[1]);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1402, 0x0002), 0x0000, {}));
        const slmp::DeviceAddress word_devices[] = {
            slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(120)),
        };
        const uint16_t word_values[] = {0x1111U};
        const slmp::DeviceAddress dword_devices[] = {
            slmp::dev::ZR(slmp::PlcProfile::IqR, slmp::dev::dec(300)),
        };
        const uint32_t dword_values[] = {0x12345678UL};
        assert(plc.writeRandomWords(word_devices, word_values, 1, dword_devices, dword_values, 1) == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x1402U);
        assert(readLe16(transport.lastWrite().data() + 17) == 0x0002U);
        assert(transport.lastWrite()[19] == 1U);
        assert(transport.lastWrite()[20] == 1U);
        assert(readLe24(transport.lastWrite().data() + 21) == 120U);
        assert(readLe16(transport.lastWrite().data() + 25) == static_cast<uint16_t>(slmp::DeviceCode::D));
        assert(readLe16(transport.lastWrite().data() + 27) == word_values[0]);
        assert(readLe24(transport.lastWrite().data() + 29) == 300U);
        assert(readLe16(transport.lastWrite().data() + 33) == static_cast<uint16_t>(slmp::DeviceCode::ZR));
        assert(readLe32(transport.lastWrite().data() + 35) == dword_values[0]);
    }
}

void testFloat32Helpers() {
    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const std::vector<uint8_t> provisional_request = {
            0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0E, 0x00, 0x10, 0x00,
            0x01, 0x04, 0x02, 0x00, 0xC8, 0x00, 0x00, 0x00, 0xA8, 0x00, 0x02, 0x00
        };
        transport.queueResponse(makeResponse(provisional_request, 0x0000, {0x00, 0x00, 0xC0, 0x3F}));

        float value = 0.0f;
        assert(plc.readOneFloat32(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(200)), value) == slmp::Error::Ok);
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        assert(bits == 0x3FC00000UL);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1401, 0x0002), 0x0000, {}));
        const slmp::DeviceAddress device = slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(200));
        assert(plc.writeOneFloat32(device, 1.5f) == slmp::Error::Ok);
        assertDirectRequestHeader(transport.lastWrite(), 0x1401, 0x0002, device, 2U);
        assert(readLe32(transport.lastWrite().data() + 27) == 0x3FC00000UL);
    }
}

void testRandomAndBlock() {
    MockTransport transport;
    uint8_t tx_buffer[256] = {};
    uint8_t rx_buffer[256] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);

    std::vector<uint8_t> random_payload = {0x11, 0x11, 0x22, 0x22};
    appendLe32(random_payload, 0x12345678UL);
    const std::vector<uint8_t> serial0_request = {
        0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x14, 0x00, 0x10, 0x00,
        0x03, 0x04, 0x02, 0x00
    };
    transport.queueResponse(makeResponse(serial0_request, 0x0000, random_payload));

    const slmp::DeviceAddress random_words[] = {
        slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)),
        slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(101)),
    };
    const slmp::DeviceAddress random_dwords[] = {
        slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(200)),
    };
    uint16_t word_values[2] = {};
    uint32_t dword_values[1] = {};
    assert(plc.readRandom(random_words, 2, word_values, 2, random_dwords, 1, dword_values, 1) == slmp::Error::Ok);
    assert(word_values[0] == 0x1111U);
    assert(word_values[1] == 0x2222U);
    assert(dword_values[0] == 0x12345678UL);
    assert(readLe16(transport.lastWrite().data() + 15) == 0x0403U);

    std::vector<uint8_t> block_payload = {0x34, 0x12, 0x78, 0x56, 0x05, 0x00};
    std::vector<uint8_t> serial1_request = serial0_request;
    serial1_request[2] = 0x01;
    serial1_request[15] = 0x06;
    serial1_request[16] = 0x04;
    transport.queueResponse(makeResponse(serial1_request, 0x0000, block_payload));

    const slmp::DeviceBlockRead word_blocks[] = {
        slmp::dev::blockRead(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(300)), 2),
    };
    const slmp::DeviceBlockRead bit_blocks[] = {
        slmp::dev::blockRead(slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(200)), 1),
    };
    uint16_t block_words[2] = {};
    uint16_t block_bits[1] = {};
    assert(plc.readBlock(word_blocks, 1, bit_blocks, 1, block_words, 2, block_bits, 1) == slmp::Error::Ok);
    assert(block_words[0] == 0x1234U);
    assert(block_words[1] == 0x5678U);
    assert(block_bits[0] == 0x0005U);
    assert(readLe16(transport.lastWrite().data() + 15) == 0x0406U);
}

void testMonitorSemanticContract() {
    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x0801U, 0x0002U), 0x0000U, {}));
        for (uint8_t serial = 1U; serial <= 3U; ++serial) {
            std::vector<uint8_t> request = makeGenericRequest(0x0802U, 0x0000U);
            request[2] = serial;
            transport.queueResponse(makeResponse(request, 0x0000U, {0x11, 0x11, 0x78, 0x56, 0x34, 0x12}));
        }

        const slmp::DeviceAddress word_device = slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(120));
        const slmp::DeviceAddress dword_device = slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(200));
        assert(plc.registerMonitorDevices(&word_device, 1U, &dword_device, 1U) == slmp::Error::Ok);
        for (size_t cycle = 0U; cycle < 3U; ++cycle) {
            uint16_t word_value = 0U;
            uint32_t dword_value = 0U;
            assert(plc.runMonitorCycle(&word_value, 1U, 1U, &dword_value, 1U, 1U) == slmp::Error::Ok);
            assert(word_value == 0x1111U);
            assert(dword_value == 0x12345678UL);
        }

        assert(transport.writeHistory().size() == 4U);
        assert(readLe16(transport.writeHistory()[0].data() + 15U) == 0x0801U);
        for (size_t index = 1U; index < transport.writeHistory().size(); ++index) {
            assert(readLe16(transport.writeHistory()[index].data() + 15U) == 0x0802U);
            assert(readLe16(transport.writeHistory()[index].data() + 17U) == 0x0000U);
            assert(transport.writeHistory()[index].size() == 19U);
        }
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        uint16_t word_values[97] = {};

        assert(plc.runMonitorCycle(nullptr, 0U, 0U, nullptr, 0U, 0U) == slmp::Error::InvalidArgument);
        assert(plc.runMonitorCycle(word_values, 97U, 97U, nullptr, 0U, 0U) == slmp::Error::InvalidArgument);
        assert(transport.writeHistory().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        transport.queueResponse(makeResponse(makeGenericRequest(0x0802U, 0x0000U), 0xC051U, {}));
        uint16_t word_value = 0U;
        assert(plc.runMonitorCycle(&word_value, 1U, 1U, nullptr, 0U, 0U) == slmp::Error::PlcError);
        assert(transport.writeHistory().size() == 1U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        transport.queueResponse(makeResponse(makeGenericRequest(0x0802U, 0x0000U), 0x0000U, {0x11}));
        uint16_t word_value = 0U;
        assert(plc.runMonitorCycle(&word_value, 1U, 1U, nullptr, 0U, 0U) == slmp::Error::ProtocolError);
        assert(transport.writeHistory().size() == 1U);
    }
}

void testUnsupportedLongFamilyCommandGuards() {
    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        bool bits[1] = {};
        assert(plc.readBits(slmp::dev::LTC(slmp::PlcProfile::IqR, slmp::dev::dec(0)), 1, bits, 1) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        uint16_t words[2] = {};
        assert(plc.readWords(slmp::dev::LTN(slmp::PlcProfile::IqR, slmp::dev::dec(0)), 2, words, 2) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401, 0x0002), 0x0000, {
            0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00
        }));
        uint16_t words[4] = {};
        assert(plc.readWords(slmp::dev::LTN(slmp::PlcProfile::IqR, slmp::dev::dec(0)), 4, words, 4) == slmp::Error::Ok);
        assert(words[0] == 1U);
        assert(words[1] == 2U);
        assert(words[2] == 3U);
        assert(words[3] == 4U);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x0401U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        uint32_t dwords[1] = {};
        assert(plc.readDWords(slmp::dev::LTN(slmp::PlcProfile::IqR, slmp::dev::dec(0)), 1, dwords, 1) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const slmp::DeviceAddress word_devices[] = {slmp::dev::LCS(slmp::PlcProfile::IqR, slmp::dev::dec(10))};
        uint16_t word_values[1] = {};
        assert(plc.readRandom(word_devices, 1, word_values, 1, nullptr, 0, nullptr, 0) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const slmp::DeviceBlockRead bit_blocks[] = {
            slmp::dev::blockRead(slmp::dev::LCS(slmp::PlcProfile::IqR, slmp::dev::dec(10)), 1),
        };
        uint16_t bit_values[1] = {};
        assert(plc.readBlock(nullptr, 0, bit_blocks, 1, nullptr, 0, bit_values, 1) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const slmp::DeviceAddress bit_devices[] = {slmp::dev::S(slmp::PlcProfile::IqR, slmp::dev::dec(10))};
        const bool bit_values[] = {true};
        assert(plc.writeRandomBits(bit_devices, bit_values, 1) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const uint16_t values[] = {1U};
        const slmp::DeviceBlockWrite bit_blocks[] = {
            slmp::dev::blockWrite(slmp::dev::LCC(slmp::PlcProfile::IqR, slmp::dev::dec(10)), values, 1),
        };
        assert(plc.writeBlock(nullptr, 0, bit_blocks, 1) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const uint16_t values[] = {1U};
        const slmp::DeviceBlockWrite bit_blocks[] = {
            slmp::dev::blockWrite(slmp::dev::S(slmp::PlcProfile::IqR, slmp::dev::dec(10)), values, 1),
        };
        assert(plc.writeBlock(nullptr, 0, bit_blocks, 1) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const slmp::DeviceAddress word_devices[] = {slmp::dev::LCS(slmp::PlcProfile::IqR, slmp::dev::dec(10))};
        assert(plc.registerMonitorDevices(word_devices, 1, nullptr, 0) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const slmp::ExtDeviceSpec word_devices[] = {
            slmp::ExtDeviceSpec::linkDirect(1, slmp::DeviceCode::LCN, 10),
        };
        uint16_t word_values[1] = {};
        assert(plc.readRandomExt(word_devices, 1, word_values, 1, nullptr, 0, nullptr, 0) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const slmp::ExtDeviceSpec dword_devices[] = {
            slmp::ExtDeviceSpec::linkDirect(1, slmp::DeviceCode::LCS, 10),
        };
        uint32_t dword_values[1] = {};
        assert(plc.readRandomExt(nullptr, 0, nullptr, 0, dword_devices, 1, dword_values, 1) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const slmp::ExtDeviceSpec word_devices[] = {
            slmp::ExtDeviceSpec::linkDirect(1, slmp::DeviceCode::LZ, 0),
        };
        const uint16_t word_values[] = {1U};
        assert(plc.writeRandomWordsExt(word_devices, word_values, 1, nullptr, nullptr, 0) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const slmp::ExtDeviceSpec word_devices[] = {
            slmp::ExtDeviceSpec::linkDirect(1, slmp::DeviceCode::LCS, 10),
        };
        assert(plc.registerMonitorDevicesExt(word_devices, 1, nullptr, 0) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        uint16_t words[1] = {};
        assert(plc.readWordsExtended(
                   slmp::ExtendedDeviceSpec::moduleBuf(0x0001, true, 0),
                   1, words, 1) == slmp::Error::InvalidArgument);
        assert(transport.lastWrite().empty());

    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const slmp::ExtDeviceSpec word_devices[] = {
            slmp::ExtDeviceSpec::moduleBuf(0x0001, true, 0),
        };
        uint16_t word_values[1] = {};
        assert(plc.readRandomExt(word_devices, 1, word_values, 1, nullptr, 0, nullptr, 0) == slmp::Error::InvalidArgument);
        assert(transport.lastWrite().empty());

        const slmp::ExtDeviceSpec valid_hg_devices[] = {
            slmp::ExtDeviceSpec::moduleBuf(0x03E0, true, 0),
        };
        const bool bit_values[] = {true};
        assert(plc.writeRandomBitsExt(valid_hg_devices, bit_values, 1) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::LongTimerResult result[1] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.setManualProfile(slmp::PlcProfile::IqR, slmp::FrameType::Frame4E, slmp::CompatibilityMode::Legacy) == slmp::Error::Ok);

        assert(plc.readLongTimer(0x01000000, 1, result, 1U) == slmp::Error::InvalidArgument);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::LongTimerResult result[1] = {};
        bool state[1] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqF, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));

        assert(plc.readLongTimer(0, 1, result, 1U) == slmp::Error::UnsupportedDevice);
        assert(plc.readLongRetentiveTimer(0, 1, result, 1U) == slmp::Error::UnsupportedDevice);
        assert(plc.readLtcStates(0, 1, state, 1U) == slmp::Error::UnsupportedDevice);
        assert(plc.readLstsStates(0, 1, state, 1U) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }
}

void testLinkDirectWriteDeviceGuards() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);

    const uint16_t words[] = {1U};
    const bool bits[] = {true};

    assert(plc.beginWriteWordsExtended(
               slmp::ExtendedDeviceSpec::linkDirect(1, slmp::DeviceCode::S, 10),
               words, 1, 0) == slmp::Error::InvalidArgument);
    assert(transport.lastWrite().empty());
    assert(plc.beginWriteBitsExtended(
               slmp::ExtendedDeviceSpec::linkDirect(1, slmp::DeviceCode::S, 10),
               bits, 1, 0) == slmp::Error::UnsupportedDevice);
    assert(transport.lastWrite().empty());

    assert(plc.beginWriteWordsExtended(
               slmp::ExtendedDeviceSpec::linkDirect(1, slmp::DeviceCode::G, 10),
               words, 1, 0) == slmp::Error::UnsupportedDevice);
    assert(transport.lastWrite().empty());
    assert(plc.beginWriteBitsExtended(
               slmp::ExtendedDeviceSpec::linkDirect(1, slmp::DeviceCode::G, 10),
               bits, 1, 0) == slmp::Error::InvalidArgument);
    assert(transport.lastWrite().empty());

    assert(plc.beginWriteWordsExtended(
               slmp::ExtendedDeviceSpec::linkDirect(1, slmp::DeviceCode::HG, 10),
               words, 1, 0) == slmp::Error::UnsupportedDevice);
    assert(transport.lastWrite().empty());
    assert(plc.beginWriteBitsExtended(
               slmp::ExtendedDeviceSpec::linkDirect(1, slmp::DeviceCode::HG, 10),
               bits, 1, 0) == slmp::Error::InvalidArgument);
    assert(transport.lastWrite().empty());
}

void testTargetAndMonitoringTimerHeaders() {
    assert(slmp::module_io::ControlSystemCpu == 0x03D0U);
    assert(slmp::module_io::StandbySystemCpu == 0x03D1U);
    assert(slmp::module_io::SystemACpu == 0x03D2U);
    assert(slmp::module_io::SystemBCpu == 0x03D3U);
    assert(slmp::module_io::MultipleCpu1 == 0x03E0U);
    assert(slmp::module_io::MultipleCpu2 == 0x03E1U);
    assert(slmp::module_io::MultipleCpu3 == 0x03E2U);
    assert(slmp::module_io::MultipleCpu4 == 0x03E3U);
    assert(slmp::module_io::RemoteHead1 == slmp::module_io::MultipleCpu1);
    assert(slmp::module_io::RemoteHead2 == slmp::module_io::MultipleCpu2);
    assert(slmp::module_io::ControlSystemRemoteHead == slmp::module_io::ControlSystemCpu);
    assert(slmp::module_io::StandbySystemRemoteHead == slmp::module_io::StandbySystemCpu);
    assert(slmp::module_io::OwnStation == 0x03FFU);
    assert((slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}.module_io == slmp::module_io::OwnStation));

    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    const slmp::TargetAddress target{0x12U, 0x34U, slmp::module_io::MultipleCpu2, 0x89U};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setMonitoringTimer(0x4321U);
    plc.setTimeoutMs(987U);

    assert(plc.target().network == target.network);
    assert(plc.target().station == target.station);
    assert(plc.target().module_io == target.module_io);
    assert(plc.target().multidrop == target.multidrop);
    assert(plc.monitoringTimer() == 0x4321U);
    assert(plc.timeoutMs() == 987U);

    transport.queueResponse(makeResponse(makeGenericRequestForTarget(0x0101, 0x0000, target), 0x0000, {
        'Q', '0', '3', 'U', 'D', 'V', 'C', 'P', 'U', ' ', ' ', ' ', ' ', ' ', ' ', ' ', 0x34, 0x12
    }));

    slmp::TypeNameInfo type_name = {};
    assert(plc.readTypeName(type_name) == slmp::Error::Ok);
    assert(transport.lastWrite()[6] == target.network);
    assert(transport.lastWrite()[7] == target.station);
    assert(readLe16(transport.lastWrite().data() + 8) == target.module_io);
    assert(transport.lastWrite()[10] == target.multidrop);
    assert(readLe16(transport.lastWrite().data() + 13) == 0x4321U);
}

void testHgQualifiedDeviceNeverChangesUserSelectedRequestTarget() {
    const auto write_once = [](uint16_t target_module_io) {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        const slmp::TargetAddress target{0x00U, 0xFFU, target_module_io, 0x00U};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        transport.queueResponse(makeResponse(makeGenericRequestForTarget(0x1401, 0x0082, target), 0x0000, {}));
        const uint16_t value[] = {0x1234U};

        assert(plc.writeWordsExtended(
                   slmp::ExtendedDeviceSpec::moduleBuf(0x03E1U, true, 100U),
                   value, 1U) == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 8U) == target_module_io);
        assert(readLe16(transport.lastWrite().data() + 15U) == 0x1401U);
    };

    write_once(slmp::module_io::OwnStation);
    write_once(slmp::module_io::MultipleCpu2);
}

void testPlcErrorAndStrings() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);

    const std::vector<uint8_t> provisional_request = {
        0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0E, 0x00, 0x10, 0x00,
        0x01, 0x04, 0x02, 0x00, 0x64, 0x00, 0x00, 0x00, 0xA8, 0x00, 0x01, 0x00
    };
    const std::vector<uint8_t> error_info_data = {0x00, 0xFF, 0xFF, 0x03, 0x00, 0x01, 0x04, 0x02, 0x00};
    transport.queueResponse(makeResponse(provisional_request, 0xC051, error_info_data));

    uint16_t value = 0;
    assert(plc.readOneWord(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)), value) == slmp::Error::PlcError);
    assert(plc.lastEndCode() == 0xC051U);
    assert(plc.hasLastErrorInfo());
    assert(plc.lastErrorInfo().network == 0x00U);
    assert(plc.lastErrorInfo().station == 0xFFU);
    assert(plc.lastErrorInfo().module_io == 0x03FFU);
    assert(plc.lastErrorInfo().multidrop == 0x00U);
    assert(plc.lastErrorInfo().command == 0x0401U);
    assert(plc.lastErrorInfo().subcommand == 0x0002U);
    assert(std::memcmp(plc.lastErrorInfo().raw, error_info_data.data(), error_info_data.size()) == 0);
    assert(std::string(slmp::errorString(plc.lastError())) == "plc_error");
    assert(std::string(slmp::endCodeString(plc.lastEndCode())) == "slmp_end_code_c051");
    assert(std::string(slmp::endCodeString(0x414AU)) == "slmp_end_code_414a");
    assert(std::string(slmp::endCodeString(0xC051U)) == "slmp_end_code_c051");
    assert(std::string(slmp::endCodeString(0xC056U)) == "slmp_end_code_c056");
    assert(std::string(slmp::endCodeString(0xC201U)) == "slmp_end_code_c201");
    assert(std::string(slmp::endCodeString(0xC810U)) == "slmp_end_code_c810");
    assert(std::string(slmp::endCodeString(0xD913U)) == "slmp_end_code_d913");
    assert(std::string(slmp::endCodeString(0xDEADU)) == "slmp_end_code_dead");
    const char* first_end_code_key = slmp::endCodeString(0xC201U);
    const char* second_end_code_key = slmp::endCodeString(0xC810U);
    assert(first_end_code_key != second_end_code_key);
    assert(std::string(first_end_code_key) == "slmp_end_code_c201");
    assert(std::string(second_end_code_key) == "slmp_end_code_c810");
    char end_code_buffer[19] = {};
    assert(slmp::formatEndCodeString(0xD913U, end_code_buffer, sizeof(end_code_buffer)) == end_code_buffer);
    assert(std::string(end_code_buffer) == "slmp_end_code_d913");
    char short_end_code_buffer[18] = {};
    assert(slmp::formatEndCodeString(0xD913U, short_end_code_buffer, sizeof(short_end_code_buffer)) == nullptr);
    assert(slmp::isRemotePasswordEndCode(0xC201U));
    assert(slmp::isRemotePasswordEndCode(0xC810U));
    assert(!slmp::isRemotePasswordEndCode(0x4031U));
}

void testStructuredPlcErrorInformationMustMatchActiveRequest() {
    const slmp::TargetAddress target{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    const slmp::DeviceAddress device =
        slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100));
    const slmp::FrameType frame_types[] = {slmp::FrameType::Frame3E, slmp::FrameType::Frame4E};
    const size_t mismatch_offsets[] = {0U, 1U, 2U, 4U, 5U, 7U};

    for (slmp::FrameType frame_type : frame_types) {
        const auto request_for = [frame_type](uint16_t command, uint16_t subcommand) {
            return frame_type == slmp::FrameType::Frame3E
                ? makeGenericRequest3E(command, subcommand)
                : makeGenericRequest(command, subcommand);
        };

        for (size_t mismatch_offset : mismatch_offsets) {
            {
                MockTransport transport;
                uint8_t tx[256] = {};
                uint8_t rx[256] = {};
                slmp::SlmpClient plc(
                    transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
                assert(plc.setManualProfile(
                    slmp::PlcProfile::IqR, frame_type, slmp::CompatibilityMode::iQR) == slmp::Error::Ok);
                const std::vector<uint8_t> request = request_for(0x0401U, 0x0002U);
                std::vector<uint8_t> error_info = makeErrorInformationForRequest(request);
                error_info[mismatch_offset] ^= 0x01U;
                transport.queueResponse(makeResponseForRequest(request, 0xC051U, error_info));

                uint16_t value = 0U;
                assert(plc.readOneWord(device, value) == slmp::Error::ProtocolError);
                assert(!plc.connected());
                assert(!plc.isBusy());
                assert(!plc.hasLastErrorInfo());
                assert(plc.lastEndCode() == 0U);
                assert(transport.writeCalls() == 1U);
            }

            {
                MockTransport transport;
                uint8_t tx[256] = {};
                uint8_t rx[256] = {};
                slmp::SlmpClient plc(
                    transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
                assert(plc.setManualProfile(
                    slmp::PlcProfile::IqR, frame_type, slmp::CompatibilityMode::iQR) == slmp::Error::Ok);
                const std::vector<uint8_t> request = request_for(0x1401U, 0x0002U);
                std::vector<uint8_t> error_info = makeErrorInformationForRequest(request);
                error_info[mismatch_offset] ^= 0x01U;
                transport.queueResponse(makeResponseForRequest(request, 0xC051U, error_info));

                const uint16_t value = 0x1234U;
                assert(plc.writeWords(device, &value, 1U) == slmp::Error::OutcomeUnknown);
                assert(plc.lastOutcomeUnknownReason() == slmp::Error::ProtocolError);
                assert(!plc.connected());
                assert(!plc.isBusy());
                assert(!plc.hasLastErrorInfo());
                assert(plc.lastEndCode() == 0U);
                assert(transport.writeCalls() == 1U);
            }
        }

        for (size_t trailing_bytes : {0U, 2U}) {
            MockTransport transport;
            uint8_t tx[256] = {};
            uint8_t rx[256] = {};
            slmp::SlmpClient plc(
                transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
            assert(plc.setManualProfile(
                slmp::PlcProfile::IqR, frame_type, slmp::CompatibilityMode::iQR) == slmp::Error::Ok);
            const std::vector<uint8_t> request = request_for(0x0401U, 0x0002U);
            std::vector<uint8_t> error_info = makeErrorInformationForRequest(request);
            if (trailing_bytes != 0U) {
                error_info.push_back(0xAAU);
                error_info.push_back(0x55U);
            }
            const std::vector<uint8_t> response = makeResponseForRequest(request, 0xC051U, error_info);
            transport.queueResponse(response);

            uint16_t value = 0U;
            assert(plc.readOneWord(device, value) == slmp::Error::PlcError);
            assert(plc.connected());
            assert(plc.lastEndCode() == 0xC051U);
            assert(plc.hasLastErrorInfo());
            assert(plc.lastErrorInfo().command == 0x0401U);
            assert(plc.lastErrorInfo().subcommand == 0x0002U);
            assert(plc.lastResponseFrameLength() == response.size());
            assert(std::memcmp(plc.lastResponseFrame(), response.data(), response.size()) == 0);
            assert(std::memcmp(
                plc.lastErrorInfo().raw,
                error_info.data(),
                sizeof(plc.lastErrorInfo().raw)) == 0);
            assert(transport.writeCalls() == 1U);
        }
    }
}

void testPasswordAndWriteBlock() {
    MockTransport transport;
    uint8_t tx_buffer[256] = {};
    uint8_t rx_buffer[256] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);

    const std::vector<uint8_t> unlock_request = {
        0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0F, 0x00, 0x10, 0x00,
        0x30, 0x16, 0x00, 0x00
    };
    transport.queueResponse(makeResponse(unlock_request, 0x0000, {}));
    assert(plc.remotePasswordUnlock("secret1") == slmp::Error::Ok);
    assert(readLe16(transport.lastWrite().data() + 15) == 0x1630U);
    assert(readLe16(transport.lastWrite().data() + 19) == 7U);
    assert(std::memcmp(transport.lastWrite().data() + 21, "secret1", 7) == 0);

    std::vector<uint8_t> block_request = unlock_request;
    block_request[2] = 0x01;
    block_request[15] = 0x06;
    block_request[16] = 0x14;
    transport.queueResponse(makeResponse(block_request, 0x0000, {}));

    const uint16_t block_values[] = {0x1234, 0x5678};
    const slmp::DeviceBlockWrite word_blocks[] = {
        slmp::dev::blockWrite(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(400)), block_values, 2),
    };
    assert(plc.writeBlock(word_blocks, 1, nullptr, 0) == slmp::Error::Ok);
    assert(readLe16(transport.lastWrite().data() + 15) == 0x1406U);
}

void testRemoteControl() {
    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1001, 0x0000), 0x0000, {}));
        assert(plc.remoteRun(slmp::SlmpClient::RemoteMode::Normal, slmp::SlmpClient::RemoteClearMode::NoClear) == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x1001U);
        assert(readLe16(transport.lastWrite().data() + 19) == 0x0001U);
        assert(readLe16(transport.lastWrite().data() + 21) == 0x0000U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1002, 0x0000), 0x0000, {}));
        assert(plc.remoteStop() == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x1002U);
        assert(readLe16(transport.lastWrite().data() + 19) == 0x0001U);

    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1003, 0x0000), 0x0000, {}));
        assert(plc.remotePause(slmp::SlmpClient::RemoteMode::Force) == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x1003U);
        assert(readLe16(transport.lastWrite().data() + 19) == 0x0003U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1005, 0x0000), 0x0000, {}));
        assert(plc.remoteLatchClear() == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x1005U);
        assert(readLe16(transport.lastWrite().data() + 19) == 0x0001U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        assert(plc.remoteReset() == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x1006U);
        assert(readLe16(transport.lastWrite().data() + 17) == 0x0000U);
        assert(readLe16(transport.lastWrite().data() + 19) == 0x0001U);
    }
}

void testSelfTestAndClearError() {
    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x0619, 0x0000), 0x0000, {0x05, 0x00, 'A', 'B', 'C', 'D', 'E'}));
        const uint8_t input[] = {'A', 'B', 'C', 'D', 'E'};
        uint8_t output[8] = {};
        size_t output_length = 0;
        assert(plc.selfTestLoopback(input, sizeof(input), output, sizeof(output), output_length) == slmp::Error::Ok);
        assert(output_length == 5U);
        assert(std::memcmp(output, input, sizeof(input)) == 0);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x0619U);
        assert(readLe16(transport.lastWrite().data() + 19) == 0x0005U);
    }

    const auto assert_malformed_echo_rejected = [](const std::vector<uint8_t>& response_data) {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        transport.queueResponse(makeResponse(makeGenericRequest(0x0619, 0x0000), 0x0000, response_data));
        const uint8_t input[] = {'A', 'B', 'C', 'D', 'E'};
        uint8_t output[8] = {};
        size_t output_length = 0;
        assert(plc.selfTestLoopback(input, sizeof(input), output, sizeof(output), output_length) == slmp::Error::ProtocolError);
        assert(output_length == 0U);
    };
    assert_malformed_echo_rejected({0x04, 0x00, 'A', 'B', 'C', 'D'});
    assert_malformed_echo_rejected({0x05, 0x00, 'A', 'B', 'C', 'D', 'E', 'F'});
    assert_malformed_echo_rejected({0x05, 0x00, 'A', 'B', 'C', 'D', 'F'});

    {
        MockTransport transport;
        uint8_t tx_buffer[1024] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const uint8_t invalid_text[] = {'H', 'E', 'L', 'L', 'O'};
        uint8_t output[8] = {};
        size_t output_length = 0;
        assert(plc.selfTestLoopback(invalid_text, sizeof(invalid_text), output, sizeof(output), output_length) == slmp::Error::InvalidArgument);

        const uint8_t invalid_binary[] = {0x00U, 0xFFU};
        assert(plc.selfTestLoopback(invalid_binary, sizeof(invalid_binary), output, sizeof(output), output_length) == slmp::Error::InvalidArgument);

        std::vector<uint8_t> too_long(961U, static_cast<uint8_t>('A'));
        assert(plc.selfTestLoopback(too_long.data(), too_long.size(), output, sizeof(output), output_length) == slmp::Error::InvalidArgument);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1617, 0x0000), 0x0000, {}));
        assert(plc.clearError() == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x1617U);
    }
}

void testWriteBlockOptions() {
    const uint16_t word_values[] = {0x1234U, 0x5678U};
    const uint16_t bit_values[] = {0x0005U};
    const slmp::DeviceBlockWrite word_blocks[] = {
        slmp::dev::blockWrite(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(400)), word_values, 2),
    };
    const slmp::DeviceBlockWrite bit_blocks[] = {
        slmp::dev::blockWrite(slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(240)), bit_values, 1),
    };

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        std::vector<uint8_t> response_request = makeGenericRequest(0x1406, 0x0002);
        response_request[2] = 0x00;
        response_request[3] = 0x00;
        transport.queueResponse(makeResponse(response_request, 0x0000, {}));
        assert(plc.writeBlock(word_blocks, 1, bit_blocks, 1) == slmp::Error::Ok);
        assert(transport.writeHistory().size() == 1U);
        assert(readLe16(transport.writeHistory()[0].data() + 15) == 0x1406U);
        assert(transport.writeHistory()[0][19] == 1U);
        assert(transport.writeHistory()[0][20] == 1U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        std::vector<uint8_t> response_request = makeGenericRequest(0x1406, 0x0002);
        response_request[2] = 0x00;
        response_request[3] = 0x00;
        transport.queueResponse(makeResponse(response_request, 0xC05B, {}));
        assert(plc.writeBlock(word_blocks, 1, bit_blocks, 1) == slmp::Error::PlcError);
        assert(plc.lastEndCode() == 0xC05BU);
        assert(plc.trafficStats().request_count == 1U);
        assert(plc.trafficStats().rx_bytes == plc.lastResponseFrameLength());
        assert(transport.writeHistory().size() == 1U);
        assert(transport.writeHistory()[0][19] == 1U);
        assert(transport.writeHistory()[0][20] == 1U);
        const std::vector<uint8_t> expected_payload = {
            0x01, 0x01,
            0x90, 0x01, 0x00, 0x00, 0xA8, 0x00, 0x02, 0x00, 0x34, 0x12, 0x78, 0x56,
            0xF0, 0x00, 0x00, 0x00, 0x90, 0x00, 0x01, 0x00, 0x05, 0x00,
        };
        const std::vector<uint8_t> actual_payload(transport.writeHistory()[0].begin() + 19, transport.writeHistory()[0].end());
        assert(actual_payload == expected_payload);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        std::vector<uint8_t> response_request = makeGenericRequest(0x1406, 0x0002);
        response_request[2] = 0x00;
        response_request[3] = 0x00;
        transport.queueResponse(makeResponse(response_request, 0xC056, {}));
        assert(plc.writeBlock(word_blocks, 1, bit_blocks, 1) == slmp::Error::PlcError);
        assert(plc.lastEndCode() == 0xC056U);
        assert(transport.writeHistory().size() == 1U);
        assert(transport.writeHistory()[0][19] == 1U);
        assert(transport.writeHistory()[0][20] == 1U);
    }
}

void testAsyncWriteBlockOptions() {
    const uint16_t word_values[] = {0x1234U, 0x5678U};
    const uint16_t bit_values[] = {0x0005U};
    const slmp::DeviceBlockWrite word_blocks[] = {
        slmp::dev::blockWrite(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(400)), word_values, 2),
    };
    const slmp::DeviceBlockWrite bit_blocks[] = {
        slmp::dev::blockWrite(slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(240)), bit_values, 1),
    };
    const uint32_t now = 1000U;

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        std::vector<uint8_t> response_request = makeGenericRequest(0x1406, 0x0002);
        response_request[2] = 0x00;
        response_request[3] = 0x00;
        transport.queueResponse(makeResponse(response_request, 0x0000, {}));
        assert(plc.beginWriteBlock(word_blocks, 1, bit_blocks, 1, now) == slmp::Error::Ok);
        driveAsyncUntilIdle(plc, now);
        assert(plc.lastError() == slmp::Error::Ok);
        assert(transport.writeHistory().size() == 1U);
        assert(transport.writeHistory()[0][19] == 1U);
        assert(transport.writeHistory()[0][20] == 1U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        std::vector<uint8_t> response_request = makeGenericRequest(0x1406, 0x0002);
        response_request[2] = 0x00;
        response_request[3] = 0x00;
        transport.queueResponse(makeResponse(response_request, 0xC05B, {}));
        assert(plc.beginWriteBlock(word_blocks, 1, bit_blocks, 1, now) == slmp::Error::Ok);
        driveAsyncUntilIdle(plc, now);
        assert(plc.lastError() == slmp::Error::PlcError);
        assert(plc.lastEndCode() == 0xC05BU);
        assert(transport.writeHistory().size() == 1U);
        assert(transport.writeHistory()[0][19] == 1U);
        assert(transport.writeHistory()[0][20] == 1U);
        const std::vector<uint8_t> expected_payload = {
            0x01, 0x01,
            0x90, 0x01, 0x00, 0x00, 0xA8, 0x00, 0x02, 0x00, 0x34, 0x12, 0x78, 0x56,
            0xF0, 0x00, 0x00, 0x00, 0x90, 0x00, 0x01, 0x00, 0x05, 0x00,
        };
        const std::vector<uint8_t> actual_payload(transport.writeHistory()[0].begin() + 19, transport.writeHistory()[0].end());
        assert(actual_payload == expected_payload);
    }
}

void testAsyncRemoteControl() {
    MockTransport transport;
    uint8_t tx_buffer[256] = {};
    uint8_t rx_buffer[256] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);
    const uint32_t now = 1000U;

    transport.queueResponse(makeResponse(makeGenericRequest(0x1001, 0x0000), 0x0000, {}));
    assert(plc.beginRemoteRun(slmp::SlmpClient::RemoteMode::Force, slmp::SlmpClient::RemoteClearMode::ClearExceptLatch, now) == slmp::Error::Ok);
    driveAsyncUntilIdle(plc, now);
    assert(plc.lastError() == slmp::Error::Ok);
    assert(readLe16(transport.lastWrite().data() + 15) == 0x1001U);
    assert(readLe16(transport.lastWrite().data() + 19) == 0x0003U);
    assert(readLe16(transport.lastWrite().data() + 21) == 0x0001U);

    MockTransport reset_transport;
    uint8_t reset_tx_buffer[256] = {};
    uint8_t reset_rx_buffer[256] = {};
    slmp::SlmpClient reset_plc(reset_transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, reset_tx_buffer, sizeof(reset_tx_buffer), reset_rx_buffer, sizeof(reset_rx_buffer));
    reset_plc.setPlcProfile(slmp::PlcProfile::IqR);
    assert(reset_plc.beginRemoteReset(now) == slmp::Error::Ok);
    driveAsyncUntilIdle(reset_plc, now);
    assert(reset_plc.lastError() == slmp::Error::Ok);
    assert(readLe16(reset_transport.lastWrite().data() + 15) == 0x1006U);
    assert(readLe16(reset_transport.lastWrite().data() + 17) == 0x0000U);
    assert(readLe16(reset_transport.lastWrite().data() + 19) == 0x0001U);
    assert(reset_plc.trafficStats().request_count == 1U);
    assert(reset_plc.trafficStats().rx_bytes == 0U);
}

void testAsyncSelfTestAndClearError() {
    MockTransport transport;
    uint8_t tx_buffer[256] = {};
    uint8_t rx_buffer[256] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);
    const uint32_t now = 1000U;

    transport.queueResponse(makeResponse(makeGenericRequest(0x0619, 0x0000), 0x0000, {0x05, 0x00, 'A', 'B', 'C', 'D', 'E'}));
    uint8_t input[] = {'A', 'B', 'C', 'D', 'E'};
    uint8_t output[8] = {};
    size_t output_length = 0;
    assert(plc.beginSelfTestLoopback(input, sizeof(input), output, sizeof(output), &output_length, now) == slmp::Error::Ok);
    input[0] = 'F';
    driveAsyncUntilIdle(plc, now);
    assert(plc.lastError() == slmp::Error::Ok);
    assert(output_length == 5U);
    const uint8_t expected[] = {'A', 'B', 'C', 'D', 'E'};
    assert(std::memcmp(output, expected, sizeof(expected)) == 0);

    MockTransport clear_transport;
    uint8_t clear_tx_buffer[256] = {};
    uint8_t clear_rx_buffer[256] = {};
    slmp::SlmpClient clear_plc(clear_transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, clear_tx_buffer, sizeof(clear_tx_buffer), clear_rx_buffer, sizeof(clear_rx_buffer));
    clear_plc.setPlcProfile(slmp::PlcProfile::IqR);
    clear_transport.queueResponse(makeResponse(makeGenericRequest(0x1617, 0x0000), 0x0000, {}));
    assert(clear_plc.beginClearError(now) == slmp::Error::Ok);
    driveAsyncUntilIdle(clear_plc, now);
    assert(clear_plc.lastError() == slmp::Error::Ok);
    assert(readLe16(clear_transport.lastWrite().data() + 15) == 0x1617U);
}

void testValidationAndBoundaryFailures() {
    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        assert(plc.writeRandomWords(nullptr, nullptr, 0, nullptr, nullptr, 0) == slmp::Error::InvalidArgument);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[20] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const slmp::DeviceAddress word_devices[] = {slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(120))};
        const uint16_t word_values[] = {0x1111U};
        const slmp::DeviceAddress dword_devices[] = {slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(200))};
        const uint32_t dword_values[] = {0x12345678UL};
        assert(plc.writeRandomWords(word_devices, word_values, 1, dword_devices, dword_values, 1) == slmp::Error::BufferTooSmall);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        uint32_t dwords[1] = {};
        assert(plc.readDWords(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(200)), 0, dwords, 1) == slmp::Error::InvalidArgument);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const slmp::DeviceBlockRead word_blocks[] = {
            slmp::dev::blockRead(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(300)), 2),
        };
        uint16_t too_small_word_values[1] = {};
        assert(plc.readBlock(word_blocks, 1, nullptr, 0, too_small_word_values, 1, nullptr, 0) == slmp::Error::BufferTooSmall);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const slmp::DeviceBlockWrite invalid_word_blocks[] = {
            {{slmp::PlcProfile::IqR, slmp::DeviceCode::D, 400}, nullptr, 2},
        };
        assert(plc.writeBlock(invalid_word_blocks, 1, nullptr, 0) == slmp::Error::InvalidArgument);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        std::vector<uint16_t> words(961U, 0U);
        bool bits[7169] = {};
        std::vector<uint32_t> dwords(481U, 0U);
        std::vector<slmp::DeviceAddress> random_word_devices(97U, slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(0)));
        std::vector<slmp::DeviceAddress> random_dword_devices(69U, slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(2000)));
        std::vector<slmp::DeviceAddress> random_bit_devices(95U, slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(0)));
        bool random_bits[95] = {};
        std::vector<slmp::ExtDeviceSpec> ext_word_devices(97U, slmp::ExtDeviceSpec::moduleBuf(0x03E0, false, 0));
        std::vector<slmp::ExtDeviceSpec> ext_write_word_devices(81U, slmp::ExtDeviceSpec::moduleBuf(0x03E0, false, 0));
        std::vector<slmp::ExtDeviceSpec> ext_weight_word_devices(40U, slmp::ExtDeviceSpec::moduleBuf(0x03E0, false, 0));
        std::vector<slmp::ExtDeviceSpec> ext_weight_dword_devices(40U, slmp::ExtDeviceSpec::moduleBuf(0x03E0, false, 0));
        std::vector<slmp::ExtDeviceSpec> ext_bit_devices(95U, slmp::ExtDeviceSpec::moduleBuf(0x03E0, false, 0));
        std::vector<uint8_t> bytes(1921U, 0U);

        assert(plc.readWords(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(0)), 961, words.data(), words.size()) == slmp::Error::InvalidArgument);
        assert(plc.writeWords(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(0)), words.data(), words.size()) == slmp::Error::InvalidArgument);
        assert(plc.readBits(slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(0)), 7169, bits, 7169U) == slmp::Error::InvalidArgument);
        assert(plc.writeBits(slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(0)), bits, 7169U) == slmp::Error::InvalidArgument);
        assert(plc.readDWords(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(0)), 481, dwords.data(), dwords.size()) == slmp::Error::InvalidArgument);
        assert(plc.writeDWords(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(0)), dwords.data(), dwords.size()) == slmp::Error::InvalidArgument);

        assert(plc.readRandom(random_word_devices.data(), random_word_devices.size(), words.data(), words.size(),
                              nullptr, 0, nullptr, 0) == slmp::Error::InvalidArgument);
        assert(plc.writeRandomWords(random_word_devices.data(), words.data(), 81U,
                                    nullptr, nullptr, 0) == slmp::Error::InvalidArgument);
        assert(plc.writeRandomWords(nullptr, nullptr, 0,
                                    random_dword_devices.data(), dwords.data(), random_dword_devices.size()) == slmp::Error::InvalidArgument);
        assert(plc.writeRandomBits(random_bit_devices.data(), random_bits, 95U) == slmp::Error::InvalidArgument);

        const slmp::DeviceBlockRead read_blocks[] = {
            slmp::dev::blockRead(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(0)), 961U),
        };
        const slmp::DeviceBlockWrite write_blocks[] = {
            slmp::dev::blockWrite(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(8000)), words.data(), 952U),
        };
        assert(plc.readBlock(read_blocks, 1, nullptr, 0, words.data(), words.size(), nullptr, 0) == slmp::Error::InvalidArgument);
        assert(plc.writeBlock(write_blocks, 1, nullptr, 0) == slmp::Error::InvalidArgument);

        const slmp::ExtendedDeviceSpec module =
            slmp::ExtendedDeviceSpec::moduleBuf(0x03E0, false, 0);
        assert(plc.readWordsExtended(module, 961, words.data(), words.size()) == slmp::Error::InvalidArgument);
        assert(plc.writeWordsExtended(module, words.data(), words.size()) == slmp::Error::InvalidArgument);
        assert(plc.readRandomExt(ext_word_devices.data(), ext_word_devices.size(), words.data(), words.size(),
                                 nullptr, 0, nullptr, 0) == slmp::Error::InvalidArgument);
        assert(plc.writeRandomWordsExt(ext_write_word_devices.data(), words.data(), ext_write_word_devices.size(),
                                       nullptr, nullptr, 0) == slmp::Error::InvalidArgument);
        assert(plc.writeRandomWordsExt(ext_weight_word_devices.data(), words.data(), ext_weight_word_devices.size(),
                                       ext_weight_dword_devices.data(), dwords.data(), ext_weight_dword_devices.size()) == slmp::Error::InvalidArgument);
        assert(plc.writeRandomBitsExt(ext_bit_devices.data(), random_bits, ext_bit_devices.size()) == slmp::Error::InvalidArgument);
        assert(plc.registerMonitorDevicesExt(ext_word_devices.data(), ext_word_devices.size(), nullptr, 0) == slmp::Error::InvalidArgument);

        assert(transport.writeHistory().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqF);

        bool bits[3585] = {};
        assert(plc.readBits(slmp::dev::M(slmp::PlcProfile::IqF, slmp::dev::dec(0)), 3585, bits, 3585U) == slmp::Error::InvalidArgument);
        assert(plc.writeBits(slmp::dev::M(slmp::PlcProfile::IqF, slmp::dev::dec(0)), bits, 3585U) == slmp::Error::InvalidArgument);
        assert(transport.writeHistory().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[1024] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqF);

        std::vector<slmp::DeviceAddress> random_word_devices(97U, slmp::dev::D(slmp::PlcProfile::IqF, slmp::dev::dec(0)));
        std::vector<uint16_t> words(97U, 0U);
        assert(plc.beginReadRandom(random_word_devices.data(), random_word_devices.size(), words.data(), words.size(),
                                   nullptr, 0, nullptr, 0, 1000U) == slmp::Error::Ok);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[1024] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqF);

        std::vector<slmp::ExtDeviceSpec> ext_word_devices(97U, slmp::ExtDeviceSpec::moduleBuf(0x0000, false, 0));
        std::vector<uint16_t> words(97U, 0U);
        assert(plc.beginReadRandomExt(ext_word_devices.data(), ext_word_devices.size(), words.data(), words.size(),
                                      nullptr, 0, nullptr, 0, 1000U) == slmp::Error::InvalidArgument);
        assert(transport.writeHistory().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        const slmp::PlcProfile profile = slmp::PlcProfile::QnU;
        slmp::SlmpClient plc(
            transport,
            profile,
            slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer));
        uint16_t value = 0U;
        assert(plc.beginReadWords(
                   slmp::DeviceAddress{profile, slmp::DeviceCode::D, 0xFFFFFFUL},
                   1U,
                   &value,
                   1U,
                   1000U) == slmp::Error::Ok);
        plc.close();
        assert(plc.beginReadWords(
                   slmp::DeviceAddress{profile, slmp::DeviceCode::D, 0x1000000UL},
                   1U,
                   &value,
                   1U,
                   1000U) == slmp::Error::InvalidArgument);
        assert(transport.writeHistory().empty());
    }
}

void testTransportFailuresAndReconnectHelper() {
    {
        MockTransport default_transport;
        uint8_t default_tx[64] = {};
        uint8_t default_rx[64] = {};
        slmp::SlmpClient default_client(
            default_transport,
            slmp::PlcProfile::IqR,
            slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
            default_tx,
            sizeof(default_tx),
            default_rx,
            sizeof(default_rx)
        );
        default_transport.close();
        default_transport.queueConnectResult(false);
        default_transport.queueConnectResult(false);
        default_transport.queueConnectResult(true);

        slmp::ReconnectHelper default_reconnect(default_client, "192.168.250.100", 1025);
        assert(default_reconnect.valid());
        assert(!default_reconnect.ensureConnected(0U));
        assert(default_transport.connectCalls() == 1U);
        assert(!default_reconnect.ensureConnected(2999U));
        assert(default_transport.connectCalls() == 1U);
        assert(!default_reconnect.ensureConnected(3000U));
        assert(default_transport.connectCalls() == 2U);
        assert(!default_reconnect.ensureConnected(5999U));
        assert(default_transport.connectCalls() == 2U);
        assert(default_reconnect.ensureConnected(6000U));
        assert(default_transport.connectCalls() == 3U);
        assert(default_transport.writeHistory().empty());
    }

    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);

    transport.close();
    transport.queueConnectResult(false);
    transport.queueConnectResult(true);

    slmp::ReconnectHelper reconnect(
        plc,
        "192.168.250.100",
        1025,
        slmp::ReconnectOptions{1000}
    );

    assert(!reconnect.ensureConnected(0));
    assert(!reconnect.consumeConnectedEdge());
    assert(!reconnect.ensureConnected(500));
    assert(reconnect.ensureConnected(1000));
    assert(reconnect.consumeConnectedEdge());
    assert(!reconnect.consumeConnectedEdge());

    transport.setFailNextRead();
    slmp::TypeNameInfo type_name = {};
    assert(plc.readTypeName(type_name) == slmp::Error::TransportError);
    assert(plc.lastError() == slmp::Error::TransportError);
    const size_t writes_before_reconnect = transport.writeHistory().size();

    transport.queueConnectResult(true);
    reconnect.forceReconnect(1200);
    assert(reconnect.ensureConnected(1200));
    assert(reconnect.consumeConnectedEdge());
    assert(transport.writeHistory().size() == writes_before_reconnect);

    MockTransport invalid_transport;
    uint8_t invalid_tx[64] = {};
    uint8_t invalid_rx[64] = {};
    slmp::SlmpClient invalid_client(
        invalid_transport,
        slmp::PlcProfile::IqR,
        slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
        invalid_tx,
        sizeof(invalid_tx),
        invalid_rx,
        sizeof(invalid_rx)
    );
    invalid_transport.close();
    slmp::ReconnectHelper invalid_reconnect(
        invalid_client,
        "192.168.250.100",
        1025,
        slmp::ReconnectOptions{0U}
    );
    assert(!invalid_reconnect.valid());
    assert(!invalid_reconnect.ensureConnected(0U));
}

void testOverhaulContractGuards() {
    MockTransport transport;
    uint8_t tx_buffer[2048] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(
        transport,
        slmp::PlcProfile::IqF,
        slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
        tx_buffer,
        sizeof(tx_buffer),
        rx_buffer,
        sizeof(rx_buffer)
    );

    uint16_t value = 0U;
    assert(plc.readOneWord(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)), value) ==
           slmp::Error::InvalidArgument);
    assert(transport.lastWrite().empty());

    slmp::highlevel::AddressSpec parsed{};
    assert(slmp::highlevel::parseAddressSpec("X10:BIT", slmp::PlcProfile::IqR, parsed) == slmp::Error::Ok);
    char formatted[32] = {};
    assert(slmp::highlevel::formatAddressSpec(parsed, slmp::PlcProfile::IqF, formatted, sizeof(formatted)) ==
           slmp::Error::InvalidArgument);

    slmp::highlevel::ReadPlan plan;
    assert(slmp::highlevel::compileReadPlan({"D100:U"}, slmp::PlcProfile::IqR, plan) == slmp::Error::Ok);
    slmp::highlevel::Snapshot snapshot;
    assert(slmp::highlevel::readNamed(plc, plan, snapshot) == slmp::Error::InvalidArgument);
    assert(transport.lastWrite().empty());

    slmp::highlevel::ReadPlan non_batchable_plan;
    assert(slmp::highlevel::compileReadPlan(
               {"D100:U", "D101:D"}, slmp::PlcProfile::IqR, non_batchable_plan) ==
           slmp::Error::Ok);
    assert(non_batchable_plan.profile == slmp::PlcProfile::IqR);
    assert(non_batchable_plan.entries.size() == 2U);
    assert(non_batchable_plan.entries[0].address == "D100:U");
    assert(non_batchable_plan.entries[1].address == "D101:D");
    assert(non_batchable_plan.word_devices.size() == 1U);
    assert(non_batchable_plan.dword_devices.size() == 1U);
    assert(slmp::highlevel::compileReadPlan({"TS10:BIT"}, slmp::PlcProfile::IqF, non_batchable_plan) ==
           slmp::Error::InvalidArgument);
    assert(non_batchable_plan.profile == slmp::PlcProfile::IqR);
    assert(non_batchable_plan.entries.size() == 2U);
    assert(non_batchable_plan.entries[0].address == "D100:U");
    assert(non_batchable_plan.entries[1].address == "D101:D");
    assert(non_batchable_plan.word_devices.size() == 1U);
    assert(non_batchable_plan.dword_devices.size() == 1U);
    assert(slmp::highlevel::compileReadPlan({"LTN10:D"}, slmp::PlcProfile::IqR, non_batchable_plan) ==
           slmp::Error::InvalidArgument);
    assert(slmp::highlevel::compileReadPlan({}, slmp::PlcProfile::IqR, non_batchable_plan) ==
           slmp::Error::InvalidArgument);
    assert(non_batchable_plan.entries.size() == 2U);
    assert(non_batchable_plan.entries[0].address == "D100:U");
    assert(non_batchable_plan.entries[1].address == "D101:D");
    assert(transport.lastWrite().empty());

    assert(plc.timeoutMs() == 3000U);
    assert(plc.setTimeoutMs(0U) == slmp::Error::InvalidArgument);
    assert(plc.timeoutMs() == 3000U);

    assert(plc.remoteRun(
               static_cast<slmp::SlmpClient::RemoteMode>(0x9999U),
               slmp::SlmpClient::RemoteClearMode::NoClear) == slmp::Error::InvalidArgument);
    assert(plc.remoteRun(
               slmp::SlmpClient::RemoteMode::Normal,
               static_cast<slmp::SlmpClient::RemoteClearMode>(0x9999U)) == slmp::Error::InvalidArgument);
    assert(plc.remotePause(static_cast<slmp::SlmpClient::RemoteMode>(0x9999U)) == slmp::Error::InvalidArgument);
    assert(transport.lastWrite().empty());

    const slmp::DeviceAddress word_device = slmp::dev::D(slmp::PlcProfile::IqF, slmp::dev::dec(100));
    const slmp::DeviceAddress dword_device = slmp::dev::D(slmp::PlcProfile::IqF, slmp::dev::dec(100));
    const uint16_t word_value = 1U;
    const uint32_t dword_value = 2U;
    assert(plc.writeRandomWords(&word_device, &word_value, 1U, &dword_device, &dword_value, 1U) ==
           slmp::Error::InvalidArgument);

    const slmp::DeviceAddress duplicate_bits[] = {
        slmp::dev::M(slmp::PlcProfile::IqF, slmp::dev::dec(10)),
        slmp::dev::M(slmp::PlcProfile::IqF, slmp::dev::dec(10)),
    };
    const bool bit_values[] = {true, false};
    assert(plc.writeRandomBits(duplicate_bits, bit_values, 2U) == slmp::Error::InvalidArgument);

    const uint16_t block_values_a[] = {1U, 2U};
    const uint16_t block_values_b[] = {3U, 4U};
    const slmp::DeviceBlockWrite overlapping_blocks[] = {
        slmp::dev::blockWrite(slmp::dev::D(slmp::PlcProfile::IqF, slmp::dev::dec(100)), block_values_a, 2U),
        slmp::dev::blockWrite(slmp::dev::D(slmp::PlcProfile::IqF, slmp::dev::dec(101)), block_values_b, 2U),
    };
    assert(plc.writeBlock(overlapping_blocks, 2U, nullptr, 0U) == slmp::Error::InvalidArgument);
    assert(transport.lastWrite().empty());

    MockTransport long_timer_transport;
    uint8_t long_timer_tx[128] = {};
    uint8_t long_timer_rx[128] = {};
    slmp::SlmpClient long_timer_client(
        long_timer_transport,
        slmp::PlcProfile::IqR,
        slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
        long_timer_tx,
        sizeof(long_timer_tx),
        long_timer_rx,
        sizeof(long_timer_rx)
    );
    slmp::LongTimerResult long_timer_results[241] = {};
    assert(long_timer_client.readLongTimer(-1, 1, long_timer_results, 241U) == slmp::Error::InvalidArgument);
    assert(long_timer_client.readLongTimer(0, 0, long_timer_results, 241U) == slmp::Error::InvalidArgument);
    assert(long_timer_client.readLongTimer(0, 241, long_timer_results, 241U) == slmp::Error::InvalidArgument);
    assert(long_timer_client.readLongRetentiveTimer(0, 16385, long_timer_results, 241U) == slmp::Error::InvalidArgument);
    assert(long_timer_transport.lastWrite().empty());

    long_timer_transport.queueResponse(makeResponse(makeGenericRequestWithSerial(0U, 0x0401U, 0x0002U), 0x0000U, {0x34U, 0x12U, 0x01U, 0x00U, 0x03U, 0x00U, 0x00U, 0x00U}));
    assert(long_timer_client.readLongTimer(10, 1, long_timer_results, 241U) == slmp::Error::Ok);
    assert(long_timer_results[0].current_value == 0x00011234U);
    assert(readLe32(long_timer_transport.lastWrite().data() + 19U) == 10U);
    assert(readLe16(long_timer_transport.lastWrite().data() + 23U) == static_cast<uint16_t>(slmp::DeviceCode::LTN));
    assert(readLe16(long_timer_transport.lastWrite().data() + 25U) == 4U);

    long_timer_transport.queueResponse(makeResponse(makeGenericRequestWithSerial(1U, 0x0401U, 0x0002U), 0x0000U, {0x78U, 0x56U, 0x02U, 0x00U, 0x01U, 0x00U, 0x00U, 0x00U}));
    assert(long_timer_client.readLongRetentiveTimer(0, 1, long_timer_results, 241U) == slmp::Error::Ok);
    assert(readLe32(long_timer_transport.lastWrite().data() + 19U) == 0U);
    assert(readLe16(long_timer_transport.lastWrite().data() + 23U) == static_cast<uint16_t>(slmp::DeviceCode::LSTN));
    assert(readLe16(long_timer_transport.lastWrite().data() + 25U) == 4U);

    static const uint16_t label_chars[] = {'V', 'a', 'r'};
    const slmp::LabelName label{label_chars, 3U};
    slmp::LabelRandomReadResult label_result{};
    size_t label_result_count = 0U;
    assert(plc.readRandomLabels(&label, 1U, &label_result, 1U, &label_result_count, 8U, nullptr, 1U) ==
           slmp::Error::InvalidArgument);
    const slmp::LabelName empty_label{nullptr, 0U};
    assert(plc.readRandomLabels(&empty_label, 1U, &label_result, 1U, &label_result_count, 8U) ==
           slmp::Error::InvalidArgument);
    assert(transport.lastWrite().empty());

    std::vector<std::string> oversized;
    for (size_t i = 0U; i < 193U; ++i) oversized.push_back("D" + std::to_string(i) + ":U");
    assert(slmp::highlevel::readNamed(plc, oversized, snapshot) ==
           slmp::Error::InvalidArgument);
    assert(transport.lastWrite().empty());
}

void testProtocolFailures() {
    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse({
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x02, 0x00, 0x00, 0x00
        });
        slmp::TypeNameInfo type_name = {};
        assert(plc.readTypeName(type_name) == slmp::Error::ProtocolError);
        assert(!plc.connected());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse({
            0xD4, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x02, 0x00, 0x00, 0x00
        });
        transport.queueResponse({
            0xD4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x12, 0x00, 0x00, 0x00,
            'Q', '0', '3', 'U', 'D', 'V', 'C', 'P', 'U', ' ', ' ', ' ', ' ', ' ', ' ', ' '
        });
        slmp::TypeNameInfo type_name = {};
        assert(plc.readTypeName(type_name) == slmp::Error::Ok);
        assert(plc.connected());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse({
            0xD4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x01, 0x00, 0x00
        });
        slmp::TypeNameInfo type_name = {};
        assert(plc.readTypeName(type_name) == slmp::Error::ProtocolError);
        assert(!plc.connected());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[14] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse({
            0xD4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x14, 0x00
        });
        slmp::TypeNameInfo type_name = {};
        assert(plc.readTypeName(type_name) == slmp::Error::BufferTooSmall);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.setFailNextWrite();
        slmp::TypeNameInfo type_name = {};
        assert(plc.readTypeName(type_name) == slmp::Error::TransportError);
    }
}

void testResponseIdentityAndAbsoluteDeadline() {
    struct FrameCase {
        slmp::PlcProfile profile;
        slmp::FrameType frame;
    };
    const FrameCase frames[] = {
        {slmp::PlcProfile::IqR, slmp::FrameType::Frame4E},
        {slmp::PlcProfile::IqF, slmp::FrameType::Frame3E},
    };
    const slmp::TargetAddress target{0x12U, 0x34U, 0x5678U, 0x9AU};

    for (const FrameCase& frame_case : frames) {
        for (size_t route_field = 0U; route_field < 4U; ++route_field) {
            MockTransport transport;
            uint8_t tx_buffer[128] = {};
            uint8_t rx_buffer[128] = {};
            slmp::SlmpClient plc(
                transport,
                frame_case.profile,
                target,
                tx_buffer,
                sizeof(tx_buffer),
                rx_buffer,
                sizeof(rx_buffer)
            );
            assert(plc.frameType() == frame_case.frame);

            uint16_t value = 0U;
            const uint32_t started_at = 1000U;
            assert(plc.beginReadWords(
                       slmp::dev::D(frame_case.profile, slmp::dev::dec(100)),
                       1U,
                       &value,
                       1U,
                       started_at) == slmp::Error::Ok);
            plc.update(started_at);
            const std::vector<uint8_t> request = transport.lastWrite();
            const std::vector<uint8_t> matching = makeResponseForRequest(request, 0x0000U, {0x34U, 0x12U});
            std::vector<uint8_t> foreign = matching;
            const size_t route_offset = frame_case.frame == slmp::FrameType::Frame4E ? 6U : 2U;
            switch (route_field) {
                case 0U: foreign[route_offset] ^= 0x01U; break;
                case 1U: foreign[route_offset + 1U] ^= 0x01U; break;
                case 2U: foreign[route_offset + 2U] ^= 0x01U; break;
                case 3U: foreign[route_offset + 4U] ^= 0x01U; break;
                default: assert(false); break;
            }
            transport.queueResponse(foreign);
            transport.queueResponse(matching);
            driveAsyncUntilIdle(plc, started_at);

            assert(plc.lastError() == slmp::Error::Ok);
            assert(value == 0x1234U);
            assert(plc.connected());
            assert(plc.trafficStats().rx_bytes == foreign.size() + matching.size());
        }
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::IqR,
            target,
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer)
        );
        uint16_t value = 0U;
        const uint32_t started_at = 2000U;
        assert(plc.beginReadWords(
                   slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)),
                   1U,
                   &value,
                   1U,
                   started_at) == slmp::Error::Ok);
        plc.update(started_at);
        const std::vector<uint8_t> request = transport.lastWrite();
        const std::vector<uint8_t> matching = makeResponse(request, 0x0000U, {0x78U, 0x56U});
        std::vector<uint8_t> wrong_serial = matching;
        wrong_serial[2] ^= 0x01U;
        transport.queueResponse(wrong_serial);
        transport.queueResponse(matching);
        driveAsyncUntilIdle(plc, started_at);
        assert(plc.lastError() == slmp::Error::Ok);
        assert(value == 0x5678U);
        assert(plc.trafficStats().rx_bytes == wrong_serial.size() + matching.size());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::IqR,
            target,
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer)
        );
        uint16_t value = 0U;
        const uint32_t started_at = 2500U;
        assert(plc.beginReadWords(
                   slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)),
                   1U,
                   &value,
                   1U,
                   started_at) == slmp::Error::Ok);
        plc.update(started_at);
        const std::vector<uint8_t> request = transport.lastWrite();
        const std::vector<uint8_t> matching = makeResponse(request, 0x0000U, {0x34U, 0x12U});
        std::vector<uint8_t> oversized_foreign = makeResponse(
            request,
            0x0000U,
            std::vector<uint8_t>(256U, 0xA5U)
        );
        oversized_foreign[7] ^= 0x01U;
        assert(oversized_foreign.size() > sizeof(rx_buffer));
        transport.queueResponse(oversized_foreign);
        transport.queueResponse(matching);
        driveAsyncUntilIdle(plc, started_at);
        assert(plc.lastError() == slmp::Error::Ok);
        assert(plc.connected());
        assert(value == 0x1234U);
        assert(plc.lastResponseFrameLength() == matching.size());
        assert(plc.trafficStats().rx_bytes == oversized_foreign.size() + matching.size());
    }

    {
        MockTransport transport;
        transport.setMaxReadSize(1U);
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::IqR,
            target,
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer)
        );
        assert(plc.setTimeoutMs(100U) == slmp::Error::Ok);
        uint16_t value = 0U;
        const uint32_t started_at = 2700U;
        assert(plc.beginReadWords(
                   slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)),
                   1U,
                   &value,
                   1U,
                   started_at) == slmp::Error::Ok);
        plc.update(started_at);
        const std::vector<uint8_t> request = transport.lastWrite();
        const std::vector<uint8_t> matching = makeResponse(request, 0x0000U, {0x78U, 0x56U});
        std::vector<uint8_t> foreign = matching;
        foreign[6] ^= 0x01U;
        transport.queueResponse(foreign);
        transport.queueResponse(matching);
        for (uint32_t elapsed = 1U; elapsed < 100U && plc.isBusy(); ++elapsed) {
            plc.update(started_at + elapsed);
        }
        assert(!plc.isBusy());
        assert(plc.lastError() == slmp::Error::Ok);
        assert(value == 0x5678U);
        assert(plc.trafficStats().rx_bytes == foreign.size() + matching.size());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::IqR,
            target,
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer)
        );
        assert(plc.setTimeoutMs(10U) == slmp::Error::Ok);
        uint16_t value = 0U;
        const uint32_t started_at = 3000U;
        assert(plc.beginReadWords(
                   slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)),
                   1U,
                   &value,
                   1U,
                   started_at) == slmp::Error::Ok);
        plc.update(started_at);
        const std::vector<uint8_t> request = transport.lastWrite();
        std::vector<uint8_t> wrong_serial = makeResponse(request, 0x0000U, {0x34U, 0x12U});
        wrong_serial[2] ^= 0x01U;
        for (size_t index = 0U; index < 20U; ++index) {
            transport.queueResponse(wrong_serial);
        }
        for (uint32_t elapsed = 1U; elapsed <= 10U && plc.isBusy(); ++elapsed) {
            plc.update(started_at + elapsed);
        }
        assert(!plc.isBusy());
        assert(plc.lastError() == slmp::Error::Timeout);
        assert(plc.lastOutcomeUnknownReason() == slmp::Error::Ok);
        assert(!plc.connected());
        assert(value == 0U);
        assert(plc.trafficStats().rx_bytes > 0U);
        assert(plc.trafficStats().rx_bytes < wrong_serial.size() * 20U);
    }

    {
        MockTransport transport;
        transport.setMaxWriteSize(1U);
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::IqR,
            target,
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer)
        );
        assert(plc.setTimeoutMs(5U) == slmp::Error::Ok);
        uint16_t value = 0U;
        const uint32_t started_at = 4000U;
        assert(plc.beginReadWords(
                   slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)),
                   1U,
                   &value,
                   1U,
                   started_at) == slmp::Error::Ok);
        for (uint32_t elapsed = 0U; elapsed <= 5U && plc.isBusy(); ++elapsed) {
            plc.update(started_at + elapsed);
        }
        assert(!plc.isBusy());
        assert(plc.lastError() == slmp::Error::Timeout);
        assert(plc.lastOutcomeUnknownReason() == slmp::Error::Ok);
        assert(!plc.connected());
        assert(plc.trafficStats().request_count == 0U);
        assert(plc.trafficStats().tx_bytes == 0U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::IqR,
            target,
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer)
        );
        assert(plc.setTimeoutMs(10U) == slmp::Error::Ok);
        uint16_t value = 0U;
        const uint32_t started_at = 0xFFFFFFFCU;
        assert(plc.beginReadWords(
                   slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)),
                   1U,
                   &value,
                   1U,
                   started_at) == slmp::Error::Ok);
        plc.update(started_at);
        plc.update(3U);
        assert(plc.isBusy());
        plc.update(6U);
        assert(!plc.isBusy());
        assert(plc.lastError() == slmp::Error::Timeout);
        assert(plc.lastOutcomeUnknownReason() == slmp::Error::Ok);
        assert(!plc.connected());
    }
}

void testTimeoutCloseAndOutcomeUnknownClassification() {
    const slmp::TargetAddress target{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    const slmp::DeviceAddress device =
        slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100));

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target,
                             tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.setTimeoutMs(5U) == slmp::Error::Ok);
        const uint16_t value = 0x1234U;
        assert(plc.beginWriteWords(device, &value, 1U, 5U) == slmp::Error::Ok);
        plc.update(5U);
        assert(plc.trafficStats().request_count == 1U);
        plc.update(10U);
        assert(!plc.isBusy());
        assert(!plc.connected());
        assert(plc.lastError() == slmp::Error::OutcomeUnknown);
        assert(plc.lastOutcomeUnknownReason() == slmp::Error::Timeout);
        assert(std::string(slmp::errorString(plc.lastError())) == "outcome_unknown");
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target,
                             tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.setTimeoutMs(5U) == slmp::Error::Ok);
        const uint16_t value = 0x1234U;
        assert(plc.beginWriteWords(device, &value, 1U, 100U) == slmp::Error::Ok);
        transport.setMaxWriteSize(0U);
        plc.update(105U);
        assert(plc.isBusy());
        plc.update(110U);
        assert(!plc.isBusy());
        assert(transport.writeHistory().empty());
        assert(plc.lastError() == slmp::Error::Timeout);
        assert(plc.lastOutcomeUnknownReason() == slmp::Error::Ok);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target,
                             tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        const uint16_t value = 0x1234U;
        assert(plc.beginWriteWords(device, &value, 1U, 200U) == slmp::Error::Ok);
        plc.update(200U);
        plc.close();
        assert(!plc.isBusy());
        assert(plc.lastError() == slmp::Error::OutcomeUnknown);
        assert(plc.lastOutcomeUnknownReason() == slmp::Error::Closed);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target,
                             tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        uint16_t value = 0U;
        assert(plc.beginReadWords(device, 1U, &value, 1U, 300U) == slmp::Error::Ok);
        assert(plc.lastError() == slmp::Error::Ok);
        assert(plc.beginReadWords(device, 1U, &value, 1U, 301U) == slmp::Error::Busy);
        assert(plc.lastError() == slmp::Error::Ok);
        assert(!plc.connect("192.0.2.1", 1025U));
        assert(plc.lastError() == slmp::Error::Busy);
        assert(plc.isBusy());
        assert(transport.connectCalls() == 0U);
        assert(transport.closeCalls() == 0U);
        plc.close();
        assert(plc.lastError() == slmp::Error::Closed);
        assert(plc.lastOutcomeUnknownReason() == slmp::Error::Ok);
    }

    assert(std::string(slmp::errorString(slmp::Error::Timeout)) == "timeout");
    assert(std::string(slmp::errorString(slmp::Error::Closed)) == "closed");
    assert(std::string(slmp::errorString(slmp::Error::Busy)) == "busy");
}

void testTimeoutConfigurationIsIdleOnlyAndActiveDeadlineIsImmutable() {
    const slmp::TargetAddress target{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    const slmp::DeviceAddress device =
        slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100));

    {
        MockTransport transport;
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        for (uint32_t timeout : {1U, 1234U, UINT32_MAX}) {
            assert(plc.setTimeoutMs(timeout) == slmp::Error::Ok);
            assert(plc.timeoutMs() == timeout);
        }
        assert(plc.setTimeoutMs(0U) == slmp::Error::InvalidArgument);
        assert(plc.timeoutMs() == UINT32_MAX);
    }

    {
        MockTransport transport;
        transport.setMaxWriteSize(0U);
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        assert(plc.setTimeoutMs(10U) == slmp::Error::Ok);
        uint16_t value = 0U;
        assert(plc.beginReadWords(device, 1U, &value, 1U, 1U) == slmp::Error::Ok);
        assert(plc.setTimeoutMs(1000U) == slmp::Error::Busy);
        assert(plc.setTimeoutMs(0U) == slmp::Error::Busy);
        assert(plc.timeoutMs() == 10U);
        assert(plc.setPlcProfile(slmp::PlcProfile::IqF) == slmp::Error::Busy);
        assert(plc.setManualProfile(
            slmp::PlcProfile::IqR,
            slmp::FrameType::Frame3E,
            slmp::CompatibilityMode::iQR) == slmp::Error::Busy);
        plc.update(100U);
        assert(plc.isBusy());
        assert(plc.setTimeoutMs(1U) == slmp::Error::Busy);
        plc.update(109U);
        assert(plc.isBusy());
        plc.update(110U);
        assert(!plc.isBusy());
        assert(plc.lastError() == slmp::Error::Timeout);
        assert(plc.timeoutMs() == 10U);
    }

    {
        MockTransport transport;
        transport.setMaxWriteSize(1U);
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        assert(plc.setTimeoutMs(10U) == slmp::Error::Ok);
        const uint16_t value = 0x1234U;
        assert(plc.beginWriteWords(device, &value, 1U, 0U) == slmp::Error::Ok);
        plc.update(100U);
        assert(plc.isBusy());
        assert(plc.setTimeoutMs(1000U) == slmp::Error::Busy);
        assert(plc.timeoutMs() == 10U);
        plc.update(109U);
        assert(plc.isBusy());
        plc.update(110U);
        assert(!plc.isBusy());
        assert(plc.lastError() == slmp::Error::OutcomeUnknown);
        assert(plc.lastOutcomeUnknownReason() == slmp::Error::Timeout);
    }

    {
        MockTransport transport;
        transport.setMaxWriteSize(0U);
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        assert(plc.setTimeoutMs(10U) == slmp::Error::Ok);
        uint16_t value = 0U;
        assert(plc.beginReadWords(device, 1U, &value, 1U, 123U) == slmp::Error::Ok);
        plc.update(UINT32_MAX - 5U);
        assert(plc.setTimeoutMs(UINT32_MAX) == slmp::Error::Busy);
        plc.update(3U);
        assert(plc.isBusy());
        assert(plc.setTimeoutMs(1U) == slmp::Error::Busy);
        plc.update(4U);
        assert(!plc.isBusy());
        assert(plc.lastError() == slmp::Error::Timeout);
        assert(plc.timeoutMs() == 10U);
    }

    {
        MockTransport transport;
        transport.setMaxReadSize(1U);
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        assert(plc.setTimeoutMs(20U) == slmp::Error::Ok);
        transport.queueResponse(
            makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0x34U, 0x12U}));
        uint16_t value = 0U;
        assert(plc.beginReadWords(device, 1U, &value, 1U, 0U) == slmp::Error::Ok);
        plc.update(200U);
        assert(plc.setTimeoutMs(1U) == slmp::Error::Busy);
        for (size_t step = 0U; step < 64U && plc.isBusy(); ++step) {
            assert(plc.setTimeoutMs(step % 2U == 0U ? 1U : 1000U) == slmp::Error::Busy);
            plc.update(201U);
        }
        assert(!plc.isBusy());
        assert(plc.lastError() == slmp::Error::Ok);
        assert(value == 0x1234U);
        assert(plc.timeoutMs() == 20U);
    }

    {
        MockTransport transport;
        uint8_t tx[256] = {};
        uint8_t rx[256] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        assert(plc.setTimeoutMs(20U) == slmp::Error::Ok);
        std::vector<uint8_t> foreign =
            makeResponse(makeGenericRequestWithSerial(1U, 0x0401U, 0x0002U), 0x0000U, {0x11U, 0x11U});
        transport.queueResponse(foreign);
        transport.queueResponse(
            makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0x78U, 0x56U}));
        uint16_t value = 0U;
        assert(plc.beginReadWords(device, 1U, &value, 1U, 0U) == slmp::Error::Ok);
        for (size_t step = 0U; step < 16U && plc.isBusy(); ++step) {
            plc.update(300U);
            if (plc.isBusy()) {
                assert(plc.setTimeoutMs(step % 2U == 0U ? 1U : 1000U) == slmp::Error::Busy);
            }
        }
        assert(!plc.isBusy());
        assert(plc.lastError() == slmp::Error::Ok);
        assert(value == 0x5678U);
        assert(plc.timeoutMs() == 20U);
    }

    {
        MockTransport transport;
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        assert(plc.setTimeoutMs(20U) == slmp::Error::Ok);
        slmp::Error valid_attempt = slmp::Error::Ok;
        slmp::Error zero_attempt = slmp::Error::Ok;
        uint32_t observed_timeout = 0U;
        transport.setWriteHook([&]() {
            valid_attempt = plc.setTimeoutMs(1U);
            zero_attempt = plc.setTimeoutMs(0U);
            observed_timeout = plc.timeoutMs();
        });
        transport.queueResponse(
            makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0xBCU, 0x9AU}));
        uint16_t value = 0U;
        assert(plc.readWords(device, 1U, &value, 1U) == slmp::Error::Ok);
        assert(valid_attempt == slmp::Error::Busy);
        assert(zero_attempt == slmp::Error::Busy);
        assert(observed_timeout == 20U);
        assert(plc.timeoutMs() == 20U);
        assert(value == 0x9ABCU);
    }
}

void testForeignResponseThenMalformedResponseInvalidatesSession() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    const slmp::TargetAddress target{0x12U, 0x34U, 0x5678U, 0x9AU};
    slmp::SlmpClient plc(
        transport,
        slmp::PlcProfile::IqR,
        target,
        tx_buffer,
        sizeof(tx_buffer),
        rx_buffer,
        sizeof(rx_buffer)
    );

    uint16_t value = 0U;
    const uint32_t started_at = 5000U;
    assert(plc.beginReadWords(
               slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)),
               1U,
               &value,
               1U,
               started_at) == slmp::Error::Ok);
    plc.update(started_at);
    const std::vector<uint8_t> request = transport.lastWrite();
    const std::vector<uint8_t> matching = makeResponse(request, 0x0000U, {0x34U, 0x12U});
    std::vector<uint8_t> foreign = matching;
    foreign[7] ^= 0x01U;
    std::vector<uint8_t> malformed = matching;
    malformed[4] = 0x01U;
    transport.queueResponse(foreign);
    transport.queueResponse(malformed);
    transport.queueResponse(matching);
    driveAsyncUntilIdle(plc, started_at);

    assert(plc.lastError() == slmp::Error::ProtocolError);
    assert(!plc.connected());
    assert(value == 0U);
    assert(plc.trafficStats().rx_bytes == foreign.size());

    MockTransport payload_transport;
    uint8_t payload_tx[128] = {};
    uint8_t payload_rx[128] = {};
    slmp::SlmpClient payload_plc(
        payload_transport,
        slmp::PlcProfile::IqR,
        target,
        payload_tx,
        sizeof(payload_tx),
        payload_rx,
        sizeof(payload_rx)
    );
    uint16_t payload_value = 0U;
    assert(payload_plc.beginReadWords(
               slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)),
               1U,
               &payload_value,
               1U,
               started_at) == slmp::Error::Ok);
    payload_plc.update(started_at);
    payload_transport.queueResponse(makeResponse(payload_transport.lastWrite(), 0x0000U, {}));
    driveAsyncUntilIdle(payload_plc, started_at);
    assert(payload_plc.lastError() == slmp::Error::ProtocolError);
    assert(!payload_plc.connected());
}

void testPayloadValidationFailures() {
    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const std::vector<uint8_t> request = {
            0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0C, 0x00, 0x10, 0x00,
            0x01, 0x04, 0x02, 0x00
        };
        transport.queueResponse(makeResponse(request, 0x0000, {0x34, 0x12}));
        uint16_t words[2] = {};
        assert(plc.readWords(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)), 2, words, 2) == slmp::Error::ProtocolError);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const std::vector<uint8_t> request = {
            0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0C, 0x00, 0x10, 0x00,
            0x01, 0x04, 0x03, 0x00
        };
        transport.queueResponse(makeResponse(request, 0x0000, {}));
        bool value = false;
        assert(plc.readOneBit(slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(100)), value) == slmp::Error::ProtocolError);
    }
}

void testAsyncApi() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);

    const std::vector<uint8_t> provisional_request = {
        0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0E, 0x00, 0x10, 0x00,
        0x01, 0x04, 0x02, 0x00, 0x64, 0x00, 0x00, 0x00, 0xA8, 0x00, 0x02, 0x00
    };
    transport.queueResponse(makeResponse(provisional_request, 0x0000, {0x34, 0x12, 0x78, 0x56}));

    uint16_t words[2] = {};
    uint32_t now = 1000;
    assert(plc.beginReadWords(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)), 2, words, 2, now) == slmp::Error::Ok);
    assert(plc.isBusy());

    // Progress state machine
    plc.update(now); // Sends
    assert(plc.isBusy());
    plc.update(now); // Receives prefix
    assert(plc.isBusy());
    plc.update(now); // Receives body
    assert(!plc.isBusy());

    assert(plc.lastError() == slmp::Error::Ok);
    assert(words[0] == 0x1234U);
    assert(words[1] == 0x5678U);
}

void testAsyncFloat32Api() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);

    const std::vector<uint8_t> provisional_request = {
        0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0E, 0x00, 0x10, 0x00,
        0x01, 0x04, 0x02, 0x00, 0x64, 0x00, 0x00, 0x00, 0xA8, 0x00, 0x02, 0x00
    };
    transport.queueResponse(makeResponse(provisional_request, 0x0000, {0x00, 0x00, 0xC0, 0x3F}));

    float value = 0.0f;
    uint32_t now = 1000;
    assert(plc.beginReadFloat32s(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)), 1, &value, 1, now) == slmp::Error::Ok);
    assert(plc.isBusy());
    plc.update(now);
    plc.update(now);
    plc.update(now);
    assert(!plc.isBusy());

    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    assert(bits == 0x3FC00000UL);
}

void testFrame3E() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqF);
    assert(plc.frameType() == slmp::FrameType::Frame3E);

    const std::vector<uint8_t> expected_request = {
        0x50, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0C, 0x00, 0x10, 0x00, 0x01, 0x04, 0x00, 0x00,
        0x64, 0x00, 0x00, 0xA8, 0x02, 0x00
    };
    transport.queueResponse(makeResponse3E(expected_request, 0x0000, {0x34, 0x12, 0x78, 0x56}));

    uint16_t words[2] = {};
    assert(plc.readWords(slmp::dev::D(slmp::PlcProfile::IqF, slmp::dev::dec(100)), 2, words, 2) == slmp::Error::Ok);
    assert(words[0] == 0x1234U);
    assert(words[1] == 0x5678U);
    assert(plc.lastRequestFrameLength() == 21U);
    assert(plc.lastResponseFrameLength() == 15U);
    assert(transport.lastWrite().size() == 21U);
    assert(transport.lastWrite()[0] == 0x50);
    assert(transport.lastWrite()[1] == 0x00);
    assert(transport.lastWrite()[2] == 0x00); // Network
    assert(transport.lastWrite()[3] == 0xFF); // Station
}

void testHighLevelParserAndTypedHelpers() {
    {
        slmp::highlevel::AddressSpec spec{};
        assert(slmp::highlevel::parseAddressSpec("D100", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::InvalidArgument);
        assert(slmp::highlevel::parseAddressSpec("D100:U", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::Ok);
        assert(spec.device.code() == slmp::DeviceCode::D);
        assert(spec.device.number() == 100U);
        assert(spec.type == slmp::highlevel::ValueType::U16);
        assert(spec.bit_index < 0);
        assert(spec.explicit_type);

        assert(slmp::highlevel::parseAddressSpec("D4294967295:U", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::Ok);
        assert(spec.device.number() == 0xFFFFFFFFUL);
        assert(slmp::highlevel::parseAddressSpec("D4294967296:U", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::InvalidArgument);
        assert(slmp::highlevel::parseAddressSpec("D999999999999999999999999:U", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::InvalidArgument);
        assert(slmp::highlevel::parseAddressSpec("XFFFFFFFF:BIT", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::Ok);
        assert(spec.device.number() == 0xFFFFFFFFUL);
        assert(slmp::highlevel::parseAddressSpec("X100000000:BIT", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::InvalidArgument);
        assert(slmp::highlevel::parseAddressSpec("X37777777777:BIT", slmp::highlevel::PlcProfile::IqF, spec) == slmp::Error::Ok);
        assert(spec.device.number() == 0xFFFFFFFFUL);
        assert(slmp::highlevel::parseAddressSpec("X40000000000:BIT", slmp::highlevel::PlcProfile::IqF, spec) == slmp::Error::InvalidArgument);
    }

    {
        slmp::highlevel::AddressSpec spec{};
        assert(slmp::highlevel::parseAddressSpec("M1000:BIT", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::Ok);
        assert(spec.device.code() == slmp::DeviceCode::M);
        assert(spec.device.number() == 1000U);
        assert(spec.type == slmp::highlevel::ValueType::Bit);
        assert(spec.explicit_type);
    }

    {
        slmp::highlevel::AddressSpec spec{};
        assert(slmp::highlevel::parseAddressSpec("D200:F", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::Ok);
        assert(spec.device.code() == slmp::DeviceCode::D);
        assert(spec.device.number() == 200U);
        assert(spec.type == slmp::highlevel::ValueType::Float32);
        assert(spec.explicit_type);
    }

    {
        slmp::highlevel::AddressSpec spec{};
        assert(slmp::highlevel::parseAddressSpec("D50.A", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::Ok);
        assert(spec.device.code() == slmp::DeviceCode::D);
        assert(spec.device.number() == 50U);
        assert(spec.type == slmp::highlevel::ValueType::Bit);
        assert(spec.bit_index == 10);

        assert(slmp::highlevel::parseAddressSpec("D50.D", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::Ok);
        assert(spec.device.code() == slmp::DeviceCode::D);
        assert(spec.device.number() == 50U);
        assert(spec.type == slmp::highlevel::ValueType::Bit);
        assert(spec.bit_index == 13);
    }

    {
        slmp::highlevel::AddressSpec spec{};
        assert(slmp::highlevel::parseAddressSpec("M1000.0", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::InvalidArgument);
        assert(slmp::highlevel::parseAddressSpec("D100:BIT", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::InvalidArgument);
        assert(slmp::highlevel::parseAddressSpec("D50.10", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::InvalidArgument);
    }

    {
        struct ParseCase {
            const char* address;
            slmp::DeviceCode code;
            slmp::highlevel::ValueType type;
            bool explicit_type;
        };
        const ParseCase parse_cases[] = {
            {"Z100:U", slmp::DeviceCode::Z, slmp::highlevel::ValueType::U16, true},
            {"LZ100:D", slmp::DeviceCode::LZ, slmp::highlevel::ValueType::U32, true},
            {"RD100:U", slmp::DeviceCode::RD, slmp::highlevel::ValueType::U16, true},
            {"LTN100:D", slmp::DeviceCode::LTN, slmp::highlevel::ValueType::U32, true},
            {"LSTN100:D", slmp::DeviceCode::LSTN, slmp::highlevel::ValueType::U32, true},
            {"LCN100:D", slmp::DeviceCode::LCN, slmp::highlevel::ValueType::U32, true},
            {"LTS100:BIT", slmp::DeviceCode::LTS, slmp::highlevel::ValueType::Bit, true},
            {"LTC100:BIT", slmp::DeviceCode::LTC, slmp::highlevel::ValueType::Bit, true},
            {"LSTS100:BIT", slmp::DeviceCode::LSTS, slmp::highlevel::ValueType::Bit, true},
            {"LSTC100:BIT", slmp::DeviceCode::LSTC, slmp::highlevel::ValueType::Bit, true},
            {"LCS100:BIT", slmp::DeviceCode::LCS, slmp::highlevel::ValueType::Bit, true},
            {"LCC100:BIT", slmp::DeviceCode::LCC, slmp::highlevel::ValueType::Bit, true},
            {"RD100:D", slmp::DeviceCode::RD, slmp::highlevel::ValueType::U32, true},
        };

        for (const ParseCase& parse_case : parse_cases) {
            slmp::highlevel::AddressSpec spec{};
            assert(slmp::highlevel::parseAddressSpec(parse_case.address, slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::Ok);
            assert(spec.device.code() == parse_case.code);
            assert(spec.device.number() == 100U);
            assert(spec.type == parse_case.type);
            assert(spec.explicit_type == parse_case.explicit_type);
            assert(spec.bit_index < 0);
        }
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        const std::vector<uint8_t> request = {
            0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x0E, 0x00, 0x10, 0x00,
            0x01, 0x04, 0x02, 0x00, 0xC8, 0x00, 0x00, 0x00, 0xA8, 0x00, 0x02, 0x00
        };
        transport.queueResponse(makeResponse(request, 0x0000, {0x00, 0x00, 0xC0, 0x3F}));

        slmp::highlevel::Value value{};
        assert(slmp::highlevel::readTyped(plc, "D200:F", value) == slmp::Error::Ok);
        assert(value.type == slmp::highlevel::ValueType::Float32);
        uint32_t bits = 0;
        std::memcpy(&bits, &value.f32, sizeof(bits));
        assert(bits == 0x3FC00000UL);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401, 0x0003), 0x0000, {0x10}));
        slmp::highlevel::Value value{};
        assert(slmp::highlevel::readTyped(plc, "M100:BIT", value) == slmp::Error::Ok);
        assert(value.type == slmp::highlevel::ValueType::Bit);
        assert(value.bit);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401, 0x0002), 0x0000, {0x34, 0x12}));
        slmp::highlevel::Value value{};
        assert(slmp::highlevel::readTyped(plc, "Z100:U", value) == slmp::Error::Ok);
        assert(value.type == slmp::highlevel::ValueType::U16);
        assert(value.u16 == 0x1234U);
        assertDirectRequestHeader(transport.lastWrite(), 0x0401, 0x0002, {slmp::PlcProfile::IqR, slmp::DeviceCode::Z, 100U});
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401, 0x0002), 0x0000, {0x02, 0x00, 0x03, 0x00, 0x03, 0x00, 0x00, 0x00}));
        slmp::highlevel::Value value{};
        assert(slmp::highlevel::readTyped(plc, "LTS100:BIT", value) == slmp::Error::Ok);
        assert(value.type == slmp::highlevel::ValueType::Bit);
        assert(value.bit);
        assertDirectRequestHeader(transport.lastWrite(), 0x0401, 0x0002, {slmp::PlcProfile::IqR, slmp::DeviceCode::LTN, 100U}, 4U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401, 0x0003), 0x0000, {0x10}));
        slmp::highlevel::Value value{};
        assert(slmp::highlevel::readTyped(plc, "LCS100:BIT", value) == slmp::Error::Ok);
        assert(value.type == slmp::highlevel::ValueType::Bit);
        assert(value.bit);
        assertDirectRequestHeader(transport.lastWrite(), 0x0401, 0x0003, {slmp::PlcProfile::IqR, slmp::DeviceCode::LCS, 100U});
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401, 0x0002), 0x0000, {0x34, 0x12, 0x78, 0x56}));
        slmp::highlevel::Value value{};
        assert(slmp::highlevel::readTyped(plc, "RD100:D", value) == slmp::Error::Ok);
        assert(value.type == slmp::highlevel::ValueType::U32);
        assert(value.u32 == 0x56781234UL);
        assertDirectRequestHeader(transport.lastWrite(), 0x0401, 0x0002, {slmp::PlcProfile::IqR, slmp::DeviceCode::RD, 100U}, 2U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1401, 0x0002), 0x0000, {}));
        const slmp::highlevel::Value value = slmp::highlevel::Value::float32Value(1.5f);
        assert(slmp::highlevel::writeTyped(plc, "D200:F", value) == slmp::Error::Ok);
        assert(readLe32(transport.lastWrite().data() + 27) == 0x3FC00000UL);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401, 0x0002), 0x0000, {0x00, 0x00}));
        std::vector<uint8_t> write_request = makeGenericRequest(0x1401, 0x0002);
        write_request[2] = 0x01;
        transport.queueResponse(makeResponse(write_request, 0x0000, {}));
        const slmp::highlevel::Value value = slmp::highlevel::Value::bitValue(true);
        assert(slmp::highlevel::writeTyped(plc, "D50.3", value) == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 27) == 0x0008U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1402, 0x0003), 0x0000, {}));
        const slmp::highlevel::Value value = slmp::highlevel::Value::bitValue(true);
        assert(slmp::highlevel::writeTyped(plc, "LCC100:BIT", value) == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x1402U);
        assert(readLe16(transport.lastWrite().data() + 17) == 0x0003U);
        assert(transport.lastWrite()[19] == 0x01U);
        assert(readLe32(transport.lastWrite().data() + 20) == 100U);
        assert(readLe16(transport.lastWrite().data() + 24) == static_cast<uint16_t>(slmp::DeviceCode::LCC));
        assert(readLe16(transport.lastWrite().data() + 26) == 0x0001U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1402, 0x0002), 0x0000, {}));
        const slmp::highlevel::Value value = slmp::highlevel::Value::u32Value(0x12345678UL);
        assert(slmp::highlevel::writeTyped(plc, "LZ100:D", value) == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x1402U);
        assert(readLe16(transport.lastWrite().data() + 17) == 0x0002U);
        assert(transport.lastWrite()[19] == 0x00U);
        assert(transport.lastWrite()[20] == 0x01U);
        assert(readLe32(transport.lastWrite().data() + 21) == 100U);
        assert(readLe16(transport.lastWrite().data() + 25) == static_cast<uint16_t>(slmp::DeviceCode::LZ));
        assert(readLe32(transport.lastWrite().data() + 27) == 0x12345678UL);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1402, 0x0002), 0x0000, {}));
        const slmp::highlevel::Value value = slmp::highlevel::Value::u32Value(0x12345678UL);
        assert(slmp::highlevel::writeTyped(plc, "LTN100:D", value) == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x1402U);
        assert(readLe16(transport.lastWrite().data() + 17) == 0x0002U);
        assert(transport.lastWrite()[19] == 0x00U);
        assert(transport.lastWrite()[20] == 0x01U);
        assert(readLe32(transport.lastWrite().data() + 21) == 100U);
        assert(readLe16(transport.lastWrite().data() + 25) == static_cast<uint16_t>(slmp::DeviceCode::LTN));
        assert(readLe32(transport.lastWrite().data() + 27) == 0x12345678UL);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        transport.queueResponse(makeResponse(makeGenericRequest(0x1402, 0x0003), 0x0000, {}));
        const slmp::highlevel::Value value = slmp::highlevel::Value::bitValue(true);
        assert(slmp::highlevel::writeTyped(plc, "LTC100:BIT", value) == slmp::Error::Ok);
        assert(readLe16(transport.lastWrite().data() + 15) == 0x1402U);
        assert(readLe16(transport.lastWrite().data() + 17) == 0x0003U);
        assert(transport.lastWrite()[19] == 0x01U);
        assert(readLe32(transport.lastWrite().data() + 20) == 100U);
        assert(readLe16(transport.lastWrite().data() + 24) == static_cast<uint16_t>(slmp::DeviceCode::LTC));
        assert(readLe16(transport.lastWrite().data() + 26) == 0x0001U);
    }
}

void testHighLevelAddressFormatting() {
    {
        slmp::DeviceAddress d{slmp::PlcProfile::Unspecified, slmp::DeviceCode::D, 0U};
        assert(slmp::highlevel::parseDeviceAddress(
                   " d100 ", slmp::PlcProfile::IqR, d) == slmp::Error::Ok);
        assert(d.profile() == slmp::PlcProfile::IqR);
        assert(d.code() == slmp::DeviceCode::D);
        assert(d.number() == 100U);

        char formatted[16] = {};
        assert(slmp::highlevel::formatDeviceAddress(
                   d, slmp::PlcProfile::IqR, formatted, sizeof(formatted)) ==
               slmp::Error::Ok);
        assert(std::string(formatted) == "D100");
        assert(slmp::highlevel::normalizeDeviceAddress(
                   " d100 ", slmp::PlcProfile::IqR, formatted, sizeof(formatted)) ==
               slmp::Error::Ok);
        assert(std::string(formatted) == "D100");
    }

    {
        slmp::DeviceAddress x{slmp::PlcProfile::Unspecified, slmp::DeviceCode::D, 0U};
        slmp::DeviceAddress x_iqf{slmp::PlcProfile::Unspecified, slmp::DeviceCode::D, 0U};
        assert(slmp::highlevel::parseDeviceAddress(
                   "X10", slmp::PlcProfile::IqR, x) == slmp::Error::Ok);
        assert(slmp::highlevel::parseDeviceAddress(
                   "X10", slmp::PlcProfile::IqF, x_iqf) == slmp::Error::Ok);
        assert(x.code() == slmp::DeviceCode::X);
        assert(x.number() == 0x10U);
        assert(x_iqf.code() == slmp::DeviceCode::X);
        assert(x_iqf.number() == 8U);

        char formatted[16] = {};
        assert(slmp::highlevel::formatDeviceAddress(
                   x, slmp::PlcProfile::IqR, formatted, sizeof(formatted)) ==
               slmp::Error::Ok);
        assert(std::string(formatted) == "X10");
        assert(slmp::highlevel::formatDeviceAddress(
                   x_iqf, slmp::PlcProfile::IqF, formatted, sizeof(formatted)) ==
               slmp::Error::Ok);
        assert(std::string(formatted) == "X10");
    }

    {
        slmp::DeviceAddress direct{slmp::PlcProfile::Unspecified, slmp::DeviceCode::D, 0U};
        assert(slmp::highlevel::parseDeviceAddress(
                   "D100:U", slmp::PlcProfile::IqR, direct) == slmp::Error::InvalidArgument);
        assert(slmp::highlevel::parseDeviceAddress(
                   "D50.A", slmp::PlcProfile::IqR, direct) == slmp::Error::InvalidArgument);
        assert(slmp::highlevel::parseDeviceAddress(
                   "J1\\X10", slmp::PlcProfile::IqR, direct) != slmp::Error::Ok);
        assert(slmp::highlevel::parseDeviceAddress(
                   "U0\\G100", slmp::PlcProfile::IqR, direct) != slmp::Error::Ok);

        slmp::highlevel::AddressSpec spec{};
        char formatted[16] = {};
        assert(slmp::highlevel::parseAddressSpec(
                   "D100:U", slmp::PlcProfile::IqR, spec) == slmp::Error::Ok);
        assert(slmp::highlevel::formatAddressSpec(
                   spec, slmp::PlcProfile::IqR, formatted, sizeof(formatted)) ==
               slmp::Error::Ok);
        assert(std::string(formatted) == "D100:U");
        assert(slmp::highlevel::parseAddressSpec(
                   "D50.A", slmp::PlcProfile::IqR, spec) == slmp::Error::Ok);
        assert(slmp::highlevel::formatAddressSpec(
                   spec, slmp::PlcProfile::IqR, formatted, sizeof(formatted)) ==
               slmp::Error::Ok);
        assert(std::string(formatted) == "D50.A");
    }

    {
        const slmp::DeviceAddress d =
            slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100));
        char too_small[4] = {};
        assert(slmp::highlevel::formatDeviceAddress(
                   d, slmp::PlcProfile::IqR, too_small, sizeof(too_small)) ==
               slmp::Error::BufferTooSmall);
        char formatted[16] = {};
        assert(slmp::highlevel::formatDeviceAddress(
                   d, slmp::PlcProfile::IqF, formatted, sizeof(formatted)) ==
               slmp::Error::InvalidArgument);
        slmp::DeviceAddress parsed{slmp::PlcProfile::Unspecified, slmp::DeviceCode::D, 0U};
        assert(slmp::highlevel::parseDeviceAddress(
                   "D100", slmp::PlcProfile::Unspecified, parsed) ==
               slmp::Error::InvalidArgument);
    }

    {
        slmp::highlevel::AddressSpec iqf{};
        slmp::highlevel::AddressSpec iqr{};
        assert(slmp::highlevel::parseAddressSpec("X10:BIT", slmp::highlevel::PlcProfile::IqF, iqf) == slmp::Error::Ok);
        assert(slmp::highlevel::parseAddressSpec("X10:BIT", slmp::highlevel::PlcProfile::IqR, iqr) == slmp::Error::Ok);
        assert(iqf.device.number() == 8U);
        assert(iqr.device.number() == 16U);

        char iqf_text[32] = {};
        char iqr_text[32] = {};
        assert(slmp::highlevel::formatAddressSpec(iqf, slmp::highlevel::PlcProfile::IqF, iqf_text, sizeof(iqf_text)) == slmp::Error::Ok);
        assert(slmp::highlevel::formatAddressSpec(iqr, slmp::highlevel::PlcProfile::IqR, iqr_text, sizeof(iqr_text)) == slmp::Error::Ok);
        assert(std::string(iqf_text) == "X10:BIT");
        assert(std::string(iqr_text) == "X10:BIT");

        char normalized[32] = {};
        assert(slmp::highlevel::normalizeAddress(" x10:bit ", slmp::highlevel::PlcProfile::IqF, normalized, sizeof(normalized)) == slmp::Error::Ok);
        assert(std::string(normalized) == "X10:BIT");
        assert(slmp::highlevel::normalizeAddress("X1A:BIT", slmp::highlevel::PlcProfile::IqF, normalized, sizeof(normalized)) == slmp::Error::InvalidArgument);
        assert(slmp::highlevel::normalizeAddress("X1A:BIT", slmp::highlevel::PlcProfile::IqR, normalized, sizeof(normalized)) == slmp::Error::Ok);
        assert(std::string(normalized) == "X1A:BIT");
    }

    {
        char normalized[32] = {};
        assert(slmp::highlevel::normalizeAddress(" d200:f ", slmp::highlevel::PlcProfile::IqR, normalized, sizeof(normalized)) == slmp::Error::Ok);
        assert(std::string(normalized) == "D200:F");
    }

    {
        char normalized[32] = {};
        assert(slmp::highlevel::normalizeAddress(" x1a ", slmp::highlevel::PlcProfile::IqR, normalized, sizeof(normalized)) == slmp::Error::InvalidArgument);
        assert(slmp::highlevel::normalizeAddress(" x1a:bit ", slmp::highlevel::PlcProfile::IqR, normalized, sizeof(normalized)) == slmp::Error::Ok);
        assert(std::string(normalized) == "X1A:BIT");
    }

    {
        char normalized[32] = {};
        assert(slmp::highlevel::normalizeAddress(" y217:bit ", slmp::highlevel::PlcProfile::IqF, normalized, sizeof(normalized)) == slmp::Error::Ok);
        assert(std::string(normalized) == "Y217:BIT");
    }

    {
        char normalized[32] = {};
        assert(slmp::highlevel::normalizeAddress("d50.a", slmp::highlevel::PlcProfile::IqR, normalized, sizeof(normalized)) == slmp::Error::Ok);
        assert(std::string(normalized) == "D50.A");
    }

    {
        slmp::highlevel::AddressSpec spec{};
        assert(slmp::highlevel::parseAddressSpec("RD100:D", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::Ok);
        char formatted[32] = {};
        assert(slmp::highlevel::formatAddressSpec(spec, slmp::highlevel::PlcProfile::IqR, formatted, sizeof(formatted)) == slmp::Error::Ok);
        assert(std::string(formatted) == "RD100:D");
    }

    {
        slmp::highlevel::AddressSpec spec{};
        assert(slmp::highlevel::parseAddressSpec("S10:BIT", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::Ok);
        assert(spec.device.code() == slmp::DeviceCode::S);
        assert(spec.device.number() == 10U);
    }

    {
        slmp::highlevel::AddressSpec spec{};
        assert(slmp::highlevel::parseAddressSpec("X217:BIT", slmp::highlevel::PlcProfile::IqF, spec) == slmp::Error::Ok);
        assert(spec.device.code() == slmp::DeviceCode::X);
        assert(spec.device.number() == 0x8FU);
        char formatted[32] = {};
        assert(slmp::highlevel::formatAddressSpec(spec, slmp::highlevel::PlcProfile::IqF, formatted, sizeof(formatted)) == slmp::Error::Ok);
        assert(std::string(formatted) == "X217:BIT");
    }

    {
        slmp::highlevel::AddressSpec spec{};
        assert(slmp::highlevel::parseAddressSpec("DX10:BIT", slmp::highlevel::PlcProfile::IqF, spec) == slmp::Error::UnsupportedDevice);
        assert(slmp::highlevel::parseAddressSpec("DY10:BIT", slmp::highlevel::PlcProfile::IqF, spec) == slmp::Error::UnsupportedDevice);
        assert(slmp::highlevel::parseAddressSpec("V10:BIT", slmp::highlevel::PlcProfile::IqF, spec) == slmp::Error::UnsupportedDevice);
        assert(slmp::highlevel::parseAddressSpec("LTS10:BIT", slmp::highlevel::PlcProfile::IqF, spec) == slmp::Error::UnsupportedDevice);
        assert(slmp::highlevel::parseAddressSpec("ZR10:U", slmp::highlevel::PlcProfile::IqF, spec) == slmp::Error::UnsupportedDevice);
        assert(slmp::highlevel::parseAddressSpec("RD10:U", slmp::highlevel::PlcProfile::IqF, spec) == slmp::Error::UnsupportedDevice);
        assert(slmp::highlevel::parseAddressSpec("DX10:BIT", slmp::highlevel::PlcProfile::IqR, spec) == slmp::Error::Ok);
    }

    {
        slmp::highlevel::AddressSpec spec{};
        assert(slmp::highlevel::parseAddressSpec("LCS10:BIT", slmp::highlevel::PlcProfile::QnUDV, spec) == slmp::Error::UnsupportedDevice);
        assert(slmp::highlevel::parseAddressSpec("LZ0:D", slmp::highlevel::PlcProfile::QnU, spec) == slmp::Error::UnsupportedDevice);
        assert(slmp::highlevel::parseAddressSpec("RD0:U", slmp::highlevel::PlcProfile::LCpu, spec) == slmp::Error::UnsupportedDevice);
        assert(slmp::highlevel::parseAddressSpec("LTN0:D", slmp::highlevel::PlcProfile::QCpu, spec) == slmp::Error::UnsupportedDevice);
    }

    {
        slmp::highlevel::AddressSpec spec{};
        spec.device = slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(1000));
        spec.type = slmp::highlevel::ValueType::Bit;
        spec.explicit_type = true;
        char formatted[32] = {};
        assert(slmp::highlevel::formatAddressSpec(spec, slmp::highlevel::PlcProfile::IqR, formatted, sizeof(formatted)) == slmp::Error::Ok);
        assert(std::string(formatted) == "M1000:BIT");
    }

    {
        slmp::highlevel::AddressSpec spec{};
        spec.device = slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(50));
        spec.type = slmp::highlevel::ValueType::Bit;
        spec.bit_index = 10;
        char formatted[32] = {};
        assert(slmp::highlevel::formatAddressSpec(spec, slmp::highlevel::PlcProfile::IqR, formatted, sizeof(formatted)) == slmp::Error::Ok);
        assert(std::string(formatted) == "D50.A");
    }

    {
        char normalized[6] = {};
        assert(slmp::highlevel::normalizeAddress("D200:F", slmp::highlevel::PlcProfile::IqR, normalized, sizeof(normalized)) == slmp::Error::BufferTooSmall);
    }

    {
        slmp::highlevel::AddressSpec invalid{};
        invalid.device = slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(100));
        invalid.type = slmp::highlevel::ValueType::Bit;
        invalid.bit_index = 1;
        char formatted[32] = {};
        assert(slmp::highlevel::formatAddressSpec(invalid, slmp::highlevel::PlcProfile::IqR, formatted, sizeof(formatted)) == slmp::Error::InvalidArgument);
    }
}

void testHighLevelNamedReadAndPoller() {
    {
        slmp::highlevel::ReadPlan plan;
        const std::vector<std::string> addresses = {
            "M100:BIT",
            "SM17:BIT",
            "SB1F:BIT",
        };
        assert(slmp::highlevel::compileReadPlan(addresses, slmp::highlevel::PlcProfile::IqR, plan) ==
               slmp::Error::Ok);
        assert(plan.word_devices.size() == 3U);
        assert(plan.word_devices[0].code() == slmp::DeviceCode::M);
        assert(plan.word_devices[0].number() == 96U);
        assert(plan.word_devices[1].code() == slmp::DeviceCode::SM);
        assert(plan.word_devices[1].number() == 16U);
        assert(plan.word_devices[2].code() == slmp::DeviceCode::SB);
        assert(plan.word_devices[2].number() == 0x10U);
        assert(plan.entries[0].kind == slmp::highlevel::BatchKind::BitInWord);
        assert(plan.entries[0].spec.bit_index == 4);
        assert(plan.entries[1].kind == slmp::highlevel::BatchKind::BitInWord);
        assert(plan.entries[1].spec.bit_index == 1);
        assert(plan.entries[2].kind == slmp::highlevel::BatchKind::BitInWord);
        assert(plan.entries[2].spec.bit_index == 15);
        const slmp::highlevel::ReadPlan accepted = plan;
        assert(slmp::highlevel::compileReadPlan(
                   {"M100:BIT", "TS10:BIT"}, slmp::PlcProfile::IqR, plan) ==
               slmp::Error::InvalidArgument);
        assert(plan.entries.size() == accepted.entries.size());
        assert(plan.word_devices.size() == accepted.word_devices.size());
        assert(slmp::highlevel::compileReadPlan(
                   {"DX10:BIT"}, slmp::PlcProfile::IqR, plan) ==
               slmp::Error::InvalidArgument);

        for (const char* direct_long_address : {
                 "LTN10:D", "LSTN10:L", "LTS10:BIT", "LTC10:BIT",
                 "LSTS10:BIT", "LSTC10:BIT"}) {
            assert(slmp::highlevel::compileReadPlan(
                       {"D100:U", direct_long_address},
                       slmp::PlcProfile::IqR,
                       plan) == slmp::Error::InvalidArgument);
            assert(plan.entries.size() == accepted.entries.size());
            assert(plan.word_devices.size() == accepted.word_devices.size());
            assert(plan.dword_devices.size() == accepted.dword_devices.size());
        }

        std::vector<std::string> canonical_iqr_limit;
        for (size_t i = 0U; i < 96U; ++i) {
            canonical_iqr_limit.push_back("D" + std::to_string(i) + ":U");
        }
        assert(slmp::highlevel::compileReadPlan(
                   canonical_iqr_limit, slmp::PlcProfile::IqR, plan) ==
               slmp::Error::Ok);
        assert(plan.word_devices.size() == 96U);
        const slmp::highlevel::ReadPlan limit_plan = plan;
        canonical_iqr_limit.push_back("D96:U");
        assert(slmp::highlevel::compileReadPlan(
                   canonical_iqr_limit, slmp::PlcProfile::IqR, plan) ==
               slmp::Error::InvalidArgument);
        assert(plan.entries.size() == limit_plan.entries.size());
        assert(plan.word_devices.size() == limit_plan.word_devices.size());
        assert(plan.dword_devices.size() == limit_plan.dword_devices.size());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::IqR,
            slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer));

        slmp::highlevel::Snapshot rejected;
        for (const char* direct_long_address : {
                 "LTN10:D", "LSTN10:L", "LTS10:BIT", "LTC10:BIT",
                 "LSTS10:BIT", "LSTC10:BIT"}) {
            assert(slmp::highlevel::readNamed(
                       plc, {"D100:U", direct_long_address}, rejected) ==
                   slmp::Error::InvalidArgument);
            assert(transport.writeHistory().empty());
        }
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::IqR,
            slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer));

        slmp::highlevel::ReadPlan plan;
        assert(slmp::highlevel::compileReadPlan(
                   {"LCN10:D", "LZ20:L"}, slmp::PlcProfile::IqR, plan) ==
               slmp::Error::Ok);
        assert(plan.word_devices.empty());
        assert(plan.dword_devices.size() == 2U);
        assert(plan.entries[0].kind == slmp::highlevel::BatchKind::Dword);
        assert(plan.entries[1].kind == slmp::highlevel::BatchKind::Dword);

        std::vector<uint8_t> payload;
        appendLe32(payload, 0x12345678UL);
        appendLe32(payload, 0xFFFFFFFEUL);
        transport.queueResponse(makeResponse(
            makeGenericRequest(0x0403U, 0x0002U), 0x0000U, payload));

        slmp::highlevel::Snapshot snapshot;
        assert(slmp::highlevel::readNamed(plc, plan, snapshot) == slmp::Error::Ok);
        assert(snapshot.size() == 2U);
        assert(snapshot[0].value.type == slmp::highlevel::ValueType::U32);
        assert(snapshot[0].value.u32 == 0x12345678UL);
        assert(snapshot[1].value.type == slmp::highlevel::ValueType::S32);
        assert(snapshot[1].value.s32 == -2);
        assert(readLe16(transport.lastWrite().data() + 15U) == 0x0403U);
        assert(readLe16(transport.lastWrite().data() + 17U) == 0x0002U);
        assert(transport.lastWrite()[19U] == 0U);
        assert(transport.lastWrite()[20U] == 2U);
    }

    {
        std::vector<std::string> canonical_legacy_plan_addresses;
        for (size_t i = 0U; i < 97U; ++i) {
            canonical_legacy_plan_addresses.push_back("D" + std::to_string(i) + ":U");
        }
        slmp::highlevel::ReadPlan canonical_legacy_plan;
        assert(slmp::highlevel::compileReadPlan(
                   canonical_legacy_plan_addresses,
                   slmp::PlcProfile::IqF,
                   canonical_legacy_plan) == slmp::Error::Ok);

        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::IqF,
            slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer));
        assert(plc.setManualProfile(
                   slmp::PlcProfile::IqF,
                   slmp::FrameType::Frame3E,
                   slmp::CompatibilityMode::iQR) == slmp::Error::Ok);
        slmp::highlevel::Snapshot snapshot;
        assert(slmp::highlevel::readNamed(plc, canonical_legacy_plan, snapshot) ==
               slmp::Error::InvalidArgument);
        assert(transport.writeHistory().empty());
    }

    MockTransport transport;
    uint8_t tx_buffer[256] = {};
    uint8_t rx_buffer[256] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    plc.setPlcProfile(slmp::PlcProfile::IqR);

    std::vector<uint8_t> random_payload = {0x34, 0x12, 0xFE, 0xFF, 0x08, 0x00, 0x10, 0x00};
    appendLe32(random_payload, 0x3FC00000UL);
    transport.queueResponse(makeResponse(makeGenericRequest(0x0403, 0x0002), 0x0000, random_payload));

    const std::vector<std::string> addresses = {
        "D100:U",
        "D101:S",
        "D200:F",
        "D50.3",
        "M100:BIT",
    };

    slmp::highlevel::Snapshot snapshot;
    assert(slmp::highlevel::readNamed(plc, addresses, snapshot) == slmp::Error::Ok);
    assert(snapshot.size() == addresses.size());
    assert(snapshot[0].address == "D100:U");
    assert(snapshot[0].value.u16 == 0x1234U);
    assert(snapshot[1].value.s16 == static_cast<int16_t>(0xFFFEU));
    uint32_t float_bits = 0;
    std::memcpy(&float_bits, &snapshot[2].value.f32, sizeof(float_bits));
    assert(float_bits == 0x3FC00000UL);
    assert(snapshot[3].value.bit);
    assert(snapshot[4].value.bit);
    assert(readLe16(transport.lastWrite().data() + 15) == 0x0403U);

    slmp::highlevel::Poller poller;
    assert(poller.compile(addresses, slmp::PlcProfile::Unspecified) == slmp::Error::InvalidArgument);
    assert(poller.compile(addresses, slmp::highlevel::PlcProfile::IqR) == slmp::Error::Ok);
    plc.setMonitoringTimer(0x4321U);

    random_payload = {0x78, 0x56, 0xFD, 0xFF, 0x00, 0x00, 0x00, 0x00};
    appendLe32(random_payload, 0x40000000UL);
    std::vector<uint8_t> random_request_second = makeGenericRequest(0x0403, 0x0002);
    random_request_second[2] = 0x01;
    transport.queueResponse(makeResponse(random_request_second, 0x0000, random_payload));

    snapshot.clear();
    assert(poller.readOnce(plc, snapshot) == slmp::Error::Ok);
    assert(snapshot.size() == addresses.size());
    assert(snapshot[0].value.u16 == 0x5678U);
    assert(snapshot[1].value.s16 == static_cast<int16_t>(0xFFFDU));
    std::memcpy(&float_bits, &snapshot[2].value.f32, sizeof(float_bits));
    assert(float_bits == 0x40000000UL);
    assert(!snapshot[3].value.bit);
    assert(!snapshot[4].value.bit);
    const slmp::highlevel::NamedValue* poller_snapshot_storage = snapshot.data();
    const char* poller_first_address_storage = snapshot[0].address.data();
    const std::vector<uint8_t> first_poller_request = transport.lastWrite();
    assert(readLe16(first_poller_request.data() + 13U) == 0x4321U);

    random_payload = {0x9A, 0x78, 0xFC, 0xFF, 0x00, 0x00, 0x00, 0x00};
    appendLe32(random_payload, 0x40400000UL);
    std::vector<uint8_t> random_request_third = makeGenericRequest(0x0403, 0x0002);
    random_request_third[2] = 0x02;
    transport.queueResponse(makeResponse(random_request_third, 0x0000, random_payload));
    plc.setMonitoringTimer(0x1234U);
    assert(poller.readOnce(plc, snapshot) == slmp::Error::Ok);
    assert(snapshot.data() == poller_snapshot_storage);
    assert(snapshot[0].address.data() == poller_first_address_storage);
    const std::vector<uint8_t> second_poller_request = transport.lastWrite();
    assert(readLe16(second_poller_request.data() + 13U) == 0x1234U);
    assert(std::vector<uint8_t>(first_poller_request.begin() + 19, first_poller_request.end()) ==
           std::vector<uint8_t>(second_poller_request.begin() + 19, second_poller_request.end()));

    MockTransport other_transport;
    uint8_t other_tx_buffer[256] = {};
    uint8_t other_rx_buffer[256] = {};
    slmp::SlmpClient other(
        other_transport,
        slmp::PlcProfile::IqR,
        slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
        other_tx_buffer,
        sizeof(other_tx_buffer),
        other_rx_buffer,
        sizeof(other_rx_buffer));
    assert(poller.readOnce(other, snapshot) == slmp::Error::InvalidArgument);
    assert(other_transport.writeHistory().empty());

    slmp::highlevel::ReadPlan forged_plan;
    assert(slmp::highlevel::compileReadPlan(
               {"D0:U"}, slmp::PlcProfile::IqR, forged_plan) == slmp::Error::Ok);
    forged_plan.word_devices.push_back(
        slmp::DeviceAddress{slmp::PlcProfile::IqR, slmp::DeviceCode::G, 0U});
    slmp::highlevel::Poller forged_poller(forged_plan);
    const size_t writes_before_forged_plan = transport.writeHistory().size();
    assert(forged_poller.readOnce(plc, snapshot) == slmp::Error::InvalidArgument);
    assert(transport.writeHistory().size() == writes_before_forged_plan);
}

void testHighLevelDeviceRangeCatalog() {
    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqRRj71En71);

        slmp::highlevel::DeviceRangeCatalog catalog;
        assert(slmp::highlevel::readDeviceRangeCatalogForPlcProfile(
            plc,
            slmp::PlcProfile::IqR,
            catalog) == slmp::Error::InvalidArgument);
        assert(transport.writeHistory().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::highlevel::PlcProfile::IqF);

        std::vector<uint16_t> registers(46U, 0U);
        registers[0] = 1024U;   // SD260
        registers[2] = 1024U;   // SD262
        registers[4] = 7680U;   // SD264
        registers[6] = 256U;    // SD266
        registers[8] = 512U;    // SD268
        registers[10] = 128U;   // SD270
        registers[14] = 7680U;  // SD274
        registers[16] = 256U;   // SD276
        registers[20] = 8000U;  // SD280
        registers[22] = 512U;   // SD282
        registers[24] = 512U;   // SD284
        registers[28] = 512U;   // SD288
        registers[30] = 16U;    // SD290
        registers[32] = 256U;   // SD292
        registers[38] = 64U;    // SD298
        registers[40] = 20U;    // SD300
        registers[42] = 2U;     // SD302
        registers[44] = 0x8000U; // SD304
        registers[45] = 0x0000U; // SD305

        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x0401U, 0x0000U), 0x0000U, makeWordPayload(registers)));

        slmp::highlevel::DeviceRangeCatalog catalog;
        assert(slmp::highlevel::readDeviceRangeCatalogForPlcProfile(
            plc,
            slmp::highlevel::PlcProfile::IqF,
            catalog) == slmp::Error::Ok);

        assertDirectRequestHeader(
            transport.lastWrite(),
            0x0401U,
            0x0000U,
            slmp::dev::SD(slmp::PlcProfile::IqR, slmp::dev::dec(260)),
            46U);
        assert(catalog.plc_profile == slmp::highlevel::PlcProfile::IqF);
        assert(catalog.model == "IQ-F");

        const slmp::highlevel::DeviceRangeEntry* x = findDeviceRangeEntry(catalog, "X");
        assert(x != nullptr);
        assert(x->supported);
        assert(x->has_point_count);
        assert(x->point_count == 1024U);
        assert(x->notation == slmp::highlevel::DeviceRangeNotation::Base8);
        assert(x->address_range == "X0000-X1777");

        const slmp::highlevel::DeviceRangeEntry* y = findDeviceRangeEntry(catalog, "Y");
        assert(y != nullptr);
        assert(y->supported);
        assert(y->has_point_count);
        assert(y->point_count == 1024U);
        assert(y->notation == slmp::highlevel::DeviceRangeNotation::Base8);
        assert(y->address_range == "Y0000-Y1777");

        const slmp::highlevel::DeviceRangeEntry* s = findDeviceRangeEntry(catalog, "S");
        assert(s != nullptr);
        assert(s->supported);
        assert(s->has_point_count);
        assert(s->point_count == 256U);
        assert(s->has_upper_bound);
        assert(s->upper_bound == 255U);
        assert(s->address_range == "S0-S255");

        const slmp::highlevel::DeviceRangeEntry* r = findDeviceRangeEntry(catalog, "R");
        assert(r != nullptr);
        assert(r->supported);
        assert(r->has_point_count);
        assert(r->point_count == 32768U);
        assert(r->has_upper_bound);
        assert(r->upper_bound == 32767U);
        assert(r->address_range == "R0-R32767");

        const slmp::highlevel::DeviceRangeEntry* v = findDeviceRangeEntry(catalog, "V");
        assert(v != nullptr);
        assert(!v->supported);
        assert(!v->has_point_count);
        assert(!v->has_upper_bound);
        assert(v->address_range.empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        plc.setPlcProfile(slmp::highlevel::PlcProfile::IqL);

        std::vector<uint16_t> registers(50U, 0U);
        registers[0] = 4096U;   // SD260 low
        registers[1] = 0U;      // SD261 high
        registers[2] = 4096U;   // SD262 low
        registers[3] = 0U;      // SD263 high
        registers[20] = 8192U;  // SD280 low
        registers[21] = 0U;     // SD281 high
        registers[46] = 4096U;  // SM
        registers[47] = 0U;

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, makeWordPayload(registers)));

        slmp::highlevel::DeviceRangeCatalog catalog;
        assert(slmp::highlevel::readDeviceRangeCatalogForPlcProfile(
            plc,
            slmp::highlevel::PlcProfile::IqL,
            catalog) == slmp::Error::Ok);

        assertDirectRequestHeader(
            transport.lastWrite(),
            0x0401U,
            0x0002U,
            slmp::dev::SD(slmp::PlcProfile::IqR, slmp::dev::dec(260)),
            50U);
        assert(catalog.plc_profile == slmp::highlevel::PlcProfile::IqL);
        assert(catalog.model == "iQ-L");

        const slmp::highlevel::DeviceRangeEntry* x = findDeviceRangeEntry(catalog, "X");
        assert(x != nullptr);
        assert(x->supported);
        assert(x->has_point_count);
        assert(x->point_count == 4096U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::highlevel::PlcProfile::IqRRj71En71);

        std::vector<uint16_t> registers(50U, 0U);
        registers[20] = 0x0034U; // SD280 low
        registers[21] = 0x0001U; // SD281 high

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, makeWordPayload(registers)));

        slmp::highlevel::DeviceRangeCatalog catalog;
        assert(slmp::highlevel::readDeviceRangeCatalogForPlcProfile(
            plc,
            slmp::highlevel::PlcProfile::IqRRj71En71,
            catalog) == slmp::Error::Ok);

        assertDirectRequestHeader(
            transport.lastWrite(),
            0x0401U,
            0x0002U,
            slmp::dev::SD(slmp::PlcProfile::IqR, slmp::dev::dec(260)),
            50U);
        assert(catalog.plc_profile == slmp::highlevel::PlcProfile::IqRRj71En71);
        assert(catalog.model == "iQ-R via RJ71EN71");

        const slmp::highlevel::DeviceRangeEntry* d = findDeviceRangeEntry(catalog, "D");
        assert(d != nullptr);
        assert(d->supported);
        assert(d->has_point_count);
        assert(d->point_count == 0x00010034U);
        assert(d->has_upper_bound);
        assert(d->upper_bound == 65587U);
        assert(d->address_range == "D0-D65587");
    }

    for (slmp::highlevel::PlcProfile profile : {
             slmp::highlevel::PlcProfile::MxF,
             slmp::highlevel::PlcProfile::MxR,
             slmp::highlevel::PlcProfile::MxRRj71En71,
         }) {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        plc.setPlcProfile(profile);

        std::vector<uint16_t> registers(50U, 0U);
        registers[16] = 123U;  // SD276 low
        registers[17] = 0U;    // SD277 high

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, makeWordPayload(registers)));

        slmp::highlevel::DeviceRangeCatalog catalog;
        assert(slmp::highlevel::readDeviceRangeCatalogForPlcProfile(plc, profile, catalog) == slmp::Error::Ok);
        assert(catalog.plc_profile == profile);
        assert(catalog.model == (
            profile == slmp::highlevel::PlcProfile::MxRRj71En71
                ? "MX-R via RJ71EN71"
                : (profile == slmp::highlevel::PlcProfile::MxR ? "MX-R" : "MX-F")
        ));

        const slmp::highlevel::DeviceRangeEntry* s = findDeviceRangeEntry(catalog, "S");
        assert(s != nullptr);
        assert(s->supported);
        assert(s->has_point_count);
        assert(s->point_count == 123U);
        assert(s->has_upper_bound);
        assert(s->upper_bound == 122U);
        assert(s->source == "SD276-SD277 (32-bit)");
        assert(s->address_range == "S0-S122");
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::highlevel::PlcProfile::QnU);

        std::vector<uint16_t> registers(26U, 0U);
        registers[0] = 8192U;   // SD286 low
        registers[1] = 0U;      // SD287 high
        registers[2] = 8192U;   // SD288 low
        registers[3] = 0U;      // SD289 high
        registers[4] = 8192U;   // SD290
        registers[5] = 8192U;   // SD291
        registers[7] = 8192U;   // SD293
        registers[9] = 2048U;   // SD295
        registers[10] = 2048U;  // SD296
        registers[11] = 2048U;  // SD297
        registers[12] = 8192U;  // SD298
        registers[13] = 2048U;  // SD299
        registers[14] = 16U;    // SD300
        registers[15] = 1024U;  // SD301
        registers[18] = 2048U;  // SD304
        registers[19] = 20U;    // SD305
        registers[22] = 12288U; // SD308 low
        registers[23] = 0U;     // SD309 high
        registers[24] = 8192U;  // SD310 low
        registers[25] = 0U;     // SD311 high

        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x0401U, 0x0000U), 0x0000U, makeWordPayload(registers)));
        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x0401U, 0x0000U), 0x0000U, {0x00, 0x00})); // ZR0
        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x0401U, 0x0000U), 0x0000U, {0x00, 0x00})); // ZR1
        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x0401U, 0x0000U), 0x0000U, {0x00, 0x00})); // ZR3
        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x0401U, 0x0000U), 0x0000U, {0x00, 0x00})); // ZR7
        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x0401U, 0x0000U), 0x0000U, {0x00, 0x00})); // ZR15
        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x0401U, 0x0000U), 0x4031U, {}));         // ZR31
        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x0401U, 0x0000U), 0x4031U, {}));         // ZR23
        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x0401U, 0x0000U), 0x4031U, {}));         // ZR19
        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x0401U, 0x0000U), 0x4031U, {}));         // ZR17
        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x0401U, 0x0000U), 0x4031U, {}));        // ZR16

        slmp::highlevel::DeviceRangeCatalog catalog;
        assert(slmp::highlevel::readDeviceRangeCatalogForPlcProfile(
            plc,
            slmp::highlevel::PlcProfile::QnU,
            catalog) == slmp::Error::Ok);

        assertDirectRequestHeader(
            transport.writeHistory().front(),
            0x0401U,
            0x0000U,
            slmp::dev::SD(slmp::PlcProfile::IqR, slmp::dev::dec(286)),
            26U);
        assert(transport.writeHistory().size() == 11U);
        assertDirectRequestHeader(
            transport.writeHistory()[1U],
            0x0401U,
            0x0000U,
            slmp::DeviceAddress{slmp::PlcProfile::QnU, slmp::DeviceCode::ZR, 0U});
        assertDirectRequestHeader(
            transport.writeHistory()[2U],
            0x0401U,
            0x0000U,
            slmp::DeviceAddress{slmp::PlcProfile::QnU, slmp::DeviceCode::ZR, 1U});
        assertDirectRequestHeader(
            transport.writeHistory()[10U],
            0x0401U,
            0x0000U,
            slmp::DeviceAddress{slmp::PlcProfile::QnU, slmp::DeviceCode::ZR, 16U});
        assert(catalog.plc_profile == slmp::highlevel::PlcProfile::QnU);
        assert(catalog.model == "QnU");

        const slmp::highlevel::DeviceRangeEntry* sts = findDeviceRangeEntry(catalog, "STS");
        assert(sts != nullptr);
        assert(sts->supported);
        assert(sts->has_point_count);
        assert(sts->point_count == 16U);
        assert(sts->address_range == "STS0-STS15");

        const slmp::highlevel::DeviceRangeEntry* stc = findDeviceRangeEntry(catalog, "STC");
        assert(stc != nullptr);
        assert(stc->supported);
        assert(stc->has_point_count);
        assert(stc->point_count == 16U);
        assert(stc->address_range == "STC0-STC15");

        const slmp::highlevel::DeviceRangeEntry* stn = findDeviceRangeEntry(catalog, "STN");
        assert(stn != nullptr);
        assert(stn->supported);
        assert(stn->has_point_count);
        assert(stn->point_count == 16U);
        assert(stn->address_range == "STN0-STN15");

        const slmp::highlevel::DeviceRangeEntry* cs = findDeviceRangeEntry(catalog, "CS");
        assert(cs != nullptr);
        assert(cs->supported);
        assert(cs->has_point_count);
        assert(cs->point_count == 1024U);
        assert(cs->address_range == "CS0-CS1023");

        const slmp::highlevel::DeviceRangeEntry* z = findDeviceRangeEntry(catalog, "Z");
        assert(z != nullptr);
        assert(z->supported);
        assert(z->has_point_count);
        assert(z->point_count == 20U);
        assert(z->address_range == "Z0-Z19");

        const slmp::highlevel::DeviceRangeEntry* zr = findDeviceRangeEntry(catalog, "ZR");
        assert(zr != nullptr);
        assert(zr->supported);
        assert(zr->has_point_count);
        assert(zr->point_count == 16U);
        assert(zr->has_upper_bound);
        assert(zr->upper_bound == 15U);
        assert(zr->address_range == "ZR0-ZR15");

        const slmp::highlevel::DeviceRangeEntry* r = findDeviceRangeEntry(catalog, "R");
        assert(r != nullptr);
        assert(r->supported);
        assert(r->has_point_count);
        assert(r->point_count == 16U);
        assert(r->has_upper_bound);
        assert(r->upper_bound == 15U);
        assert(r->address_range == "R0-R15");

    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::highlevel::PlcProfile::QCpuQj71E71100);

        std::vector<uint16_t> registers(15U, 0U);
        transport.queueResponse(makeResponse(makeGenericRequest(0x0401U, 0x0000U), 0x0000U, makeWordPayload(registers)));
        transport.queueResponse(makeResponse(makeGenericRequestWithSerial(1U, 0x0401U, 0x0000U), 0x4031U, {})); // Z15
        transport.queueResponse(makeResponse(makeGenericRequestWithSerial(2U, 0x0401U, 0x0000U), 0x4031U, {})); // ZR0

        slmp::highlevel::DeviceRangeCatalog catalog;
        const slmp::Error catalog_error = slmp::highlevel::readDeviceRangeCatalogForPlcProfile(
            plc,
            slmp::highlevel::PlcProfile::QCpuQj71E71100,
            catalog);
        assert(catalog_error == slmp::Error::Ok);
        assert(catalog.plc_profile == slmp::highlevel::PlcProfile::QCpuQj71E71100);
        assert(catalog.model == "QCPU via QJ71E71-100");

        const slmp::highlevel::DeviceRangeEntry* z = findDeviceRangeEntry(catalog, "Z");
        assert(z != nullptr);
        assert(z->supported);
        assert(z->has_point_count);
        assert(z->point_count == 10U);
        assert(z->has_upper_bound);
        assert(z->upper_bound == 9U);
        assert(z->address_range == "Z0-Z9");

        const slmp::highlevel::DeviceRangeEntry* zr = findDeviceRangeEntry(catalog, "ZR");
        assert(zr != nullptr);
        assert(zr->supported);
        assert(zr->has_point_count);
        assert(zr->point_count == 0U);
        assert(!zr->has_upper_bound);
        assert(zr->address_range.empty());

        const slmp::highlevel::DeviceRangeEntry* r = findDeviceRangeEntry(catalog, "R");
        assert(r != nullptr);
        assert(r->supported);
        assert(r->has_point_count);
        assert(r->point_count == 0U);
        assert(!r->has_upper_bound);
        assert(r->address_range.empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::QnU,
            slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer));
        std::vector<uint16_t> registers(26U, 0U);
        transport.queueResponse(makeResponse3E(
            makeGenericRequest3E(0x0401U, 0x0000U),
            0x0000U,
            makeWordPayload(registers)));
        transport.setFailWriteOnCall(2U);

        slmp::highlevel::DeviceRangeCatalog catalog;
        catalog.model = "sentinel";
        catalog.plc_profile = slmp::PlcProfile::IqR;
        slmp::highlevel::DeviceRangeEntry sentinel_entry;
        sentinel_entry.device = "sentinel";
        catalog.entries.push_back(sentinel_entry);
        assert(slmp::highlevel::readDeviceRangeCatalogForPlcProfile(
                   plc, slmp::PlcProfile::QnU, catalog) == slmp::Error::TransportError);
        assert(catalog.model == "sentinel");
        assert(catalog.plc_profile == slmp::PlcProfile::IqR);
        assert(catalog.entries.size() == 1U && catalog.entries[0].device == "sentinel");
        assert(transport.writeHistory().size() == 1U);
    }

    {
        MockTransport transport;
        transport.setSleepForWaitBound();
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::QnU,
            slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer));
        assert(plc.setTimeoutMs(100U) == slmp::Error::Ok);
        std::vector<uint16_t> registers(26U, 0U);
        transport.queueResponse(makeResponse3E(
            makeGenericRequest3E(0x0401U, 0x0000U),
            0x0000U,
            makeWordPayload(registers)));
        slmp::highlevel::DeviceRangeCatalog catalog;
        catalog.model = "timeout-sentinel";
        assert(slmp::highlevel::readDeviceRangeCatalogForPlcProfile(
                   plc, slmp::PlcProfile::QnU, catalog) == slmp::Error::Timeout);
        assert(catalog.model == "timeout-sentinel");
        assert(catalog.entries.empty());
        assert(transport.writeHistory().size() == 2U);
        assert(transport.cooperativeWaitCalls() >= 1U);
        assert(!plc.connected());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[256] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::QnU,
            slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer));
        std::vector<uint16_t> registers(26U, 0U);
        transport.queueResponse(makeResponse3E(
            makeGenericRequest3E(0x0401U, 0x0000U),
            0x0000U,
            makeWordPayload(registers)));
        transport.queueResponse(makeResponse3E(
            makeGenericRequest3E(0x0401U, 0x0000U),
            0x0000U,
            {}));
        slmp::highlevel::DeviceRangeCatalog catalog;
        catalog.model = "protocol-sentinel";
        assert(slmp::highlevel::readDeviceRangeCatalogForPlcProfile(
                   plc, slmp::PlcProfile::QnU, catalog) == slmp::Error::ProtocolError);
        assert(catalog.model == "protocol-sentinel");
        assert(catalog.entries.empty());
        assert(transport.writeHistory().size() == 2U);
        assert(!plc.connected());
    }
}

void testHighLevelplcProfileDefaults() {
    {
        const slmp::highlevel::PlcProfileDefaults defaults = slmp::highlevel::plcProfileDefaults(slmp::highlevel::PlcProfile::IqL);
        assert(defaults.frame_type == slmp::FrameType::Frame4E);
        assert(defaults.compatibility_mode == slmp::CompatibilityMode::iQR);
        assert(defaults.address_profile == slmp::highlevel::PlcProfile::IqL);
        assert(defaults.range_profile == slmp::highlevel::PlcProfile::IqL);
        assert(std::string(slmp::highlevel::plcProfileCanonicalName(slmp::highlevel::PlcProfile::IqL)) == "melsec:iq-l");
        assert(std::string(slmp::highlevel::plcProfileCanonicalName(slmp::highlevel::PlcProfile::Unspecified)).empty());
    }

    {
        const slmp::highlevel::PlcProfileDefaults defaults =
            slmp::highlevel::plcProfileDefaults(slmp::highlevel::PlcProfile::IqRRj71En71);
        assert(defaults.frame_type == slmp::FrameType::Frame4E);
        assert(defaults.compatibility_mode == slmp::CompatibilityMode::iQR);
        assert(defaults.address_profile == slmp::highlevel::PlcProfile::IqR);
        assert(defaults.range_profile == slmp::highlevel::PlcProfile::IqRRj71En71);
        assert(std::string(slmp::highlevel::plcProfileCanonicalName(slmp::highlevel::PlcProfile::IqRRj71En71)) ==
               "melsec:iq-r:rj71en71");
    }

    {
        const slmp::highlevel::PlcProfile profile = slmp::highlevel::PlcProfile::MxRRj71En71;
        const slmp::highlevel::PlcProfileDefaults defaults =
            slmp::highlevel::plcProfileDefaults(profile);
        assert(defaults.frame_type == slmp::FrameType::Frame4E);
        assert(defaults.compatibility_mode == slmp::CompatibilityMode::iQR);
        assert(defaults.address_profile == slmp::highlevel::PlcProfile::MxR);
        assert(defaults.range_profile == profile);
        assert(std::string(slmp::highlevel::plcProfileCanonicalName(profile)) ==
               "melsec:mx-r:rj71en71");
        assert(std::string(slmp::highlevel::plcProfileDisplayName(profile)) ==
               "MELSEC MX-R (RJ71EN71)");

        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(
            transport,
            profile,
            slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer)
        );
        assert(plc.plcProfile() == profile);
        assert(plc.frameType() == slmp::FrameType::Frame4E);
        assert(plc.compatibilityMode() == slmp::CompatibilityMode::iQR);
    }

    {
        const slmp::highlevel::PlcProfileDefaults defaults =
            slmp::highlevel::plcProfileDefaults(slmp::highlevel::PlcProfile::QCpuQj71E71100);
        assert(defaults.frame_type == slmp::FrameType::Frame4E);
        assert(defaults.compatibility_mode == slmp::CompatibilityMode::Legacy);
        assert(defaults.address_profile == slmp::highlevel::PlcProfile::QCpu);
        assert(defaults.range_profile == slmp::highlevel::PlcProfile::QCpuQj71E71100);
        assert(std::string(slmp::highlevel::plcProfileCanonicalName(slmp::highlevel::PlcProfile::QCpuQj71E71100)) ==
               "melsec:qcpu:qj71e71-100");
    }

    {
        slmp::highlevel::AddressSpec spec{};
        assert(slmp::highlevel::parseAddressSpec("D0", slmp::highlevel::PlcProfile::Unspecified, spec) ==
               slmp::Error::InvalidArgument);
    }

    {
        const slmp::highlevel::PlcProfile invalid_profile =
            static_cast<slmp::highlevel::PlcProfile>(0x7FU);
        const slmp::highlevel::PlcProfileDefaults defaults =
            slmp::highlevel::plcProfileDefaults(invalid_profile);
        assert(defaults.address_profile == slmp::highlevel::PlcProfile::Unspecified);
        assert(defaults.range_profile == slmp::highlevel::PlcProfile::Unspecified);
        assert(std::string(slmp::highlevel::plcProfileCanonicalName(invalid_profile)).empty());
        assert(std::string(slmp::highlevel::plcProfileDisplayName(invalid_profile)).empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        plc.setPlcProfile(slmp::highlevel::PlcProfile::IqF);
        assert(plc.plcProfile() == slmp::PlcProfile::IqF);
        assert(plc.frameType() == slmp::FrameType::Frame3E);
        assert(plc.compatibilityMode() == slmp::CompatibilityMode::Legacy);
        assert(plc.blockAccessEnabled());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        assert(plc.setPlcProfile(static_cast<slmp::highlevel::PlcProfile>(0x7FU)) ==
               slmp::Error::InvalidArgument);
        assert(plc.plcProfile() == slmp::PlcProfile::IqR);
        assert(plc.frameType() == slmp::FrameType::Frame4E);
        assert(plc.compatibilityMode() == slmp::CompatibilityMode::iQR);
        assert(plc.setManualProfile(
                   slmp::PlcProfile::IqR,
                   static_cast<slmp::FrameType>(0x7FU),
                   slmp::CompatibilityMode::iQR
               ) == slmp::Error::InvalidArgument);
        assert(plc.setManualProfile(
                   slmp::PlcProfile::IqR,
                   slmp::FrameType::Frame4E,
                   static_cast<slmp::CompatibilityMode>(0x7FU)
               ) == slmp::Error::InvalidArgument);
        assert(plc.plcProfile() == slmp::PlcProfile::IqR);
        assert(plc.frameType() == slmp::FrameType::Frame4E);
        assert(plc.compatibilityMode() == slmp::CompatibilityMode::iQR);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        const slmp::highlevel::PlcProfile q_profiles[] = {
            slmp::highlevel::PlcProfile::LCpu,
            slmp::highlevel::PlcProfile::QnU,
        };
        for (size_t i = 0; i < sizeof(q_profiles) / sizeof(q_profiles[0]); ++i) {
            plc.setPlcProfile(q_profiles[i]);
            assert(plc.plcProfile() == q_profiles[i]);
            assert(plc.frameType() == slmp::FrameType::Frame3E);
            assert(plc.compatibilityMode() == slmp::CompatibilityMode::Legacy);
            assert(!plc.blockAccessEnabled());
            plc.setBlockAccessEnabled(true);
            assert(!plc.blockAccessEnabled());
        }
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        assert(plc.setPlcProfile(slmp::highlevel::PlcProfile::QCpu) ==
               slmp::Error::InvalidArgument);
        assert(plc.plcProfile() == slmp::PlcProfile::IqR);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        plc.setPlcProfile(slmp::highlevel::PlcProfile::QCpuQj71E71100);
        assert(plc.plcProfile() == slmp::PlcProfile::QCpuQj71E71100);
        assert(plc.frameType() == slmp::FrameType::Frame4E);
        assert(plc.compatibilityMode() == slmp::CompatibilityMode::Legacy);
        assert(plc.blockAccessEnabled());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::QnUDV);
        assert(plc.frameType() == slmp::FrameType::Frame3E);
        assert(plc.compatibilityMode() == slmp::CompatibilityMode::Legacy);
        assert(!plc.blockAccessEnabled());
        assert(!plc.blockAccessEnabled());

        assert(plc.setManualProfile(
                   slmp::PlcProfile::QnUDV,
                   slmp::FrameType::Frame4E,
                   slmp::CompatibilityMode::Legacy
               ) == slmp::Error::Ok);
        assert(plc.plcProfile() == slmp::PlcProfile::QnUDV);
        assert(plc.frameType() == slmp::FrameType::Frame4E);
        plc.setBlockAccessEnabled(true);
        assert(!plc.blockAccessEnabled());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.setManualProfile(
                   slmp::PlcProfile::QCpu,
                   slmp::FrameType::Frame3E,
                   slmp::CompatibilityMode::Legacy
               ) == slmp::Error::InvalidArgument);
        assert(plc.plcProfile() == slmp::PlcProfile::IqR);
        assert(plc.frameType() == slmp::FrameType::Frame4E);
        assert(plc.compatibilityMode() == slmp::CompatibilityMode::iQR);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        uint16_t value = 0U;
        assert(plc.beginReadWords(
                   slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)),
                   1U,
                   &value,
                   1U,
                   1000U
               ) == slmp::Error::Ok);
        assert(plc.isBusy());
        assert(plc.setPlcProfile(slmp::PlcProfile::IqF) == slmp::Error::Busy);
        assert(plc.setManualProfile(
                   slmp::PlcProfile::IqR,
                   slmp::FrameType::Frame3E,
                   slmp::CompatibilityMode::iQR
               ) == slmp::Error::Busy);
        assert(plc.plcProfile() == slmp::PlcProfile::IqR);
        assert(plc.frameType() == slmp::FrameType::Frame4E);
        assert(plc.compatibilityMode() == slmp::CompatibilityMode::iQR);
    }
}

void testPublicProfileLimitLookup() {
    const slmp::ProfileLimitKey keys[] = {
        slmp::ProfileLimitKey::DirectWordRead,
        slmp::ProfileLimitKey::DirectWordWrite,
        slmp::ProfileLimitKey::DirectBitRead,
        slmp::ProfileLimitKey::DirectBitWrite,
        slmp::ProfileLimitKey::RandomReadWord,
        slmp::ProfileLimitKey::RandomWriteWord,
        slmp::ProfileLimitKey::RandomWriteBit,
        slmp::ProfileLimitKey::MonitorRegisterWord,
        slmp::ProfileLimitKey::RandomReadWordExt,
        slmp::ProfileLimitKey::RandomWriteWordExt,
        slmp::ProfileLimitKey::RandomWriteBitExt,
        slmp::ProfileLimitKey::MonitorRegisterWordExt,
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        slmp::ProfileLimit limit;
        assert(slmp::profileLimit(slmp::PlcProfile::IqR, keys[i], limit));
        assert(limit.max_points > 0U);
    }

    slmp::ProfileLimit iqr_read;
    assert(slmp::profileLimit(
        slmp::PlcProfile::IqR,
        slmp::ProfileLimitKey::RandomReadWord,
        iqr_read));
    assert(iqr_read.max_points == 96U);
    assert(!iqr_read.has_weighted_max_points);

    slmp::ProfileLimit qnudv_read;
    assert(slmp::profileLimit(
        slmp::PlcProfile::QnUDV,
        slmp::ProfileLimitKey::RandomReadWord,
        qnudv_read));
    assert(qnudv_read.max_points == 192U);

    slmp::ProfileLimit iqr_write;
    assert(slmp::profileLimit(
        slmp::PlcProfile::IqR,
        slmp::ProfileLimitKey::RandomWriteWord,
        iqr_write));
    assert(iqr_write.max_points == 80U);
    assert(iqr_write.has_weighted_max_points);
    assert(iqr_write.weighted_max_points == 960U);

    slmp::ProfileLimit unchanged{7U, 11U, true};
    assert(!slmp::profileLimit(
        slmp::PlcProfile::Unspecified,
        slmp::ProfileLimitKey::RandomReadWord,
        unchanged));
    assert(unchanged.max_points == 7U);
    assert(unchanged.weighted_max_points == 11U);
    assert(unchanged.has_weighted_max_points);
}

void testLabelAbbreviationContract() {
    static const uint16_t kRootAChars[] = {'R', 'o', 'o', 't', 'A'};
    static const uint16_t kRootBChars[] = {'R', 'o', 'o', 't', 'B'};
    static const uint16_t kReferenceChars[] = {'%', '2', '.', 'M', 'e', 'm', 'b', 'e', 'r'};
    static const uint16_t kMissingDigitsChars[] = {'%'};
    static const uint16_t kOutOfRangeChars[] = {'%', '2', '.', 'M'};
    static const uint16_t kWhitespaceChars[] = {' ', '\t'};
    const slmp::LabelName abbreviations[] = {
        {kRootAChars, 5U},
        {kRootBChars, 5U},
    };
    const slmp::LabelName reference{kReferenceChars, 9U};
    const slmp::LabelName missing_digits{kMissingDigitsChars, 1U};
    const slmp::LabelName out_of_range{kOutOfRangeChars, 4U};
    const slmp::LabelName whitespace{kWhitespaceChars, 2U};

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        transport.queueResponse(makeResponse(makeGenericRequest(0x041CU, 0x0000U), 0x0000U, {0x01U, 0x00U, 0x09U, 0x00U, 0x02U, 0x00U, 0x31U, 0x00U}));
        slmp::LabelRandomReadResult result{};
        size_t result_count = 0U;
        assert(plc.readRandomLabels(&reference, 1U, &result, 1U, &result_count, 8U, abbreviations, 2U) == slmp::Error::Ok);
        assert(result_count == 1U);
        assert(readLe16(transport.lastWrite().data() + 19U) == 1U);
        assert(readLe16(transport.lastWrite().data() + 21U) == 2U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        slmp::LabelRandomReadResult result{};
        size_t result_count = 0U;
        assert(plc.readRandomLabels(&missing_digits, 1U, &result, 1U, &result_count, 8U, abbreviations, 1U) == slmp::Error::InvalidArgument);
        assert(plc.readRandomLabels(&out_of_range, 1U, &result, 1U, &result_count, 8U, abbreviations, 1U) == slmp::Error::InvalidArgument);
        assert(plc.readRandomLabels(&whitespace, 1U, &result, 1U, &result_count, 8U) == slmp::Error::InvalidArgument);
        assert(plc.readRandomLabels(&reference, 1U, &result, 1U, &result_count, 8U, abbreviations, 0x10000U) == slmp::Error::InvalidArgument);
        assert(transport.lastWrite().empty());
    }

}

void testRequestAndLabelPayloadBoundaries() {
    const slmp::TargetAddress target{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    static const uint16_t kA[] = {'A'};
    const slmp::LabelName short_label{kA, 1U};

    {
        MockTransport transport;
        std::vector<uint8_t> tx(65547U);
        uint8_t rx[64] = {};
        std::vector<uint16_t> chars(32759U, static_cast<uint16_t>('A'));
        const slmp::LabelName label{chars.data(), static_cast<uint16_t>(chars.size())};
        const slmp::LabelArrayReadPoint point{label, 1U, 1U};
        slmp::LabelArrayReadResult result{};
        size_t result_count = 0U;
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx.data(), tx.size(), rx, sizeof(rx));
        assert(plc.beginReadArrayLabels(&point, 1U, &result, 1U, &result_count, nullptr, 0U, 1000U) == slmp::Error::Ok);
        assert(plc.lastRequestFrameLength() == 65547U);
        assert(readLe16(plc.lastRequestFrame() + 11U) == 65534U);
    }

    {
        MockTransport transport;
        std::vector<uint8_t> tx(65547U);
        uint8_t rx[64] = {};
        std::vector<uint8_t> data(65516U);
        const slmp::LabelArrayWritePoint point{short_label, 1U, 65516U, data.data(), data.size()};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx.data(), tx.size(), rx, sizeof(rx));
        assert(plc.beginWriteArrayLabels(&point, 1U, nullptr, 0U, 1000U) == slmp::Error::Ok);
        assert(plc.lastRequestFrameLength() == 65547U);
    }

    {
        MockTransport transport;
        std::vector<uint8_t> tx(65547U);
        uint8_t rx[64] = {};
        std::vector<uint16_t> chars(32761U, static_cast<uint16_t>('A'));
        const slmp::LabelName label{chars.data(), static_cast<uint16_t>(chars.size())};
        slmp::LabelRandomReadResult result{};
        size_t result_count = 0U;
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx.data(), tx.size(), rx, sizeof(rx));
        assert(plc.beginReadRandomLabels(&label, 1U, &result, 1U, &result_count, 8U, nullptr, 0U, 1000U) == slmp::Error::Ok);
        assert(plc.lastRequestFrameLength() == 65547U);
    }

    {
        MockTransport transport;
        std::vector<uint8_t> tx(65547U);
        uint8_t rx[64] = {};
        std::vector<uint8_t> data(65518U);
        const slmp::LabelRandomWritePoint point{short_label, data.data(), static_cast<uint16_t>(data.size())};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx.data(), tx.size(), rx, sizeof(rx));
        assert(plc.beginWriteRandomLabels(&point, 1U, nullptr, 0U, 1000U) == slmp::Error::Ok);
        assert(plc.lastRequestFrameLength() == 65547U);
    }

    {
        MockTransport transport;
        std::vector<uint8_t> tx(65549U);
        uint8_t rx[64] = {};
        std::vector<uint8_t> oversized_data(65520U);
        const slmp::LabelRandomWritePoint oversized{short_label, oversized_data.data(), static_cast<uint16_t>(oversized_data.size())};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx.data(), tx.size(), rx, sizeof(rx));
        assert(plc.beginWriteRandomLabels(&oversized, 1U, nullptr, 0U, 1000U) == slmp::Error::InvalidArgument);
        assert(plc.lastRequestFrameLength() == 0U);
        assert(transport.writeHistory().empty());
        uint8_t small_data[2] = {};
        const slmp::LabelRandomWritePoint small{short_label, small_data, sizeof(small_data)};
        assert(plc.beginWriteRandomLabels(&small, 1U, nullptr, 0U, 1001U) == slmp::Error::Ok);
        assert(readLe16(plc.lastRequestFrame() + 2U) == 0U);
    }

    for (const slmp::FrameType frame_type : {slmp::FrameType::Frame3E, slmp::FrameType::Frame4E}) {
        MockTransport transport;
        transport.setMaximumRequestFrameSize(65507U);
        std::vector<uint8_t> tx(65509U);
        uint8_t rx[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx.data(), tx.size(), rx, sizeof(rx));
        assert(plc.setManualProfile(slmp::PlcProfile::IqR, frame_type, slmp::CompatibilityMode::iQR) == slmp::Error::Ok);
        const size_t payload_maximum = frame_type == slmp::FrameType::Frame4E ? 65488U : 65492U;
        std::vector<uint8_t> exact_data(payload_maximum - 10U);
        const slmp::LabelRandomWritePoint exact{short_label, exact_data.data(), static_cast<uint16_t>(exact_data.size())};
        assert(plc.beginWriteRandomLabels(&exact, 1U, nullptr, 0U, 1000U) == slmp::Error::Ok);
        assert(plc.lastRequestFrameLength() == 65507U);
    }

    {
        MockTransport transport;
        transport.setMaximumRequestFrameSize(65507U);
        std::vector<uint8_t> tx(65509U);
        uint8_t rx[64] = {};
        std::vector<uint8_t> oversized_data(65480U);
        const slmp::LabelRandomWritePoint oversized{short_label, oversized_data.data(), static_cast<uint16_t>(oversized_data.size())};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx.data(), tx.size(), rx, sizeof(rx));
        assert(plc.beginWriteRandomLabels(&oversized, 1U, nullptr, 0U, 1000U) == slmp::Error::InvalidArgument);
        assert(plc.lastRequestFrameLength() == 0U);
        uint8_t small_data[2] = {};
        const slmp::LabelRandomWritePoint small{short_label, small_data, sizeof(small_data)};
        assert(plc.beginWriteRandomLabels(&small, 1U, nullptr, 0U, 1001U) == slmp::Error::Ok);
        assert(readLe16(plc.lastRequestFrame() + 2U) == 0U);
    }

    {
        MockTransport transport;
        std::vector<uint8_t> tx(65549U);
        uint8_t rx[64] = {};
        std::vector<uint16_t> abbreviation_chars(32761U, static_cast<uint16_t>('R'));
        const slmp::LabelName abbreviation{abbreviation_chars.data(), static_cast<uint16_t>(abbreviation_chars.size())};
        const slmp::LabelName labels[] = {short_label, short_label};
        slmp::LabelRandomReadResult results[2] = {};
        size_t result_count = 0U;
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx.data(), tx.size(), rx, sizeof(rx));
        assert(plc.beginReadRandomLabels(labels, 2U, results, 2U, &result_count, 14U, &abbreviation, 1U, 1000U) == slmp::Error::InvalidArgument);
        assert(plc.lastRequestFrameLength() == 0U);
    }

}

void testLabelWireContract() {
    static const uint16_t kLabelChars[] = {'L', 'a', 'b', 'e', 'l'};
    const slmp::LabelName label{kLabelChars, 5U};
    struct LengthCase {
        uint8_t unit;
        uint16_t logical_length;
        size_t wire_bytes;
    };
    const LengthCase cases[] = {
        {0U, 1U, 2U},
        {0U, 6U, 2U},
        {0U, 16U, 2U},
        {0U, 17U, 4U},
        {0U, 32U, 4U},
        {1U, 1U, 2U},
        {1U, 2U, 2U},
        {1U, 3U, 4U},
        {1U, 4U, 4U},
    };

    {
        MockTransport transport;
        uint8_t tx_buffer[1024] = {};
        uint8_t rx_buffer[1024] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        slmp::LabelArrayReadPoint points[sizeof(cases) / sizeof(cases[0])] = {};
        std::vector<uint8_t> payload;
        appendLe16(payload, static_cast<uint16_t>(sizeof(cases) / sizeof(cases[0])));
        for (size_t i = 0U; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            points[i] = slmp::LabelArrayReadPoint{label, cases[i].unit, cases[i].logical_length};
            payload.push_back(0xFEU);
            payload.push_back(cases[i].unit);
            appendLe16(payload, cases[i].logical_length);
            payload.insert(payload.end(), cases[i].wire_bytes, 0xA5U);
        }
        transport.queueResponse(makeResponse(makeGenericRequest(0x041AU, 0x0000U), 0x0000U, payload));
        slmp::LabelArrayReadResult results[sizeof(cases) / sizeof(cases[0])] = {};
        size_t result_count = 99U;
        assert(plc.readArrayLabels(points, sizeof(cases) / sizeof(cases[0]), results, sizeof(cases) / sizeof(cases[0]), &result_count) == slmp::Error::Ok);
        assert(result_count == sizeof(cases) / sizeof(cases[0]));
        for (size_t i = 0U; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            assert(results[i].dt_id == 0xFEU);
            assert(results[i].data_bytes == cases[i].wire_bytes);
        }
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[1024] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        uint8_t data[sizeof(cases) / sizeof(cases[0])][4] = {};
        slmp::LabelArrayWritePoint points[sizeof(cases) / sizeof(cases[0])] = {};
        for (size_t i = 0U; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            points[i] = slmp::LabelArrayWritePoint{
                label,
                cases[i].unit,
                cases[i].logical_length,
                data[i],
                cases[i].wire_bytes,
            };
        }
        transport.queueResponse(makeResponse(makeGenericRequest(0x141AU, 0x0000U), 0x0000U, {}));
        assert(plc.writeArrayLabels(points, sizeof(cases) / sizeof(cases[0])) == slmp::Error::Ok);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        const uint8_t data[12] = {};
        slmp::LabelArrayReadPoint zero_read{label, 0U, 0U};
        slmp::LabelArrayReadResult read_result{};
        size_t result_count = 99U;
        assert(plc.readArrayLabels(&zero_read, 1U, &read_result, 1U, &result_count) == slmp::Error::InvalidArgument);
        const slmp::LabelArrayReadPoint invalid_unit_read{label, 2U, 1U};
        assert(plc.readArrayLabels(&invalid_unit_read, 1U, &read_result, 1U, &result_count) == slmp::Error::InvalidArgument);
        const slmp::LabelArrayWritePoint invalid_unit_write{label, 2U, 1U, data, 2U};
        const slmp::LabelArrayWritePoint wrong_bit{label, 0U, 6U, data, 12U};
        const slmp::LabelArrayWritePoint wrong_byte{label, 1U, 3U, data, 3U};
        assert(plc.writeArrayLabels(&invalid_unit_write, 1U) == slmp::Error::InvalidArgument);
        assert(plc.writeArrayLabels(&wrong_bit, 1U) == slmp::Error::InvalidArgument);
        assert(plc.writeArrayLabels(&wrong_byte, 1U) == slmp::Error::InvalidArgument);
        const slmp::LabelRandomWritePoint empty{label, data, 0U};
        const slmp::LabelRandomWritePoint odd{label, data, 3U};
        assert(plc.writeRandomLabels(&empty, 1U) == slmp::Error::InvalidArgument);
        assert(plc.writeRandomLabels(&odd, 1U) == slmp::Error::InvalidArgument);
        assert(transport.lastWrite().empty());
    }

    const slmp::LabelArrayReadPoint requested{label, 0U, 6U};
    const std::vector<std::vector<uint8_t> > malformed_array = {
        {0x00U, 0x00U},
        {0x01U, 0x00U, 0x01U, 0x02U, 0x06U, 0x00U, 0x00U, 0x00U},
        {0x01U, 0x00U, 0x01U, 0x00U, 0x06U},
        {0x01U, 0x00U, 0x01U, 0x00U, 0x00U, 0x00U},
        {0x01U, 0x00U, 0x01U, 0x00U, 0x02U},
        {0x01U, 0x00U, 0x01U, 0x01U, 0x06U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U},
        {0x01U, 0x00U, 0x01U, 0x00U, 0x05U, 0x00U, 0x00U, 0x00U},
        {0x01U, 0x00U, 0x01U, 0x00U, 0x06U, 0x00U, 0x00U},
        {0x01U, 0x00U, 0x01U, 0x00U, 0x06U, 0x00U, 0x00U, 0x00U, 0xFFU},
    };
    for (size_t i = 0U; i < malformed_array.size(); ++i) {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        transport.queueResponse(makeResponse(makeGenericRequest(0x041AU, 0x0000U), 0x0000U, malformed_array[i]));
        slmp::LabelArrayReadResult result{};
        size_t result_count = 99U;
        assert(plc.readArrayLabels(&requested, 1U, &result, 1U, &result_count) == slmp::Error::ProtocolError);
        assert(result_count == 0U);
    }

    const std::vector<std::vector<uint8_t> > malformed_random = {
        {0x00U, 0x00U},
        {0x01U, 0x00U, 0x01U, 0x00U, 0x00U, 0x00U},
        {0x01U, 0x00U, 0x01U, 0x00U, 0x03U, 0x00U, 0x00U, 0x00U, 0x00U},
        {0x01U, 0x00U, 0x01U, 0x00U, 0x02U, 0x00U, 0x00U},
        {0x01U, 0x00U, 0x01U, 0x00U, 0x02U, 0x00U, 0x00U, 0x00U, 0xFFU},
    };
    for (size_t i = 0U; i < malformed_random.size(); ++i) {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        transport.queueResponse(makeResponse(makeGenericRequest(0x041CU, 0x0000U), 0x0000U, malformed_random[i]));
        slmp::LabelRandomReadResult result{};
        size_t result_count = 99U;
        assert(plc.readRandomLabels(&label, 1U, &result, 1U, &result_count, 8U) == slmp::Error::ProtocolError);
        assert(result_count == 0U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        transport.queueResponse(makeResponse(makeGenericRequest(0x041CU, 0x0000U), 0x0000U, {0x01U, 0x00U, 0xFEU, 0xFFU, 0x02U, 0x00U, 0x31U, 0x00U}));
        slmp::LabelRandomReadResult result{};
        size_t result_count = 0U;
        assert(plc.readRandomLabels(&label, 1U, &result, 1U, &result_count, 8U) == slmp::Error::Ok);
        assert(result.dt_id == 0xFEU);
        assert(result.spare == 0xFFU);
    }
}

void testExtendedLinkDirectLayoutSelection() {
    static_assert(
        std::is_same<slmp::ExtDeviceSpec, slmp::ExtendedDeviceSpec>::value,
        "ExtDeviceSpec must remain an alias of ExtendedDeviceSpec");
    MockTransport transport;
    uint8_t tx_buffer[256] = {};
    uint8_t rx_buffer[256] = {};
    slmp::SlmpClient plc(
        transport,
        slmp::PlcProfile::IqR,
        slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
        tx_buffer,
        sizeof(tx_buffer),
        rx_buffer,
        sizeof(rx_buffer)
    );
    const slmp::ExtendedDeviceSpec link_word[] = {
        slmp::ExtendedDeviceSpec::linkDirect(1U, slmp::DeviceCode::W, 0U),
    };
    const slmp::ExtendedDeviceSpec link_bit[] = {
        slmp::ExtendedDeviceSpec::linkDirect(1U, slmp::DeviceCode::X, 0U),
    };
    uint16_t read_value = 0U;
    const uint16_t write_value = 0x1234U;
    const bool bit_value = true;

    transport.queueResponse(makeResponse(makeGenericRequestWithSerial(0U, 0x0403U, 0x0080U), 0x0000U, {0x34U, 0x12U}));
    assert(plc.readRandomExtended(link_word, 1U, &read_value, 1U, nullptr, 0U, nullptr, 0U) == slmp::Error::Ok);
    assert(read_value == 0x1234U);
    assert(readLe16(transport.lastWrite().data() + 17U) == 0x0080U);
    assert(transport.lastWrite().size() == 32U);
    const uint8_t expected_read_payload[] = {
        0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0xB4U, 0x00U, 0x00U, 0x01U, 0x00U, 0xF9U,
    };
    assert(std::memcmp(transport.lastWrite().data() + 19U, expected_read_payload, sizeof(expected_read_payload)) == 0);

    transport.queueResponse(makeResponse(makeGenericRequestWithSerial(1U, 0x1402U, 0x0080U), 0x0000U, {}));
    assert(plc.writeRandomWordsExtended(link_word, &write_value, 1U, nullptr, nullptr, 0U) == slmp::Error::Ok);
    assert(readLe16(transport.lastWrite().data() + 17U) == 0x0080U);
    assert(transport.lastWrite().size() == 34U);
    const uint8_t expected_write_payload[] = {
        0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0xB4U, 0x00U, 0x00U, 0x01U, 0x00U, 0xF9U, 0x34U, 0x12U,
    };
    assert(std::memcmp(transport.lastWrite().data() + 19U, expected_write_payload, sizeof(expected_write_payload)) == 0);

    transport.queueResponse(makeResponse(makeGenericRequestWithSerial(2U, 0x1402U, 0x0081U), 0x0000U, {}));
    assert(plc.writeRandomBitsExtended(link_bit, &bit_value, 1U) == slmp::Error::Ok);
    assert(readLe16(transport.lastWrite().data() + 17U) == 0x0081U);
    assert(transport.lastWrite().size() == 32U);
    const uint8_t expected_bit_payload[] = {
        0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x9CU, 0x00U, 0x00U, 0x01U, 0x00U, 0xF9U, 0x01U,
    };
    assert(std::memcmp(transport.lastWrite().data() + 19U, expected_bit_payload, sizeof(expected_bit_payload)) == 0);

    transport.queueResponse(makeResponse(makeGenericRequestWithSerial(3U, 0x0801U, 0x0080U), 0x0000U, {}));
    assert(plc.registerMonitorDevicesExtended(link_word, 1U, nullptr, 0U) == slmp::Error::Ok);
    assert(readLe16(transport.lastWrite().data() + 17U) == 0x0080U);
    assert(transport.lastWrite().size() == 32U);
    assert(std::memcmp(transport.lastWrite().data() + 19U, expected_read_payload, sizeof(expected_read_payload)) == 0);

    const size_t request_count = transport.writeHistory().size();
    const slmp::ExtDeviceSpec mixed[] = {
        slmp::ExtDeviceSpec::linkDirect(1U, slmp::DeviceCode::W, 0U),
        slmp::ExtDeviceSpec::moduleBuf(1U, false, 0U),
    };
    uint16_t mixed_values[2] = {};
    assert(plc.readRandomExt(mixed, 2U, mixed_values, 2U, nullptr, 0U, nullptr, 0U) == slmp::Error::InvalidArgument);
    assert(plc.writeRandomWordsExt(mixed, mixed_values, 2U, nullptr, nullptr, 0U) == slmp::Error::InvalidArgument);
    assert(plc.registerMonitorDevicesExt(mixed, 2U, nullptr, 0U) == slmp::Error::InvalidArgument);
    const slmp::ExtDeviceSpec mixed_bits[] = {
        slmp::ExtDeviceSpec::linkDirect(1U, slmp::DeviceCode::X, 0U),
        slmp::ExtDeviceSpec::moduleBuf(1U, false, 0U),
    };
    const bool mixed_bit_values[] = {true, false};
    // C++ exposes only link-direct or module-buffer semantic entries; module
    // buffers are not writable through the random-bit route, so this mixed
    // shape is rejected by the stronger device-route guard first.
    assert(plc.writeRandomBitsExt(mixed_bits, mixed_bit_values, 2U) == slmp::Error::UnsupportedDevice);
    assert(transport.writeHistory().size() == request_count);

    const slmp::ExtDeviceSpec overflow[] = {
        slmp::ExtDeviceSpec::linkDirect(1U, slmp::DeviceCode::W, 0x01000000UL),
    };
    const slmp::ExtDeviceSpec bit_overflow[] = {
        slmp::ExtDeviceSpec::linkDirect(1U, slmp::DeviceCode::X, 0x01000000UL),
    };
    assert(plc.readRandomExt(overflow, 1U, &read_value, 1U, nullptr, 0U, nullptr, 0U) == slmp::Error::InvalidArgument);
    assert(plc.writeRandomWordsExt(overflow, &write_value, 1U, nullptr, nullptr, 0U) == slmp::Error::InvalidArgument);
    assert(plc.writeRandomBitsExt(bit_overflow, &bit_value, 1U) == slmp::Error::InvalidArgument);
    assert(plc.registerMonitorDevicesExt(overflow, 1U, nullptr, 0U) == slmp::Error::InvalidArgument);
    assert(plc.readWordsExtended(overflow[0], 1U, &read_value, 1U) == slmp::Error::InvalidArgument);
    assert(plc.writeWordsExtended(overflow[0], &write_value, 1U) == slmp::Error::InvalidArgument);
    bool read_bit = false;
    assert(plc.readBitsExtended(bit_overflow[0], 1U, &read_bit, 1U) == slmp::Error::InvalidArgument);
    assert(plc.writeBitsExtended(bit_overflow[0], &bit_value, 1U) == slmp::Error::InvalidArgument);
    assert(transport.writeHistory().size() == request_count);
}

void testExtendedCanonicalMigrationDelegates() {
    const slmp::TargetAddress target{
        0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    MockTransport canonical_transport;
    MockTransport alias_transport;
    uint8_t canonical_tx[256] = {};
    uint8_t canonical_rx[128] = {};
    uint8_t alias_tx[256] = {};
    uint8_t alias_rx[128] = {};
    slmp::SlmpClient canonical(
        canonical_transport, slmp::PlcProfile::IqR, target,
        canonical_tx, sizeof(canonical_tx), canonical_rx, sizeof(canonical_rx));
    slmp::SlmpClient alias(
        alias_transport, slmp::PlcProfile::IqR, target,
        alias_tx, sizeof(alias_tx), alias_rx, sizeof(alias_rx));
    const slmp::ExtendedDeviceSpec word =
        slmp::ExtendedDeviceSpec::moduleBuf(1U, false, 10U);
    const slmp::ExtendedDeviceSpec bit =
        slmp::ExtendedDeviceSpec::linkDirect(
            1U, slmp::DeviceCode::B, 10U);
    uint16_t read_value = 0U;
    const uint16_t write_value = 0x1234U;
    const bool bit_value = true;

    auto assert_same_frame = [&]() {
        assert(canonical.lastRequestFrameLength() ==
               alias.lastRequestFrameLength());
        assert(std::equal(
            canonical.lastRequestFrame(),
            canonical.lastRequestFrame() + canonical.lastRequestFrameLength(),
            alias.lastRequestFrame()));
        canonical.close();
        alias.close();
        assert(canonical.connect("mock", 1U));
        assert(alias.connect("mock", 1U));
    };

    assert(canonical.beginReadRandomExtended(
               &word, 1U, &read_value, 1U,
               nullptr, 0U, nullptr, 0U, 1000U) == slmp::Error::Ok);
    assert(alias.beginReadRandomExt(
               &word, 1U, &read_value, 1U,
               nullptr, 0U, nullptr, 0U, 1000U) == slmp::Error::Ok);
    assert_same_frame();

    assert(canonical.beginWriteRandomWordsExtended(
               &word, &write_value, 1U,
               nullptr, nullptr, 0U, 1000U) == slmp::Error::Ok);
    assert(alias.beginWriteRandomWordsExt(
               &word, &write_value, 1U,
               nullptr, nullptr, 0U, 1000U) == slmp::Error::Ok);
    assert_same_frame();

    assert(canonical.beginWriteRandomBitsExtended(
               &bit, &bit_value, 1U, 1000U) == slmp::Error::Ok);
    assert(alias.beginWriteRandomBitsExt(
               &bit, &bit_value, 1U, 1000U) == slmp::Error::Ok);
    assert_same_frame();

    assert(canonical.beginRegisterMonitorDevicesExtended(
               &word, 1U, nullptr, 0U, 1000U) == slmp::Error::Ok);
    assert(alias.beginRegisterMonitorDevicesExt(
               &word, 1U, nullptr, 0U, 1000U) == slmp::Error::Ok);
    assert_same_frame();

    const slmp::ExtendedDeviceSpec invalid =
        slmp::ExtendedDeviceSpec::moduleBuf(1U, true, 0U);
    assert(canonical.readRandomExtended(
               &invalid, 1U, &read_value, 1U,
               nullptr, 0U, nullptr, 0U) == slmp::Error::InvalidArgument);
    assert(alias.readRandomExt(
               &invalid, 1U, &read_value, 1U,
               nullptr, 0U, nullptr, 0U) == slmp::Error::InvalidArgument);
}

void testQSeriesBlockRouteGuard() {
    const slmp::highlevel::PlcProfile q_profiles[] = {
        slmp::highlevel::PlcProfile::LCpu,
        slmp::highlevel::PlcProfile::QnU,
    };
    for (size_t i = 0; i < sizeof(q_profiles) / sizeof(q_profiles[0]); ++i) {
        {
            MockTransport transport;
            uint8_t tx_buffer[128] = {};
            uint8_t rx_buffer[128] = {};
            slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
            plc.setPlcProfile(slmp::PlcProfile::IqR);
            plc.setPlcProfile(q_profiles[i]);

            const slmp::DeviceBlockRead word_blocks[] = {
                slmp::dev::blockRead(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)), 1),
            };
            const slmp::DeviceBlockRead bit_blocks[] = {
                slmp::dev::blockRead(slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(100)), 1),
            };
            uint16_t word_values[1] = {};
            uint16_t bit_values[1] = {};
            assert(plc.readBlock(word_blocks, 1, bit_blocks, 1, word_values, 1, bit_values, 1) ==
                   slmp::Error::ProfileFeatureBlocked);
            assert(plc.hasLastProfileFeatureErrorInfo());
            assert(std::string(plc.lastProfileFeatureErrorInfo().feature_key) == "block");
            assert(transport.lastWrite().empty());
        }

        {
            MockTransport transport;
            uint8_t tx_buffer[128] = {};
            uint8_t rx_buffer[128] = {};
            slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
            plc.setPlcProfile(slmp::PlcProfile::IqR);
            plc.setPlcProfile(q_profiles[i]);

            const uint16_t word_data[] = {1U};
            const uint16_t bit_data[] = {1U};
            const slmp::DeviceBlockWrite word_blocks[] = {
                slmp::dev::blockWrite(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)), word_data, 1),
            };
            const slmp::DeviceBlockWrite bit_blocks[] = {
                slmp::dev::blockWrite(slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(100)), bit_data, 1),
            };
            assert(plc.writeBlock(word_blocks, 1, bit_blocks, 1) == slmp::Error::ProfileFeatureBlocked);
            assert(plc.hasLastProfileFeatureErrorInfo());
            assert(std::string(plc.lastProfileFeatureErrorInfo().feature_key) == "block");
            assert(transport.lastWrite().empty());
        }
    }
}

void testCapabilityProfileFixtureSnapshot() {
    const std::string json = readTextFile("tests/fixtures/slmp_ethernet_profiles.json");
    assertContains(json, "\"schema_version\": 1");
    assertContains(json, "\"scope\": \"slmp-ethernet-port\"");
    assertContains(json, "\"default_strict\": true");

    size_t descriptor_count = 0U;
    const slmp::highlevel::PlcProfileDescriptor* descriptors =
        slmp::highlevel::plcProfileDescriptors(descriptor_count);
    for (size_t i = 0U; i < descriptor_count; ++i) {
        assertContains(json, (std::string("\"") + descriptors[i].canonical_name + "\"").c_str());
    }

    assertContains(json, "\"type_name\"");
    assertContains(json, "\"ext_module_access\"");
    assertContains(json, "\"ext_link_direct\"");
    assertContains(json, "\"hg_cpu_buffer\"");
    assertContains(json, "\"long_device_path\"");
    assertContains(json, "\"lz_32bit_path\"");
    assertContains(json, "\"blocked\"");
    assertContains(json, "\"unverified\"");
    assertContains(json, "\"config-dependent\"");
    assertContains(json, "\"delegated\"");

    assertContains(json, "\"direct_bit_read\"");
    assertContains(json, "\"max\": 3584");
    assertContains(json, "\"random_write_word\"");
    assertContains(json, "\"random_read_word_ext\"");
    assertContains(json, "\"random_write_word_ext\"");
    assertContains(json, "\"random_write_bit_ext\"");
    assertContains(json, "\"monitor_register_word_ext\"");
    assertContains(json, "\"weighted_max\": 1920");
    assertContains(json, "\"S\": \"read-only\"");
    assertContains(json, "\"S\": \"read-write\"");

    for (size_t i = 0U; i < descriptor_count; ++i) {
        slmp::highlevel::PlcProfile profile = slmp::highlevel::PlcProfile::Unspecified;
        assert(slmp::highlevel::parsePlcProfile(descriptors[i].canonical_name, profile) == slmp::Error::Ok);
        assertProfileDisplayName(json, descriptors[i].canonical_name, profile);
    }
}

void testUnspecifiedProfileDoesNotSend() {
    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::Unspecified, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0x34, 0x12}));
        uint16_t value = 0U;
        assert(plc.readOneWord(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)), value) == slmp::Error::InvalidArgument);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.setManualProfile(
                   slmp::PlcProfile::Unspecified,
                   slmp::FrameType::Frame3E,
                   slmp::CompatibilityMode::iQR
               ) == slmp::Error::InvalidArgument);
        assert(plc.plcProfile() == slmp::PlcProfile::IqR);
        assert(plc.frameType() == slmp::FrameType::Frame4E);
        assert(plc.compatibilityMode() == slmp::CompatibilityMode::iQR);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::Unspecified, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0x34, 0x12}));
        slmp::highlevel::Value value{};
        assert(slmp::highlevel::readTyped(plc, "D100:U", value) == slmp::Error::InvalidArgument);
        assert(slmp::highlevel::writeTyped(plc, "D100:U", slmp::highlevel::Value::u16Value(0x1234U)) ==
               slmp::Error::InvalidArgument);

        const std::vector<std::string> addresses = {"D100:U"};
        slmp::highlevel::Snapshot snapshot;
        assert(slmp::highlevel::readNamed(plc, addresses, snapshot) == slmp::Error::InvalidArgument);
        assert(slmp::highlevel::writeNamed(plc, snapshot) == slmp::Error::InvalidArgument);

        slmp::highlevel::ReadPlan plan;
        assert(slmp::highlevel::compileReadPlan(addresses, slmp::PlcProfile::IqR, plan) == slmp::Error::Ok);
        slmp::highlevel::Poller poller;
        assert(poller.compile(addresses, slmp::PlcProfile::Unspecified) == slmp::Error::InvalidArgument);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.setPlcProfile(static_cast<slmp::PlcProfile>(0x7FU)) == slmp::Error::InvalidArgument);

        transport.queueResponse(makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0x34, 0x12}));
        uint16_t value = 0U;
        assert(plc.plcProfile() == slmp::PlcProfile::IqR);
        assert(plc.readOneWord(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)), value) == slmp::Error::Ok);
        assert(!transport.lastWrite().empty());
    }
}

void testCapabilityProfileGuards() {
    const slmp::PlcProfile measured_blocked_profiles[] = {
        slmp::PlcProfile::LCpu,
        slmp::PlcProfile::QnU,
        slmp::PlcProfile::QnUDV,
    };
    for (size_t i = 0; i < sizeof(measured_blocked_profiles) / sizeof(measured_blocked_profiles[0]); ++i) {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(measured_blocked_profiles[i]);

        const slmp::DeviceBlockRead word_blocks[] = {
            slmp::dev::blockRead({measured_blocked_profiles[i], slmp::DeviceCode::D, 100U}, 1),
        };
        uint16_t word_values[1] = {};
        assert(plc.readBlock(word_blocks, 1, nullptr, 0, word_values, 1, nullptr, 0) ==
               slmp::Error::ProfileFeatureBlocked);
        assert(plc.hasLastProfileFeatureErrorInfo());
        assert(std::string(plc.lastProfileFeatureErrorInfo().feature_key) == "block");
        assert(std::string(plc.lastProfileFeatureErrorInfo().state) == "blocked");
        assert(transport.lastWrite().empty());

    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::QCpuQj71E71100);

        const slmp::DeviceBlockRead word_blocks[] = {
            slmp::dev::blockRead(slmp::dev::D(slmp::PlcProfile::QCpuQj71E71100, slmp::dev::dec(100)), 1),
        };
        uint16_t word_values[1] = {};
        std::vector<uint8_t> dummy_request = makeGenericRequest(0x0406U, 0x0000U);
        transport.queueResponse(makeResponse(dummy_request, 0x0000U, {0x34, 0x12}));
        assert(plc.readBlock(word_blocks, 1, nullptr, 0, word_values, 1, nullptr, 0) == slmp::Error::Ok);
        assert(!transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::QnUDV);
        slmp::TypeNameInfo type_name{};
        assert(plc.readTypeName(type_name) == slmp::Error::ProfileFeatureBlocked);
        assert(std::string(plc.lastProfileFeatureErrorInfo().feature_key) == "type_name");
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqF);
        const slmp::DeviceAddress monitor_devices[] = {slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(10))};
        assert(plc.registerMonitorDevices(monitor_devices, 1, nullptr, 0) == slmp::Error::ProfileFeatureBlocked);
        assert(std::string(plc.lastProfileFeatureErrorInfo().feature_key) == "monitor");
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqF);
        uint16_t value = 0;
        assert(plc.readWordsExtended(
                   slmp::ExtendedDeviceSpec::linkDirect(1, slmp::DeviceCode::D, 0),
                   1, &value, 1) == slmp::Error::ProfileFeatureBlocked);
        assert(std::string(plc.lastProfileFeatureErrorInfo().feature_key) == "ext_link_direct");
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqL);
        uint16_t value = 0;
        assert(plc.readWordsExtended(
                   slmp::ExtendedDeviceSpec::moduleBuf(0x03E0, true, 10),
                   1, &value, 1) == slmp::Error::ProfileFeatureBlocked);
        assert(std::string(plc.lastProfileFeatureErrorInfo().feature_key) == "hg_cpu_buffer");
        assert(transport.lastWrite().empty());
    }

    {
        std::vector<slmp::DeviceAddress> dword_devices(69U, slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(2000)));
        std::vector<uint32_t> values(69U, 0U);

        MockTransport iqr_transport;
        uint8_t iqr_tx[2048] = {};
        uint8_t iqr_rx[64] = {};
        slmp::SlmpClient iqr(iqr_transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, iqr_tx, sizeof(iqr_tx), iqr_rx, sizeof(iqr_rx));
        iqr.setPlcProfile(slmp::PlcProfile::IqR);
        assert(iqr.beginWriteRandomWords(nullptr, nullptr, 0, dword_devices.data(), values.data(), dword_devices.size(), 1000U) ==
               slmp::Error::InvalidArgument);

        MockTransport iql_transport;
        uint8_t iql_tx[2048] = {};
        uint8_t iql_rx[64] = {};
        slmp::SlmpClient iql(iql_transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, iql_tx, sizeof(iql_tx), iql_rx, sizeof(iql_rx));
        iql.setPlcProfile(slmp::PlcProfile::IqL);
        assert(iql.beginWriteRandomWords(nullptr, nullptr, 0, dword_devices.data(), values.data(), dword_devices.size(), 1000U) ==
               slmp::Error::InvalidArgument);

        std::vector<slmp::DeviceAddress> iqf_dword_devices(138U, slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(9000)));
        std::vector<uint32_t> iqf_values(138U, 0U);
        MockTransport iqf_transport;
        uint8_t iqf_tx[4096] = {};
        uint8_t iqf_rx[64] = {};
        slmp::SlmpClient iqf(iqf_transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, iqf_tx, sizeof(iqf_tx), iqf_rx, sizeof(iqf_rx));
        iqf.setPlcProfile(slmp::PlcProfile::IqF);
        assert(iqf.beginWriteRandomWords(nullptr, nullptr, 0, iqf_dword_devices.data(), iqf_values.data(), iqf_dword_devices.size(), 1000U) ==
               slmp::Error::InvalidArgument);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        bool bits[1] = {true};
        assert(plc.writeBits(slmp::dev::S(slmp::PlcProfile::IqR, slmp::dev::dec(0)), bits, 1) == slmp::Error::UnsupportedDevice);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[4096] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);
        std::vector<uint16_t> words(961U, 0U);
        assert(plc.writeWords(slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(0)), words.data(), words.size()) == slmp::Error::InvalidArgument);
        assert(transport.lastWrite().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqF);
        transport.queueResponse(makeResponse3E(makeGenericRequest3E(0x1401U, 0x0001U), 0x0000U, {}));
        bool bits[1] = {true};
        assert(plc.writeBits(slmp::dev::S(slmp::PlcProfile::IqF, slmp::dev::dec(0)), bits, 1) == slmp::Error::Ok);
        assert(!transport.lastWrite().empty());
    }
}

void testPlcProfileDescriptors() {
    size_t count = 0U;
    const slmp::highlevel::PlcProfileDescriptor* descriptors =
        slmp::highlevel::plcProfileDescriptors(count);
    assert(descriptors != nullptr);

    const std::string json = readTextFile("tests/fixtures/slmp_ethernet_profiles.json");
    const std::vector<std::string> expected_names = extractProfileIds(json);
    std::set<std::string> expected_set(expected_names.begin(), expected_names.end());
    std::set<std::string> actual_set;

    for (size_t i = 0U; i < count; ++i) {
        actual_set.insert(descriptors[i].canonical_name);
        assert(!std::string(descriptors[i].display_name).empty());
    }
    assert(count == expected_names.size());
    assert(actual_set == expected_set);

    for (size_t i = 0U; i < count; ++i) {
        const std::string marker = std::string("\"") + descriptors[i].canonical_name + "\": {";
        const size_t marker_pos = json.find(marker);
        assert(marker_pos != std::string::npos);
        const size_t next_profile_pos = json.find("\n    \"", marker_pos + marker.size());
        const size_t block_end = next_profile_pos == std::string::npos ? json.size() : next_profile_pos;
        const std::string profile_block = json.substr(marker_pos, block_end - marker_pos);
        assertContains(profile_block, (std::string("\"display_name\": \"") + descriptors[i].display_name + "\"").c_str());
        if (descriptors[i].base_profile == nullptr) {
            assert(profile_block.find("\"base_profile\"") == std::string::npos);
        } else {
            assertContains(profile_block, (std::string("\"base_profile\": \"") + descriptors[i].base_profile + "\"").c_str());
        }
        assert(descriptors[i].connectable == (profile_block.find("\"role\": \"base\"") == std::string::npos));
    }

    const slmp::highlevel::PlcProfileDescriptor& qcpu = descriptors[7];
    assert(!qcpu.connectable);
    assert(std::string(qcpu.base_profile) == "melsec:qnu");
    assert(descriptors[2].connectable);
    assert(std::string(descriptors[2].base_profile) == "melsec:iq-r");
    assert(descriptors[0].base_profile == nullptr);
}

void testCpuOperationState() {
    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        std::vector<uint8_t> request = makeGenericRequest(0x0401U, 0x0002U);
        transport.queueResponse(makeResponse(request, 0x0000U, {0xA2, 0x00}));

        slmp::CpuOperationState state{};
        assert(plc.readCpuOperationState(state) == slmp::Error::Ok);
        assertDirectRequestHeader(transport.lastWrite(), 0x0401U, 0x0002U, slmp::dev::SD(slmp::PlcProfile::IqR, slmp::dev::dec(203)));
        assert(state.status == slmp::CpuOperationStatus::Stop);
        assert(state.raw_status_word == 0x00A2U);
        assert(state.raw_code == 0x02U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        plc.setPlcProfile(slmp::PlcProfile::IqR);

        std::vector<uint8_t> request = makeGenericRequest(0x0401U, 0x0002U);
        transport.queueResponse(makeResponse(request, 0x0000U, {0xF5, 0x00}));

        slmp::CpuOperationState state{};
        assert(plc.readCpuOperationState(state) == slmp::Error::Ok);
        assert(state.status == slmp::CpuOperationStatus::Unknown);
        assert(state.raw_status_word == 0x00F5U);
        assert(state.raw_code == 0x05U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(
            transport,
            slmp::PlcProfile::IqR,
            slmp::TargetAddress{
                0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer));

        transport.queueResponse(makeResponse(
            makeGenericRequest(0x0401U, 0x0002U),
            0x0000U,
            {0x34U, 0x12U}));
        uint16_t error_code = 0U;
        assert(plc.readLatestSelfDiagnosisErrorCode(error_code) ==
               slmp::Error::Ok);
        assert(error_code == 0x1234U);
        assert(transport.writeHistory().size() == 1U);
        assertDirectRequestHeader(
            transport.lastWrite(),
            0x0401U,
            0x0002U,
            slmp::dev::SD(slmp::PlcProfile::IqR, slmp::dev::dec(0)));
        assert(readLe16(transport.lastWrite().data() + 25U) == 1U);
    }
}

void testHighLevelNamedWriteUsesOneRequestOrRejects() {
    MockTransport transport;
    uint8_t tx_buffer[256] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U}, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));

    slmp::highlevel::Snapshot numeric = {
        {"D100:U", slmp::highlevel::Value::u16Value(0x1234U)},
        {"D200:D", slmp::highlevel::Value::u32Value(0x12345678UL)},
    };
    transport.queueResponse(makeResponse(makeGenericRequest(0x1402U, 0x0002U), 0x0000U, {}));
    assert(slmp::highlevel::writeNamed(plc, numeric) == slmp::Error::Ok);
    assert(transport.writeHistory().size() == 1U);

    slmp::highlevel::Snapshot mixed = {
        {"D100:U", slmp::highlevel::Value::u16Value(1U)},
        {"M100:BIT", slmp::highlevel::Value::bitValue(true)},
    };
    assert(slmp::highlevel::writeNamed(plc, mixed) == slmp::Error::InvalidArgument);
    assert(transport.writeHistory().size() == 1U);

    slmp::highlevel::Snapshot bit_in_word = {
        {"D100.3", slmp::highlevel::Value::bitValue(true)},
    };
    assert(slmp::highlevel::writeNamed(plc, bit_in_word) == slmp::Error::InvalidArgument);
    assert(transport.writeHistory().size() == 1U);
}

void testClaudeReviewRegressions() {
    const slmp::TargetAddress target{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    const slmp::DeviceAddress d100 = slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100));
    const slmp::DeviceAddress d101 = slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(101));

    // Repository-owned RD boundary vectors pin both compatibility encodings.
    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        uint16_t values[2] = {};
        const slmp::DeviceAddress rd = slmp::dev::RD(slmp::PlcProfile::IqR, slmp::dev::dec(524286));
        assert(plc.beginReadWords(rd, 2U, values, 2U, 1000U) == slmp::Error::Ok);
        const std::vector<uint8_t> expected = {
            0x54U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0xFFU, 0xFFU, 0x03U, 0x00U,
            0x0EU, 0x00U, 0x10U, 0x00U, 0x01U, 0x04U, 0x02U, 0x00U,
            0xFEU, 0xFFU, 0x07U, 0x00U, 0x2CU, 0x00U, 0x02U, 0x00U,
        };
        assert(std::vector<uint8_t>(tx_buffer, tx_buffer + plc.lastRequestFrameLength()) == expected);
        plc.close();
    }
    for (const uint32_t number : {0UL, 524287UL}) {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        const slmp::PlcProfile profile = slmp::PlcProfile::QnUQj71E71100;
        slmp::SlmpClient plc(transport, profile, target, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        uint16_t value = 0U;
        const slmp::DeviceAddress rd = slmp::dev::RD(profile, slmp::dev::dec(number));
        assert(plc.beginReadWords(rd, 1U, &value, 1U, 1000U) == slmp::Error::Ok);
        assert(plc.lastRequestFrameLength() == 25U);
        assert(tx_buffer[19] == static_cast<uint8_t>(number & 0xFFU));
        assert(tx_buffer[20] == static_cast<uint8_t>((number >> 8U) & 0xFFU));
        assert(tx_buffer[21] == static_cast<uint8_t>((number >> 16U) & 0xFFU));
        assert(tx_buffer[22] == static_cast<uint8_t>(slmp::DeviceCode::RD));
        assert(readLe16(tx_buffer + 23U) == 1U);
        plc.close();
    }

    // Busy rejection must not mutate the active frame or decode destination.
    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        uint16_t original_value = 0U;
        uint16_t rejected_value = 0U;
        assert(plc.beginReadWords(d100, 1U, &original_value, 1U, 1000U) == slmp::Error::Ok);
        const std::vector<uint8_t> original_frame(tx_buffer, tx_buffer + plc.lastRequestFrameLength());
        transport.queueResponse(makeResponse(original_frame, 0x0000U, {0x34U, 0x12U}));
        assert(plc.beginReadWords(d101, 1U, &rejected_value, 1U, 1000U) == slmp::Error::Busy);
        assert(std::vector<uint8_t>(tx_buffer, tx_buffer + original_frame.size()) == original_frame);
        plc.update(1000U);
        assert(plc.isBusy());
        assert(plc.beginRemoteStop(1000U) == slmp::Error::Busy);
        assert(std::vector<uint8_t>(tx_buffer, tx_buffer + original_frame.size()) == original_frame);
        driveAsyncUntilIdle(plc, 1000U);
        assert(original_value == 0x1234U);
        assert(rejected_value == 0U);
        assert(transport.writeHistory().size() == 1U);
        assert(transport.writeHistory()[0] == original_frame);
    }

    // close/reconnect discards a partially transmitted operation; no tail bytes reach the new connection.
    {
        MockTransport transport;
        transport.setMaxWriteSize(5U);
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        uint16_t abandoned = 0U;
        assert(plc.beginReadWords(d100, 1U, &abandoned, 1U, 1000U) == slmp::Error::Ok);
        plc.update(1000U);
        assert(plc.isBusy());
        assert(transport.writeHistory().size() == 1U);
        assert(transport.writeHistory()[0].size() == 5U);
        plc.close();
        assert(!plc.isBusy());
        assert(plc.lastError() == slmp::Error::Closed);
        transport.setMaxWriteSize(static_cast<size_t>(-1));
        assert(plc.connect("127.0.0.1", 1025U));
        uint16_t current = 0U;
        assert(plc.beginReadWords(d101, 1U, &current, 1U, 1001U) == slmp::Error::Ok);
        const std::vector<uint8_t> new_frame(tx_buffer, tx_buffer + plc.lastRequestFrameLength());
        transport.queueResponse(makeResponse(new_frame, 0x0000U, {0x78U, 0x56U}));
        driveAsyncUntilIdle(plc, 1001U);
        assert(current == 0x5678U);
        assert(transport.writeHistory().size() == 2U);
        assert(transport.writeHistory()[1] == new_frame);
        assert(new_frame[0] == 0x54U && new_frame[1] == 0x00U);
    }

    // Remote RESET is send-only and must invalidate the transport before another 3E/4E request.
    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.remoteReset() == slmp::Error::Ok);
        assert(!plc.connected());
        assert(plc.beginClearError(1000U) == slmp::Error::NotConnected);
        assert(transport.writeHistory().size() == 1U);
    }

    // Float APIs apply the same profile-bound address guard as DWord APIs.
    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        const slmp::DeviceAddress wrong = slmp::dev::D(slmp::PlcProfile::IqF, slmp::dev::dec(100));
        float value = 1.0F;
        assert(plc.beginReadFloat32s(wrong, 1U, &value, 1U, 1000U) == slmp::Error::InvalidArgument);
        assert(plc.beginWriteFloat32s(wrong, &value, 1U, 1000U) == slmp::Error::InvalidArgument);
        assert(transport.writeHistory().empty());
    }

    // Extended random writes reject duplicates/overlap but keep distinct routes independent.
    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        const slmp::ExtDeviceSpec words[] = {
            slmp::ExtDeviceSpec::moduleBuf(1U, false, 100U),
            slmp::ExtDeviceSpec::moduleBuf(1U, false, 100U),
        };
        const uint16_t word_values[] = {1U, 2U};
        assert(plc.beginWriteRandomWordsExt(words, word_values, 2U, nullptr, nullptr, 0U, 1000U) == slmp::Error::InvalidArgument);
        const slmp::ExtDeviceSpec overlap_word[] = {slmp::ExtDeviceSpec::moduleBuf(1U, false, 101U)};
        const slmp::ExtDeviceSpec overlap_dword[] = {slmp::ExtDeviceSpec::moduleBuf(1U, false, 100U)};
        const uint32_t dword_value[] = {3U};
        assert(plc.beginWriteRandomWordsExt(overlap_word, word_values, 1U, overlap_dword, dword_value, 1U, 1000U) == slmp::Error::InvalidArgument);
        const slmp::ExtDeviceSpec duplicate_bits[] = {
            slmp::ExtDeviceSpec::linkDirect(1U, slmp::DeviceCode::B, 10U),
            slmp::ExtDeviceSpec::linkDirect(1U, slmp::DeviceCode::B, 10U),
        };
        const bool bit_values[] = {true, false};
        assert(plc.beginWriteRandomBitsExt(duplicate_bits, bit_values, 2U, 1000U) == slmp::Error::InvalidArgument);
        assert(transport.writeHistory().empty());

        const slmp::ExtDeviceSpec distinct_routes[] = {
            slmp::ExtDeviceSpec::moduleBuf(1U, false, 100U),
            slmp::ExtDeviceSpec::moduleBuf(2U, false, 100U),
        };
        assert(plc.beginWriteRandomWordsExt(distinct_routes, word_values, 2U, nullptr, nullptr, 0U, 1000U) == slmp::Error::Ok);
        const std::vector<uint8_t> request(tx_buffer, tx_buffer + plc.lastRequestFrameLength());
        transport.queueResponse(makeResponse(request, 0x0000U, {}));
        driveAsyncUntilIdle(plc, 1000U);
        assert(transport.writeHistory().size() == 1U);
    }

    // Every Extended random entry checks the fixed count prefix before touching the caller buffer.
    {
        MockTransport transport;
        uint8_t tx_buffer[1] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        const slmp::ExtDeviceSpec device = slmp::ExtDeviceSpec::moduleBuf(1U, false, 100U);
        const slmp::ExtDeviceSpec bit_device = slmp::ExtDeviceSpec::linkDirect(1U, slmp::DeviceCode::B, 100U);
        uint16_t word = 0U;
        const bool bit = true;
        assert(plc.beginReadRandomExt(&device, 1U, &word, 1U, nullptr, 0U, nullptr, 0U, 1000U) == slmp::Error::BufferTooSmall);
        assert(plc.beginWriteRandomWordsExt(&device, &word, 1U, nullptr, nullptr, 0U, 1000U) == slmp::Error::BufferTooSmall);
        assert(plc.beginWriteRandomBitsExt(&bit_device, &bit, 1U, 1000U) == slmp::Error::BufferTooSmall);
        assert(plc.beginRegisterMonitorDevicesExt(&device, 1U, nullptr, 0U, 1000U) == slmp::Error::BufferTooSmall);
        assert(tx_buffer[0] == 0U);
    }

    // Busy always wins over a block-disabled profile and does not replace the active operation error state.
    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::LCpu, target, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        const slmp::DeviceAddress d = slmp::dev::D(slmp::PlcProfile::LCpu, slmp::dev::dec(100));
        uint16_t value = 0U;
        assert(plc.beginReadWords(d, 1U, &value, 1U, 1000U) == slmp::Error::Ok);
        const slmp::Error active_error = plc.lastError();
        const slmp::DeviceBlockRead read_block[] = {slmp::dev::blockRead(d, 1U)};
        const uint16_t write_value[] = {0x1234U};
        const slmp::DeviceBlockWrite write_block[] = {slmp::dev::blockWrite(d, write_value, 1U)};
        assert(plc.beginReadBlock(read_block, 1U, nullptr, 0U, &value, 1U, nullptr, 0U, 1000U) == slmp::Error::Busy);
        assert(plc.lastError() == active_error);
        assert(plc.beginWriteBlock(write_block, 1U, nullptr, 0U, 1000U) == slmp::Error::Busy);
        assert(plc.lastError() == active_error);
        plc.close();
    }

    // A hand-built inconsistent read plan must not synthesize a zero for a missing device.
    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target, tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        slmp::highlevel::AddressSpec spec{};
        assert(slmp::highlevel::parseAddressSpec("D100:U", slmp::PlcProfile::IqR, spec) == slmp::Error::Ok);
        slmp::highlevel::ReadPlan plan{};
        plan.profile = slmp::PlcProfile::IqR;
        plan.entries.push_back(slmp::highlevel::ReadPlanEntry{"D100:U", spec, slmp::highlevel::BatchKind::Word});
        plan.word_devices.push_back(d101);
        slmp::highlevel::Snapshot snapshot;
        assert(slmp::highlevel::readNamed(plc, plan, snapshot) == slmp::Error::InvalidArgument);
        assert(snapshot.empty());
        assert(transport.writeHistory().empty());

        plan.word_devices.clear();
        plan.word_devices.push_back(d100);
        plan.entries[0].spec = spec;
        plan.entries[0].kind = static_cast<slmp::highlevel::BatchKind>(0x7FU);
        assert(slmp::highlevel::readNamed(plc, plan, snapshot) ==
               slmp::Error::InvalidArgument);
        plan.entries[0].kind = slmp::highlevel::BatchKind::BitInWord;
        plan.entries[0].spec.type = slmp::highlevel::ValueType::Bit;
        plan.entries[0].spec.bit_index = 16;
        assert(slmp::highlevel::readNamed(plc, plan, snapshot) ==
               slmp::Error::InvalidArgument);
        assert(transport.writeHistory().empty());
    }
}

void testStrictDeviceAndFixedResponseValidation() {
    const slmp::TargetAddress target{
        0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};

    for (const slmp::PlcProfile profile : {slmp::PlcProfile::QnU, slmp::PlcProfile::IqR}) {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport, profile, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        uint16_t value = 0U;
        const slmp::DeviceAddress invalid_device{
            profile, static_cast<slmp::DeviceCode>(0x01A8U), 0U};
        assert(plc.beginReadWords(
                   invalid_device, 1U, &value, 1U, 1000U) ==
               slmp::Error::UnsupportedDevice);
        assert(transport.writeHistory().empty());
    }

    const auto run_direct_bit_response = [&](const std::vector<uint8_t>& payload,
                                             uint16_t points,
                                             slmp::Error expected_error) {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        bool values[2] = {false, false};
        assert(plc.beginReadBits(
                   slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(0)),
                   points, values, 2U, 1000U) == slmp::Error::Ok);
        plc.update(1000U);
        transport.queueResponse(makeResponse(transport.lastWrite(), 0x0000U, payload));
        driveAsyncUntilIdle(plc, 1000U);
        assert(plc.lastError() == expected_error);
        if (expected_error == slmp::Error::Ok) {
            assert(values[0]);
            assert(!values[1]);
        }
    };

    run_direct_bit_response({0x10U, 0x10U}, 1U, slmp::Error::ProtocolError);
    run_direct_bit_response({0x20U}, 1U, slmp::Error::ProtocolError);
    run_direct_bit_response({0x12U}, 2U, slmp::Error::ProtocolError);
    run_direct_bit_response({0x10U}, 2U, slmp::Error::Ok);

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        bool value = false;
        assert(plc.beginReadBitsExtended(
                   slmp::ExtendedDeviceSpec::linkDirect(
                       1U, slmp::DeviceCode::X, 0U),
                   1U, &value, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.update(1000U);
        transport.queueResponse(makeResponse(
            transport.lastWrite(), 0x0000U, {0x10U, 0x10U}));
        driveAsyncUntilIdle(plc, 1000U);
        assert(plc.lastError() == slmp::Error::ProtocolError);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        slmp::TypeNameInfo info = {};
        assert(plc.beginReadTypeName(info, 1000U) == slmp::Error::Ok);
        plc.update(1000U);
        transport.queueResponse(makeResponse(
            transport.lastWrite(), 0x0000U,
            std::vector<uint8_t>(15U, static_cast<uint8_t>('A'))));
        driveAsyncUntilIdle(plc, 1000U);
        assert(plc.lastError() == slmp::Error::ProtocolError);
        assert(!plc.connected());
    }
}

void testIpv4OnlyEndpointContract() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    const slmp::TargetAddress target{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    slmp::SlmpClient plc(
        transport,
        slmp::PlcProfile::IqR,
        target,
        tx_buffer,
        sizeof(tx_buffer),
        rx_buffer,
        sizeof(rx_buffer)
    );

    for (const char* host : {"::1", "[::1]", "::ffff:127.0.0.1"}) {
        assert(!plc.connect(host, 1025U));
        assert(plc.lastError() == slmp::Error::InvalidArgument);
        assert(transport.connectCalls() == 0U);
        assert(transport.closeCalls() == 0U);
    }

    uint16_t value = 0U;
    assert(plc.beginReadWords(
               slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100)),
               1U,
               &value,
               1U,
               1000U) == slmp::Error::Ok);
    assert(plc.isBusy());
    assert(!plc.connect("::1", 1025U));
    assert(plc.lastError() == slmp::Error::Busy);
    assert(plc.isBusy());
    assert(transport.closeCalls() == 0U);
    plc.close();

    assert(plc.connect("plc.local", 1025U));
    assert(transport.connectCalls() == 1U);
}

void testCompleteFrameCapacityPreflightBoundaries() {
    const slmp::TargetAddress target{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    const slmp::DeviceAddress device =
        slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100));

    {
        MockTransport transport;
        uint8_t tx_buffer[27] = {};
        uint8_t rx_buffer[24] = {};
        uint16_t value = 0U;
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target,
                             tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.beginReadWords(device, 1U, &value, 1U, 100U) == slmp::Error::Ok);
        assert(plc.lastRequestFrameLength() == sizeof(tx_buffer));
        plc.update(100U);
        transport.queueResponse(makeResponse(transport.lastWrite(), 0x0000U, {0x34U, 0x12U}));
        driveAsyncUntilIdle(plc, 100U);
        assert(value == 0x1234U);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[26];
        uint8_t rx_buffer[24] = {};
        memset(tx_buffer, 0xA5, sizeof(tx_buffer));
        uint8_t before[sizeof(tx_buffer)] = {};
        memcpy(before, tx_buffer, sizeof(before));
        uint16_t value = 0xBEEFU;
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target,
                             tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.beginReadWords(device, 1U, &value, 1U, 100U) == slmp::Error::BufferTooSmall);
        assert(!plc.isBusy());
        assert(value == 0xBEEFU);
        assert(plc.lastRequestFrameLength() == 0U);
        assert(memcmp(tx_buffer, before, sizeof(before)) == 0);
        assert(transport.writeHistory().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[27];
        uint8_t rx_buffer[23] = {};
        memset(tx_buffer, 0x5A, sizeof(tx_buffer));
        uint8_t before[sizeof(tx_buffer)] = {};
        memcpy(before, tx_buffer, sizeof(before));
        const uint16_t value = 0x1234U;
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target,
                             tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.beginWriteWords(device, &value, 1U, 100U) == slmp::Error::BufferTooSmall);
        assert(!plc.isBusy());
        assert(plc.lastRequestFrameLength() == 0U);
        assert(memcmp(tx_buffer, before, sizeof(before)) == 0);
        assert(transport.writeHistory().empty());
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[27] = {};
        std::vector<uint8_t> rx_buffer(1935U, 0U);
        std::vector<uint16_t> values(960U, 0U);
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target,
                             tx_buffer, sizeof(tx_buffer), rx_buffer.data(), rx_buffer.size());
        assert(plc.beginReadWords(device, 960U, values.data(), values.size(), 100U) == slmp::Error::Ok);
        plc.update(100U);
        std::vector<uint8_t> response_data(1920U, 0U);
        response_data[1918U] = 0xCDU;
        response_data[1919U] = 0xABU;
        transport.queueResponse(makeResponse(transport.lastWrite(), 0x0000U, response_data));
        driveAsyncUntilIdle(plc, 100U);
        assert(values[959U] == 0xABCDU);

        const std::vector<uint8_t> tx_before(tx_buffer, tx_buffer + sizeof(tx_buffer));
        assert(plc.beginReadWords(device, 961U, values.data(), values.size(), 200U) == slmp::Error::InvalidArgument);
        assert(!plc.isBusy());
        assert(std::vector<uint8_t>(tx_buffer, tx_buffer + sizeof(tx_buffer)) == tx_before);
        assert(transport.writeHistory().size() == 1U);
    }

    {
        static const uint16_t label_chars[] = {'A'};
        const slmp::LabelName label{label_chars, 1U};
        slmp::LabelRandomReadResult result{};
        size_t result_count = 77U;
        MockTransport transport;
        uint8_t tx_buffer[27] = {};
        uint8_t rx_buffer[24] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target,
                             tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.beginReadRandomLabels(
                   &label, 1U, &result, 1U, &result_count, 8U, nullptr, 0U, 100U) == slmp::Error::Ok);
        assert(result_count == 0U);
        plc.close();

        MockTransport small_transport;
        uint8_t small_tx[27];
        uint8_t small_rx[23] = {};
        memset(small_tx, 0xC3, sizeof(small_tx));
        uint8_t before[sizeof(small_tx)] = {};
        memcpy(before, small_tx, sizeof(before));
        result_count = 77U;
        slmp::SlmpClient small(small_transport, slmp::PlcProfile::IqR, target,
                               small_tx, sizeof(small_tx), small_rx, sizeof(small_rx));
        assert(small.beginReadRandomLabels(
                   &label, 1U, &result, 1U, &result_count, 8U, nullptr, 0U, 100U) ==
               slmp::Error::BufferTooSmall);
        assert(result_count == 77U);
        assert(memcmp(small_tx, before, sizeof(before)) == 0);
        assert(small_transport.writeHistory().empty());
    }
}

void testAsyncPreflightHasSingleCommitBoundary() {
    const slmp::TargetAddress target{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    const slmp::DeviceAddress d100 =
        slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100));
    const slmp::DeviceAddress d101 =
        slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(101));
    const uint16_t value = 0x1234U;

    // Admission is queried once. After it succeeds, payload/header publication is
    // one commit path and cannot fail because a second connected() query changed.
    {
        MockTransport transport;
        transport.setConnectedTrueCallLimit(1U);
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target,
                             tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.beginWriteWords(d100, &value, 1U, 100U) == slmp::Error::Ok);
        assert(transport.connectedCalls() == 1U);
        assert(plc.lastRequestFrameLength() > 0U);
        plc.close();
    }

    // A genuine preflight failure still occurs before any byte of the previously
    // published diagnostic request is overwritten.
    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(transport, slmp::PlcProfile::IqR, target,
                             tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.beginWriteWords(d100, &value, 1U, 100U) == slmp::Error::Ok);
        const std::vector<uint8_t> previous(
            plc.lastRequestFrame(), plc.lastRequestFrame() + plc.lastRequestFrameLength());
        plc.close();
        assert(plc.connect("mock", 1U));
        transport.setConnectedTrueCallLimit(transport.connectedCalls());
        assert(plc.beginWriteWords(d101, &value, 1U, 101U) == slmp::Error::NotConnected);
        assert(plc.lastRequestFrameLength() == previous.size());
        assert(std::vector<uint8_t>(plc.lastRequestFrame(),
                                    plc.lastRequestFrame() + plc.lastRequestFrameLength()) == previous);
        assert(transport.writeHistory().empty());
    }
}

void testCooperativeSynchronousWaitContract() {
    const slmp::TargetAddress target{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    const slmp::DeviceAddress device =
        slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100));

    const std::string implementation = readTextFile("src/slmp_minimal.cpp");
    assert(countOccurrences(implementation, "while (isBusy())") == 1U);
    assert(countOccurrences(implementation, "transport_.cooperativeWait(") == 1U);
    assert(implementation.find("update(getTimeMs())") == std::string::npos);

    {
        MockTransport transport;
        const size_t writes_before = transport.writeCalls();
        const size_t reads_before = transport.readCalls();
        const bool connected_before = transport.connected();
        transport.cooperativeWait(7U);
        assert(transport.cooperativeWaitCalls() == 1U);
        assert(transport.cooperativeWaitBounds().size() == 1U);
        assert(transport.cooperativeWaitBounds()[0] == 7U);
        assert(transport.writeCalls() == writes_before);
        assert(transport.readCalls() == reads_before);
        assert(transport.connected() == connected_before);
    }

    {
        MockTransport transport;
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        transport.queueResponse(
            makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0x34U, 0x12U}));
        uint16_t value = 0U;
        assert(plc.readWords(device, 1U, &value, 1U) == slmp::Error::Ok);
        assert(value == 0x1234U);
        assert(transport.cooperativeWaitCalls() == 0U);
    }

    {
        MockTransport transport;
        transport.setStalledWriteCalls(3U);
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        assert(plc.setTimeoutMs(3000U) == slmp::Error::Ok);
        transport.queueResponse(
            makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0x78U, 0x56U}));
        uint16_t value = 0U;
        assert(plc.readWords(device, 1U, &value, 1U) == slmp::Error::Ok);
        assert(value == 0x5678U);
        assert(transport.cooperativeWaitCalls() == 3U);
        assert(transport.cooperativeWaitBounds().size() == 3U);
        assert(transport.cooperativeWaitBounds()[0] == 0U);
        assert(transport.cooperativeWaitBounds()[1] == 1U);
        assert(transport.cooperativeWaitBounds()[2] == 1U);
    }

    {
        MockTransport transport;
        transport.setMaxWriteSize(1U);
        transport.setMaxReadSize(1U);
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        transport.queueResponse(
            makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0xBCU, 0x9AU}));
        uint16_t value = 0U;
        assert(plc.readWords(device, 1U, &value, 1U) == slmp::Error::Ok);
        assert(value == 0x9ABCU);
        assert(transport.cooperativeWaitCalls() == 0U);
    }

    {
        MockTransport transport;
        transport.setStalledWriteCalls(2U);
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        transport.queueResponse(
            makeResponse(makeGenericRequest(0x1401U, 0x0002U), 0x0000U, {}));
        const uint16_t value = 0x2468U;
        assert(plc.writeWords(device, &value, 1U) == slmp::Error::Ok);
        assert(transport.cooperativeWaitCalls() == 2U);
    }

    {
        MockTransport transport;
        transport.setStalledWriteCalls(1U);
        size_t observed_write_calls = 0U;
        transport.setWriteHook([&transport, &observed_write_calls]() {
            ++observed_write_calls;
            if (observed_write_calls == 2U) {
                transport.setStalledReadCalls(1U);
            }
        });
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        transport.queueResponse(
            makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0xEFU, 0xBEU}));
        uint16_t value = 0U;
        assert(plc.readWords(device, 1U, &value, 1U) == slmp::Error::Ok);
        assert(value == 0xBEEFU);
        assert(transport.cooperativeWaitBounds().size() == 2U);
        assert(transport.cooperativeWaitBounds()[0] == 0U);
        assert(transport.cooperativeWaitBounds()[1] == 0U);
    }

    {
        MockTransport transport;
        transport.setStalledWriteCalls(100U);
        transport.setSleepForWaitBound();
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        assert(plc.setTimeoutMs(2U) == slmp::Error::Ok);
        uint16_t value = 0U;
        assert(plc.readWords(device, 1U, &value, 1U) == slmp::Error::Timeout);
        assert(transport.cooperativeWaitCalls() >= 1U);
        assert(transport.cooperativeWaitBounds().front() == 0U);
        for (size_t index = 1U; index < transport.cooperativeWaitBounds().size(); ++index) {
            assert(transport.cooperativeWaitBounds()[index] <= 1U);
        }
    }

    {
        MockTransport transport;
        transport.setFailWriteOnCall(1U);
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        uint16_t value = 0U;
        assert(plc.readWords(device, 1U, &value, 1U) == slmp::Error::TransportError);
        assert(transport.cooperativeWaitCalls() == 0U);
    }

    {
        MockTransport transport;
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        std::vector<uint8_t> malformed =
            makeResponse(makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0x34U, 0x12U});
        malformed[0] = 0x00U;
        transport.queueResponse(malformed);
        uint16_t value = 0U;
        assert(plc.readWords(device, 1U, &value, 1U) == slmp::Error::ProtocolError);
        assert(transport.cooperativeWaitCalls() == 0U);
    }

    {
        MockTransport transport;
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        std::vector<uint8_t> malformed =
            makeResponse(makeGenericRequest(0x1401U, 0x0002U), 0x0000U, {});
        malformed[0] = 0x00U;
        transport.queueResponse(malformed);
        const uint16_t value = 0x1357U;
        assert(plc.writeWords(device, &value, 1U) == slmp::Error::OutcomeUnknown);
        assert(plc.lastOutcomeUnknownReason() == slmp::Error::ProtocolError);
        assert(transport.cooperativeWaitCalls() == 0U);
    }

    {
        MockTransport transport;
        transport.setStalledWriteCalls(1U);
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        uint16_t value = 0U;
        assert(plc.beginReadWords(device, 1U, &value, 1U, 100U) == slmp::Error::Ok);
        plc.update(100U);
        plc.update(100U);
        assert(plc.isBusy());
        assert(transport.cooperativeWaitCalls() == 0U);
        plc.close();
    }

    {
        MockTransport transport;
        uint8_t tx[128] = {};
        uint8_t rx[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target, tx, sizeof(tx), rx, sizeof(rx));
        assert(plc.setTimeoutMs(3U) == slmp::Error::Ok);
        uint16_t value = 0U;
        const uint32_t first_write_ms = UINT32_MAX - 2U;
        assert(plc.beginReadWords(device, 1U, &value, 1U, 1U) == slmp::Error::Ok);
        plc.update(first_write_ms);
        assert(plc.isBusy());
        plc.update(UINT32_MAX);
        assert(plc.isBusy());
        plc.update(0U);
        assert(!plc.isBusy());
        assert(plc.lastError() == slmp::Error::Timeout);
        assert(transport.cooperativeWaitCalls() == 0U);
    }
}

void testBusyAdmissionAndInstanceIndependence() {
    const slmp::TargetAddress target{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    const slmp::DeviceAddress device =
        slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(100));
    MockTransport first_transport;
    MockTransport second_transport;
    uint8_t first_tx[128] = {};
    uint8_t first_rx[128] = {};
    uint8_t second_tx[128] = {};
    uint8_t second_rx[128] = {};
    slmp::SlmpClient first(first_transport, slmp::PlcProfile::IqR, target,
                           first_tx, sizeof(first_tx), first_rx, sizeof(first_rx));
    slmp::SlmpClient second(second_transport, slmp::PlcProfile::IqR, target,
                            second_tx, sizeof(second_tx), second_rx, sizeof(second_rx));
    uint16_t first_value = 0U;
    uint16_t second_value = 0U;
    assert(first.beginReadWords(device, 1U, &first_value, 1U, 100U) == slmp::Error::Ok);
    assert(second.beginReadWords(device, 1U, &second_value, 1U, 100U) == slmp::Error::Ok);

    const std::vector<uint8_t> first_frame(first.lastRequestFrame(),
                                           first.lastRequestFrame() + first.lastRequestFrameLength());
    slmp::TypeNameInfo type_name{};
    type_name.model[0] = 'X';
    assert(first.beginReadTypeName(type_name, 101U) == slmp::Error::Busy);
    assert(type_name.model[0] == 'X');
    assert(std::vector<uint8_t>(first.lastRequestFrame(),
                                first.lastRequestFrame() + first.lastRequestFrameLength()) == first_frame);
    slmp::highlevel::Snapshot snapshot;
    snapshot.push_back({"sentinel", slmp::highlevel::Value::u16Value(7U)});
    assert(slmp::highlevel::readNamed(first, std::vector<std::string>{"invalid"}, snapshot) ==
           slmp::Error::Busy);
    assert(snapshot.size() == 1U && snapshot[0].address == "sentinel" && snapshot[0].value.u16 == 7U);
    assert(!first.connect("::1", 1025U));
    assert(first.lastError() == slmp::Error::Busy);
    assert(first_transport.connectCalls() == 0U);

    first.update(100U);
    second.update(100U);
    assert(first_transport.writeHistory().size() == 1U);
    assert(second_transport.writeHistory().size() == 1U);
    first_transport.queueResponse(makeResponse(first_transport.lastWrite(), 0x0000U, {0x11U, 0x11U}));
    second_transport.queueResponse(makeResponse(second_transport.lastWrite(), 0x0000U, {0x22U, 0x22U}));
    driveAsyncUntilIdle(first, 100U);
    driveAsyncUntilIdle(second, 100U);
    assert(first_value == 0x1111U);
    assert(second_value == 0x2222U);
}

void testLongTimerStateProjectionDoesNotOverwriteResponse() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(
        transport,
        slmp::PlcProfile::IqR,
        slmp::TargetAddress{0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
        tx_buffer,
        sizeof(tx_buffer),
        rx_buffer,
        sizeof(rx_buffer));
    bool states[2] = {true, true};
    transport.queueResponse(makeResponse(
        makeGenericRequestWithSerial(0U, 0x0401U, 0x0002U),
        0x0000U,
        {0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
         0x02U, 0x00U, 0x00U, 0x00U, 0x01U, 0x00U, 0x00U, 0x00U}));
    assert(plc.readLtcStates(10, 2, states, 2U) == slmp::Error::Ok);
    assert(!states[0]);
    assert(states[1]);

    transport.queueResponse(makeResponse(
        makeGenericRequestWithSerial(1U, 0x0401U, 0x0002U),
        0x0000U,
        {0x03U, 0x00U, 0x00U, 0x00U, 0x02U, 0x00U, 0x00U, 0x00U,
         0x04U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U}));
    assert(plc.readLtsStates(10, 2, states, 2U) == slmp::Error::Ok);
    assert(states[0]);
    assert(!states[1]);
}

void testCanonicalDeviceUnitContract() {
    const slmp::DeviceCode bit_codes[] = {
        slmp::DeviceCode::SM, slmp::DeviceCode::X, slmp::DeviceCode::Y,
        slmp::DeviceCode::M, slmp::DeviceCode::L, slmp::DeviceCode::F,
        slmp::DeviceCode::V, slmp::DeviceCode::B, slmp::DeviceCode::S,
        slmp::DeviceCode::TS, slmp::DeviceCode::TC, slmp::DeviceCode::LTS,
        slmp::DeviceCode::LTC, slmp::DeviceCode::STS, slmp::DeviceCode::STC,
        slmp::DeviceCode::LSTS, slmp::DeviceCode::LSTC, slmp::DeviceCode::CS,
        slmp::DeviceCode::CC, slmp::DeviceCode::LCS, slmp::DeviceCode::LCC,
        slmp::DeviceCode::SB, slmp::DeviceCode::DX, slmp::DeviceCode::DY,
    };
    const slmp::DeviceCode word_codes[] = {
        slmp::DeviceCode::SD, slmp::DeviceCode::D, slmp::DeviceCode::W,
        slmp::DeviceCode::TN, slmp::DeviceCode::LTN, slmp::DeviceCode::STN,
        slmp::DeviceCode::LSTN, slmp::DeviceCode::CN, slmp::DeviceCode::LCN,
        slmp::DeviceCode::SW, slmp::DeviceCode::Z, slmp::DeviceCode::LZ,
        slmp::DeviceCode::R, slmp::DeviceCode::ZR, slmp::DeviceCode::RD,
        slmp::DeviceCode::G, slmp::DeviceCode::HG,
    };
    for (const slmp::DeviceCode code : bit_codes) {
        assert(slmp::isBitDeviceCode(code));
        assert(!slmp::isWordDeviceCode(code));
    }
    for (const slmp::DeviceCode code : word_codes) {
        assert(!slmp::isBitDeviceCode(code));
        assert(slmp::isWordDeviceCode(code));
    }
    const slmp::DeviceCode undefined = static_cast<slmp::DeviceCode>(0xFFFFU);
    assert(!slmp::isBitDeviceCode(undefined));
    assert(!slmp::isWordDeviceCode(undefined));

    const slmp::TargetAddress target{
        0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    MockTransport transport;
    uint8_t tx_buffer[512] = {};
    uint8_t rx_buffer[128] = {};
    slmp::SlmpClient plc(
        transport, slmp::PlcProfile::IqR, target,
        tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
    bool bit = false;
    const bool bit_value = true;

    for (const slmp::DeviceCode code : word_codes) {
        const slmp::DeviceAddress device{slmp::PlcProfile::IqR, code, 0U};
        assert(plc.beginReadBits(device, 1U, &bit, 1U, 1000U) ==
               slmp::Error::UnsupportedDevice);
        assert(plc.beginWriteBits(device, &bit_value, 1U, 1000U) ==
               slmp::Error::UnsupportedDevice);
        assert(plc.beginWriteRandomBits(&device, &bit_value, 1U, 1000U) ==
               slmp::Error::UnsupportedDevice);
        assert(plc.lastRequestFrameLength() == 0U);
    }

    const slmp::ExtendedDeviceSpec link_word[] = {
        slmp::ExtendedDeviceSpec::linkDirect(1U, slmp::DeviceCode::W, 0U),
    };
    const slmp::ExtendedDeviceSpec module_word[] = {
        slmp::ExtendedDeviceSpec::moduleBuf(0x03E0U, false, 0U),
    };
    assert(plc.beginReadBitsExtended(
               link_word[0], 1U, &bit, 0U, 1000U) ==
           slmp::Error::InvalidArgument);
    assert(plc.beginReadBitsExtended(
               link_word[0], 1U, &bit, 1U, 1000U) ==
           slmp::Error::InvalidArgument);
    assert(plc.beginWriteBitsExtended(
               slmp::ExtendedDeviceSpec::linkDirect(
                   1U, slmp::DeviceCode::SW, 0U),
               &bit_value, 1U, 1000U) ==
           slmp::Error::InvalidArgument);
    assert(plc.beginWriteRandomBitsExtended(link_word, &bit_value, 1U, 1000U) ==
           slmp::Error::UnsupportedDevice);
    assert(plc.beginWriteRandomBitsExtended(module_word, &bit_value, 1U, 1000U) ==
           slmp::Error::UnsupportedDevice);

    uint16_t block_value = 1U;
    uint16_t block_output = 0U;
    const slmp::DeviceBlockRead bit_in_word_list[] = {
        slmp::dev::blockRead(
            slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(0)), 1U),
    };
    const slmp::DeviceBlockRead word_in_bit_list[] = {
        slmp::dev::blockRead(
            slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(0)), 1U),
    };
    assert(plc.beginReadBlock(
               nullptr, 0U, bit_in_word_list, 1U,
               nullptr, 0U, &block_output, 1U, 1000U) ==
           slmp::Error::UnsupportedDevice);
    assert(plc.beginReadBlock(
               word_in_bit_list, 1U, nullptr, 0U,
               &block_output, 1U, nullptr, 0U, 1000U) ==
           slmp::Error::UnsupportedDevice);
    const slmp::DeviceBlockWrite bit_write_word[] = {
        slmp::dev::blockWrite(
            slmp::dev::D(slmp::PlcProfile::IqR, slmp::dev::dec(0)),
            &block_value, 1U),
    };
    const slmp::DeviceBlockWrite word_write_bit[] = {
        slmp::dev::blockWrite(
            slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(0)),
            &block_value, 1U),
    };
    assert(plc.beginWriteBlock(
               nullptr, 0U, bit_write_word, 1U, 1000U) ==
           slmp::Error::UnsupportedDevice);
    assert(plc.beginWriteBlock(
               word_write_bit, 1U, nullptr, 0U, 1000U) ==
           slmp::Error::UnsupportedDevice);

    slmp::highlevel::Value typed{};
    assert(slmp::highlevel::readTyped(plc, "D100:BIT", typed) ==
           slmp::Error::InvalidArgument);
    assert(slmp::highlevel::readTyped(plc, "M100:U", typed) ==
           slmp::Error::InvalidArgument);
    assert(slmp::highlevel::writeTyped(
               plc, "D100:BIT", slmp::highlevel::Value::bitValue(true)) ==
           slmp::Error::InvalidArgument);
    assert(slmp::highlevel::writeTyped(
               plc, "M100:U", slmp::highlevel::Value::u16Value(1U)) ==
           slmp::Error::InvalidArgument);
    slmp::highlevel::ReadPlan plan;
    assert(slmp::highlevel::compileReadPlan(
               {"D100:BIT"}, slmp::PlcProfile::IqR, plan) ==
           slmp::Error::InvalidArgument);
    assert(slmp::highlevel::compileReadPlan(
               {"M100:U"}, slmp::PlcProfile::IqR, plan) ==
           slmp::Error::InvalidArgument);
    assert(transport.writeHistory().empty());

    uint16_t packed_bits = 0U;
    assert(plc.beginReadWords(
               slmp::dev::M(slmp::PlcProfile::IqR, slmp::dev::dec(0)),
               1U, &packed_bits, 1U, 1000U) == slmp::Error::Ok);
    assert(readLe16(plc.lastRequestFrame() + 17U) == 0x0002U);
    plc.close();
}

void testManualCompatibilityAddressWidthContract() {
    const slmp::TargetAddress target{
        0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};
    const uint32_t overflow = 0x01000000UL;

    {
        MockTransport transport;
        uint8_t tx_buffer[256] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.setManualProfile(
                   slmp::PlcProfile::IqR, slmp::FrameType::Frame4E,
                   slmp::CompatibilityMode::Legacy) == slmp::Error::Ok);
        const slmp::DeviceAddress device{
            slmp::PlcProfile::IqR, slmp::DeviceCode::D, overflow};
        uint16_t value = 0U;
        assert(plc.beginReadWords(device, 1U, &value, 0U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadWords(device, 1U, &value, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadRandom(
                   &device, 1U, &value, 0U,
                   nullptr, 0U, nullptr, 0U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadRandom(
                   &device, 1U, &value, 1U,
                   nullptr, 0U, nullptr, 0U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginRegisterMonitorDevices(
                   &device, 1U, nullptr, 0U, 1000U) ==
               slmp::Error::InvalidArgument);
        const slmp::DeviceBlockRead block[] = {{device, 1U}};
        assert(plc.beginReadBlock(
                   block, 1U, nullptr, 0U,
                   &value, 1U, nullptr, 0U, 1000U) ==
               slmp::Error::InvalidArgument);
        const slmp::ExtendedDeviceSpec overflow_module =
            slmp::ExtendedDeviceSpec::moduleBuf(0x0001U, false, overflow);
        assert(plc.beginReadWordsExtended(
                   overflow_module, 1U,
                   &value, 0U, 1000U) == slmp::Error::InvalidArgument);
        assert(plc.beginReadWordsExtended(
                   overflow_module, 1U,
                   &value, 1U, 1000U) == slmp::Error::InvalidArgument);
        assert(plc.beginWriteWordsExtended(
                   overflow_module, &value, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        const slmp::ExtDeviceSpec module[] = {
            slmp::ExtDeviceSpec::moduleBuf(0x0001U, false, overflow),
        };
        assert(plc.beginReadRandomExt(
                   module, 1U, &value, 0U,
                   nullptr, 0U, nullptr, 0U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadRandomExt(
                   module, 1U, &value, 1U,
                   nullptr, 0U, nullptr, 0U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginRegisterMonitorDevicesExt(
                   module, 1U, nullptr, 0U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.lastRequestFrameLength() == 0U);
        assert(transport.writeHistory().empty());

        const slmp::DeviceAddress valid{
            slmp::PlcProfile::IqR, slmp::DeviceCode::D, 0U};
        assert(plc.beginReadWords(valid, 1U, &value, 0U, 1000U) ==
               slmp::Error::BufferTooSmall);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::QnU, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.setManualProfile(
                   slmp::PlcProfile::QnU, slmp::FrameType::Frame4E,
                   slmp::CompatibilityMode::iQR) == slmp::Error::Ok);
        uint16_t value = 0U;
        const slmp::DeviceAddress device{
            slmp::PlcProfile::QnU, slmp::DeviceCode::D, overflow};
        assert(plc.beginReadWords(device, 1U, &value, 1U, 1000U) ==
               slmp::Error::Ok);
        assert(plc.lastRequestFrameLength() == 27U);
        assert(readLe32(plc.lastRequestFrame() + 19U) == overflow);
        assert(readLe16(plc.lastRequestFrame() + 23U) ==
               static_cast<uint16_t>(slmp::DeviceCode::D));
        plc.close();
    }
}

void testHighLevelBitInWordPreflightsBothRequests() {
    const slmp::TargetAddress target{
        0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};

    // The read request fits this buffer, but the following word write does not.
    // Complete RMW admission must reject before emitting the otherwise-valid read.
    {
        MockTransport transport;
        uint8_t tx_buffer[27] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        transport.queueResponse(makeResponse(
            makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0x00U, 0x00U}));

        assert(slmp::highlevel::writeBitInWord(plc, "D100", 0, true) ==
               slmp::Error::BufferTooSmall);
        assert(transport.writeHistory().empty());
        assert(plc.trafficStats().request_count == 0U);
        assert(plc.lastRequestFrameLength() == 0U);
    }

    // A start outside the selected 24-bit namespace must also remain zero-send.
    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::QnUQj71E71100, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));

        assert(slmp::highlevel::writeBitInWord(plc, "D16777216", 0, true) ==
               slmp::Error::InvalidArgument);
        assert(transport.writeHistory().empty());
        assert(plc.trafficStats().request_count == 0U);
        assert(plc.lastRequestFrameLength() == 0U);
    }

    // A valid request retains the explicit read-then-write two-request contract.
    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        transport.queueResponse(makeResponse(
            makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0x00U, 0x00U}));
        transport.queueResponse(makeResponse(
            makeGenericRequestWithSerial(1U, 0x1401U, 0x0002U), 0x0000U, {}));

        assert(slmp::highlevel::writeBitInWord(plc, "D100", 3, true) ==
               slmp::Error::Ok);
        assert(transport.writeHistory().size() == 2U);
        assert(plc.trafficStats().request_count == 2U);
    }
}

void testHighLevelAsyncBitInWordContract() {
    const slmp::TargetAddress target{
        0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};

    // The asynchronous helper always performs read then write, even when the
    // selected bit already has the requested state.
    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        transport.queueResponse(makeResponse(
            makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0x08U, 0x00U}));
        transport.queueResponse(makeResponse(
            makeGenericRequestWithSerial(1U, 0x1401U, 0x0002U), 0x0000U, {}));

        slmp::highlevel::BitInWordWriteOperation operation;
        assert(operation.begin(plc, "D100", 3, true, 100U) == slmp::Error::Ok);
        for (int step = 0; step < 16 && operation.isBusy(); ++step) {
            operation.update(100U);
        }
        assert(!operation.isBusy());
        assert(operation.result() == slmp::Error::Ok);
        assert(transport.writeHistory().size() == 2U);
        assert(plc.trafficStats().request_count == 2U);
    }

    // Both requests share the deadline established at FIFO activation. If it
    // expires after the read, the write frame is never sent.
    {
        MockTransport transport;
        uint8_t tx_buffer[64] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.setTimeoutMs(10U) == slmp::Error::Ok);
        transport.queueResponse(makeResponse(
            makeGenericRequest(0x0401U, 0x0002U), 0x0000U, {0x00U, 0x00U}));

        slmp::highlevel::BitInWordWriteOperation operation;
        assert(operation.begin(plc, "D100", 0, true, 100U) == slmp::Error::Ok);
        operation.update(100U);
        for (int step = 0; step < 8 && transport.writeHistory().size() < 1U; ++step) {
            operation.update(109U);
        }
        for (int step = 0; step < 8 && operation.isBusy(); ++step) {
            operation.update(109U);
            if (transport.writeHistory().size() == 1U && plc.isBusy()) break;
        }
        assert(operation.isBusy());
        assert(transport.writeHistory().size() == 1U);
        operation.update(110U);
        assert(!operation.isBusy());
        assert(operation.result() == slmp::Error::Timeout);
        assert(transport.writeHistory().size() == 1U);
        assert(plc.trafficStats().request_count == 1U);
    }

    // Invalid input and a plan whose write frame cannot fit are rejected before
    // transport admission.
    {
        MockTransport transport;
        uint8_t tx_buffer[27] = {};
        uint8_t rx_buffer[64] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        slmp::highlevel::BitInWordWriteOperation operation;

        assert(operation.begin(plc, "M100", 0, true, 100U) ==
               slmp::Error::InvalidArgument);
        assert(operation.begin(plc, "D100", 16, true, 100U) ==
               slmp::Error::InvalidArgument);
        assert(operation.begin(plc, "D100", 0, true, 100U) ==
               slmp::Error::BufferTooSmall);
        assert(!operation.isBusy());
        assert(transport.writeHistory().empty());
        assert(plc.trafficStats().request_count == 0U);
    }
}

void testHighLevelBitInWordQualifiedRoutes() {
    const slmp::TargetAddress target{
        0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        transport.queueResponse(makeResponse(
            makeGenericRequest(0x0401U, 0x0082U), 0x0000U, {0x00U, 0x00U}));
        transport.queueResponse(makeResponse(
            makeGenericRequestWithSerial(1U, 0x1401U, 0x0082U), 0x0000U, {}));

        assert(slmp::highlevel::writeBitInWordExtended(
                   plc,
                   slmp::ExtendedDeviceSpec::moduleBuf(1U, false, 100U),
                   3, true) == slmp::Error::Ok);
        assert(transport.writeHistory().size() == 2U);
        const auto& read = transport.writeHistory()[0U];
        const auto& write = transport.writeHistory()[1U];
        assert(readLe16(read.data() + 17U) == 0x0082U);
        assert(readLe16(write.data() + 17U) == 0x0082U);
        assert(write.size() == read.size() + 2U);
        assert(std::equal(read.begin() + 19U, read.end(), write.begin() + 19U));
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        transport.queueResponse(makeResponse(
            makeGenericRequest(0x0401U, 0x0080U), 0x0000U, {0x02U, 0x00U}));
        transport.queueResponse(makeResponse(
            makeGenericRequestWithSerial(1U, 0x1401U, 0x0080U), 0x0000U, {}));

        const slmp::ExtendedDeviceSpec link_word =
            slmp::ExtendedDeviceSpec::linkDirect(
                2U, slmp::DeviceCode::W, 10U);
        assert(slmp::highlevel::writeBitInWordExtended(
                   plc, link_word, 1, true) == slmp::Error::Ok);
        assert(transport.writeHistory().size() == 2U);
        const auto& read = transport.writeHistory()[0U];
        const auto& write = transport.writeHistory()[1U];
        assert(readLe16(read.data() + 17U) == 0x0080U);
        assert(readLe16(write.data() + 17U) == 0x0080U);
        assert(write.size() == read.size() + 2U);
        assert(std::equal(read.begin() + 19U, read.end(), write.begin() + 19U));
        const size_t before = transport.writeHistory().size();
        assert(slmp::highlevel::writeBitInWordExtended(
                   plc,
                   slmp::ExtendedDeviceSpec::linkDirect(
                       2U, slmp::DeviceCode::X, 10U),
                   1, true) ==
               slmp::Error::InvalidArgument);
        assert(transport.writeHistory().size() == before);
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        transport.queueResponse(makeResponse(
            makeGenericRequest(0x0401U, 0x0082U), 0x0000U, {0x08U, 0x00U}));
        transport.queueResponse(makeResponse(
            makeGenericRequestWithSerial(1U, 0x1401U, 0x0082U), 0x0000U, {}));
        slmp::highlevel::BitInWordWriteOperation operation;
        assert(operation.beginExtended(
                   plc,
                   slmp::ExtendedDeviceSpec::moduleBuf(1U, false, 100U),
                   3, true, 100U) ==
               slmp::Error::Ok);
        for (int step = 0; step < 16 && operation.isBusy(); ++step) {
            operation.update(100U);
        }
        assert(operation.result() == slmp::Error::Ok);
        assert(transport.writeHistory().size() == 2U);
        const auto& read = transport.writeHistory()[0U];
        const auto& write = transport.writeHistory()[1U];
        assert(write.size() == read.size() + 2U);
        assert(std::equal(read.begin() + 19U, read.end(), write.begin() + 19U));
    }

    {
        MockTransport transport;
        uint8_t tx_buffer[128] = {};
        uint8_t rx_buffer[128] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        transport.queueResponse(makeResponse(
            makeGenericRequest(0x0401U, 0x0080U), 0x0000U, {0x00U, 0x00U}));
        transport.queueResponse(makeResponse(
            makeGenericRequestWithSerial(1U, 0x1401U, 0x0080U), 0x0000U, {}));
        slmp::highlevel::BitInWordWriteOperation operation;
        assert(operation.beginExtended(
                   plc,
                   slmp::ExtendedDeviceSpec::linkDirect(
                       2U, slmp::DeviceCode::W, 10U),
                   0, false, 100U) ==
               slmp::Error::Ok);
        for (int step = 0; step < 16 && operation.isBusy(); ++step) {
            operation.update(100U);
        }
        assert(operation.result() == slmp::Error::Ok);
        assert(transport.writeHistory().size() == 2U);
        const auto& read = transport.writeHistory()[0U];
        const auto& write = transport.writeHistory()[1U];
        assert(write.size() == read.size() + 2U);
        assert(std::equal(read.begin() + 19U, read.end(), write.begin() + 19U));
    }
}

void testDirectWireSpanContract() {
    const slmp::TargetAddress target{
        0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U};

    const slmp::CompatibilityMode modes[] = {
        slmp::CompatibilityMode::Legacy,
        slmp::CompatibilityMode::iQR,
    };
    for (slmp::CompatibilityMode mode : modes) {
        MockTransport transport;
        uint8_t tx_buffer[512] = {};
        uint8_t rx_buffer[512] = {};
        slmp::SlmpClient plc(
            transport, slmp::PlcProfile::IqR, target,
            tx_buffer, sizeof(tx_buffer), rx_buffer, sizeof(rx_buffer));
        assert(plc.setManualProfile(
                   slmp::PlcProfile::IqR, slmp::FrameType::Frame4E, mode) ==
               slmp::Error::Ok);

        const uint32_t maximum =
            mode == slmp::CompatibilityMode::Legacy ? 0x00FFFFFFUL : 0xFFFFFFFFUL;
        const slmp::DeviceAddress max_word{
            slmp::PlcProfile::IqR, slmp::DeviceCode::D, maximum};
        const slmp::DeviceAddress max_bit{
            slmp::PlcProfile::IqR, slmp::DeviceCode::M, maximum};
        const slmp::DeviceAddress last_packed_word{
            slmp::PlcProfile::IqR, slmp::DeviceCode::M, maximum - 15U};
        const slmp::DeviceAddress last_packed_dword{
            slmp::PlcProfile::IqR, slmp::DeviceCode::M, maximum - 31U};
        const slmp::DeviceAddress last_dword{
            slmp::PlcProfile::IqR, slmp::DeviceCode::D, maximum - 1U};
        const slmp::DeviceAddress max_long_timer{
            slmp::PlcProfile::IqR, slmp::DeviceCode::LTN, maximum};
        const slmp::DeviceAddress max_native_dword{
            slmp::PlcProfile::IqR, slmp::DeviceCode::LZ, maximum};
        uint16_t words[8] = {};
        bool bits[2] = {false, false};
        uint32_t dwords[2] = {0U, 0U};
        float floats[2] = {0.0F, 0.0F};
        const slmp::DeviceBlockRead word_read_block[] = {{max_word, 2U}};
        const slmp::DeviceBlockRead bit_read_block[] = {{max_bit, 1U}};
        const slmp::DeviceBlockWrite word_write_block[] = {{max_word, words, 2U}};
        const slmp::DeviceBlockWrite bit_write_block[] = {{max_bit, words, 1U}};
        const slmp::ExtDeviceSpec max_module =
            slmp::ExtDeviceSpec::moduleBuf(1U, false, maximum);

        assert(plc.beginReadWords(max_word, 2U, words, 2U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadWords(max_word, 2U, words, 0U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteWords(max_word, words, 2U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadBits(max_bit, 2U, bits, 2U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteBits(max_bit, bits, 2U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadWords(max_bit, 1U, words, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteWords(max_bit, words, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadDWords(
                   {slmp::PlcProfile::IqR, slmp::DeviceCode::M, maximum - 30U},
                   1U, dwords, 1U, 1000U) == slmp::Error::InvalidArgument);
        assert(plc.beginWriteDWords(
                   {slmp::PlcProfile::IqR, slmp::DeviceCode::M, maximum - 30U},
                   dwords, 1U, 1000U) == slmp::Error::InvalidArgument);
        assert(plc.beginReadWords(max_long_timer, 8U, words, 8U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadDWords(last_dword, 2U, dwords, 2U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteDWords(last_dword, dwords, 2U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadDWords(max_word, 1U, dwords, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteDWords(max_word, dwords, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadFloat32s(max_word, 1U, floats, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteFloat32s(max_word, floats, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadRandom(
                   nullptr, 0U, nullptr, 0U,
                   &max_word, 1U, dwords, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteRandomWords(
                   nullptr, nullptr, 0U,
                   &max_word, dwords, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginRegisterMonitorDevices(
                   nullptr, 0U, &max_word, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadBlock(
                   word_read_block, 1U, nullptr, 0U,
                   words, 2U, nullptr, 0U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadBlock(
                   nullptr, 0U, bit_read_block, 1U,
                   nullptr, 0U, words, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteBlock(
                   word_write_block, 1U, nullptr, 0U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteBlock(
                   nullptr, 0U, bit_write_block, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadWordsExtended(
                   max_module, 2U, words, 2U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteWordsExtended(
                   max_module, words, 2U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginReadRandomExt(
                   nullptr, 0U, nullptr, 0U,
                   &max_module, 1U, dwords, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteRandomWordsExt(
                   nullptr, nullptr, 0U,
                   &max_module, dwords, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginRegisterMonitorDevicesExt(
                   nullptr, 0U, &max_module, 1U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.trafficStats().request_count == 0U);
        assert(plc.trafficStats().tx_bytes == 0U);
        assert(plc.lastRequestFrameLength() == 0U);
        assert(!plc.isBusy());
        assert(transport.writeHistory().empty());

        assert(plc.beginReadWords(max_word, 1U, words, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginWriteWords(max_word, words, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginReadBits(max_bit, 1U, bits, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginWriteBits(max_bit, bits, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginReadWords(last_packed_word, 1U, words, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginWriteWords(last_packed_word, words, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginReadDWords(last_packed_dword, 1U, dwords, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginWriteDWords(last_packed_dword, dwords, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginReadWords(max_long_timer, 4U, words, 4U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginReadDWords(last_dword, 1U, dwords, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginWriteDWords(last_dword, dwords, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginReadFloat32s(last_dword, 1U, floats, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginWriteFloat32s(last_dword, floats, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginReadRandom(
                   nullptr, 0U, nullptr, 0U,
                   &max_native_dword, 1U, dwords, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginWriteRandomWords(
                   nullptr, nullptr, 0U,
                   &max_native_dword, dwords, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));
        assert(plc.beginRegisterMonitorDevices(
                   nullptr, 0U, &max_native_dword, 1U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));

        const slmp::DeviceAddress packed_word_overlap[] = {
            {slmp::PlcProfile::IqR, slmp::DeviceCode::M, 0U},
            {slmp::PlcProfile::IqR, slmp::DeviceCode::M, 15U},
        };
        const slmp::DeviceAddress packed_dword_overlap[] = {
            {slmp::PlcProfile::IqR, slmp::DeviceCode::M, 0U},
            {slmp::PlcProfile::IqR, slmp::DeviceCode::M, 31U},
        };
        const slmp::DeviceAddress native_dword_adjacent[] = {
            {slmp::PlcProfile::IqR, slmp::DeviceCode::LZ, 0U},
            {slmp::PlcProfile::IqR, slmp::DeviceCode::LZ, 1U},
        };
        const uint16_t overlap_word_values[] = {1U, 2U};
        const uint32_t overlap_dword_values[] = {1U, 2U};
        assert(plc.beginWriteRandomWords(
                   packed_word_overlap, overlap_word_values, 2U,
                   nullptr, nullptr, 0U, 1000U) == slmp::Error::InvalidArgument);
        assert(plc.beginWriteRandomWords(
                   nullptr, nullptr, 0U,
                   packed_dword_overlap, overlap_dword_values, 2U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteRandomWords(
                   nullptr, nullptr, 0U,
                   native_dword_adjacent, overlap_dword_values, 2U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));

        const uint16_t packed_block_values[] = {1U};
        const slmp::DeviceBlockWrite packed_block_overlap[] = {
            {{slmp::PlcProfile::IqR, slmp::DeviceCode::M, 0U}, packed_block_values, 1U},
            {{slmp::PlcProfile::IqR, slmp::DeviceCode::M, 15U}, packed_block_values, 1U},
        };
        const slmp::DeviceBlockWrite packed_block_adjacent[] = {
            {{slmp::PlcProfile::IqR, slmp::DeviceCode::M, 0U}, packed_block_values, 1U},
            {{slmp::PlcProfile::IqR, slmp::DeviceCode::M, 16U}, packed_block_values, 1U},
        };
        assert(plc.beginWriteBlock(
                   nullptr, 0U, packed_block_overlap, 2U, 1000U) ==
               slmp::Error::InvalidArgument);
        assert(plc.beginWriteBlock(
                   nullptr, 0U, packed_block_adjacent, 2U, 1000U) ==
               slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));

        const slmp::ExtDeviceSpec ext_packed_overlap[] = {
            slmp::ExtDeviceSpec::linkDirect(1U, slmp::DeviceCode::B, 0U),
            slmp::ExtDeviceSpec::linkDirect(1U, slmp::DeviceCode::B, 15U),
        };
        const slmp::ExtDeviceSpec ext_packed_adjacent[] = {
            slmp::ExtDeviceSpec::linkDirect(1U, slmp::DeviceCode::B, 0U),
            slmp::ExtDeviceSpec::linkDirect(1U, slmp::DeviceCode::B, 16U),
        };
        assert(plc.beginWriteRandomWordsExt(
                   ext_packed_overlap, overlap_word_values, 2U,
                   nullptr, nullptr, 0U, 1000U) == slmp::Error::InvalidArgument);
        assert(plc.beginWriteRandomWordsExt(
                   ext_packed_adjacent, overlap_word_values, 2U,
                   nullptr, nullptr, 0U, 1000U) == slmp::Error::Ok);
        plc.close();
        assert(plc.connect("mock", 1U));

        if (mode == slmp::CompatibilityMode::Legacy) {
            const size_t writes_before = transport.writeHistory().size();
            const uint64_t requests_before = plc.trafficStats().request_count;
            const slmp::ExtendedDeviceSpec max_link_word =
                slmp::ExtendedDeviceSpec::linkDirect(
                    1U, slmp::DeviceCode::W, maximum);
            const slmp::ExtendedDeviceSpec max_link_bit =
                slmp::ExtendedDeviceSpec::linkDirect(
                    1U, slmp::DeviceCode::B, maximum);
            assert(plc.beginReadWordsExtended(
                       max_link_word, 2U,
                       words, 2U, 1000U) == slmp::Error::InvalidArgument);
            assert(plc.beginReadWordsExtended(
                       max_link_word, 2U,
                       words, 0U, 1000U) == slmp::Error::InvalidArgument);
            assert(plc.beginWriteWordsExtended(
                       max_link_word,
                       words, 2U, 1000U) == slmp::Error::InvalidArgument);
            assert(plc.beginReadBitsExtended(
                       max_link_bit, 2U,
                       bits, 2U, 1000U) == slmp::Error::InvalidArgument);
            assert(plc.beginWriteBitsExtended(
                       max_link_bit,
                       bits, 2U, 1000U) == slmp::Error::InvalidArgument);
            assert(transport.writeHistory().size() == writes_before);
            assert(plc.trafficStats().request_count == requests_before);
            assert(!plc.isBusy());
        }
    }
}

void testLongTimerWidePointArithmeticContract() {
    MockTransport transport;
    uint8_t tx_buffer[128] = {};
    uint8_t rx_buffer[1935] = {};
    slmp::LongTimerResult results[240] = {};
    slmp::SlmpClient plc(
        transport,
        slmp::PlcProfile::IqR,
        {0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
        tx_buffer,
        sizeof(tx_buffer),
        rx_buffer,
        sizeof(rx_buffer));

    assert(plc.beginReadLongTimer(0, 240, results, 240U, 1000U) ==
           slmp::Error::Ok);
    assert(readLe16(plc.lastRequestFrame() + 25U) == 960U);
    plc.close();
    assert(plc.connect("mock", 1U));
    assert(plc.beginReadLongRetentiveTimer(0, 240, results, 240U, 1000U) ==
           slmp::Error::Ok);
    assert(readLe16(plc.lastRequestFrame() + 25U) == 960U);
    plc.close();
    assert(plc.connect("mock", 1U));

    assert(plc.setManualProfile(
               slmp::PlcProfile::IqR, slmp::FrameType::Frame4E,
               slmp::CompatibilityMode::Legacy) == slmp::Error::Ok);
    assert(plc.beginReadLongTimer(
               0x00FFFFFF, 2, results, 2U, 1000U) ==
           slmp::Error::InvalidArgument);
    assert(plc.beginReadLongRetentiveTimer(
               0x00FFFFFF, 2, results, 2U, 1000U) ==
           slmp::Error::InvalidArgument);
    assert(plc.beginReadLongTimer(
               0x00FFFFFF, 1, results, 1U, 1000U) == slmp::Error::Ok);
    plc.close();
    assert(plc.connect("mock", 1U));
    assert(plc.beginReadLongRetentiveTimer(
               0x00FFFFFF, 1, results, 1U, 1000U) == slmp::Error::Ok);
    plc.close();
    assert(plc.connect("mock", 1U));

    MockTransport short_rx_transport;
    uint8_t short_tx_buffer[128] = {};
    uint8_t short_rx_buffer[1934] = {};
    slmp::SlmpClient short_rx_plc(
        short_rx_transport,
        slmp::PlcProfile::IqR,
        {0x00U, 0xFFU, slmp::module_io::OwnStation, 0x00U},
        short_tx_buffer,
        sizeof(short_tx_buffer),
        short_rx_buffer,
        sizeof(short_rx_buffer));
    assert(short_rx_plc.beginReadLongTimer(
               0, 240, results, 240U, 1000U) == slmp::Error::BufferTooSmall);
    assert(short_rx_plc.beginReadLongRetentiveTimer(
               0, 240, results, 240U, 1000U) == slmp::Error::BufferTooSmall);
    assert(!short_rx_plc.isBusy());
    assert(short_rx_plc.trafficStats().request_count == 0U);
    assert(short_rx_transport.writeHistory().empty());

    const size_t writes_before = transport.writeHistory().size();
    const slmp::TrafficStats stats_before = plc.trafficStats();
    assert(plc.beginReadLongTimer(0, 241, results, 240U, 1000U) ==
           slmp::Error::InvalidArgument);
    assert(plc.beginReadLongRetentiveTimer(0, 241, results, 240U, 1000U) ==
           slmp::Error::InvalidArgument);
    assert(plc.beginReadLongTimer(0, 16385, results, 240U, 1000U) ==
           slmp::Error::InvalidArgument);
    assert(plc.beginReadLongRetentiveTimer(0, 16385, results, 240U, 1000U) ==
           slmp::Error::InvalidArgument);
    bool states[240] = {};
    assert(plc.readLtcStates(0, 241, states, 240U) ==
           slmp::Error::InvalidArgument);
    assert(plc.readLtsStates(0, 16385, states, 240U) ==
           slmp::Error::InvalidArgument);
    assert(plc.readLstcStates(0, 241, states, 240U) ==
           slmp::Error::InvalidArgument);
    assert(plc.readLstsStates(0, 16385, states, 240U) ==
           slmp::Error::InvalidArgument);
    assert(transport.writeHistory().size() == writes_before);
    assert(plc.trafficStats().request_count == stats_before.request_count);
    assert(plc.trafficStats().tx_bytes == stats_before.tx_bytes);
    assert(!plc.isBusy());
}

}  // namespace

int main() {
    testReadWordsAndFrames();
    testHighLevelSingleRequestContiguousHelpers();
    testTrafficStatsPreSendFailure();
    testAdditionalDeviceHelpers();
    testAsyncApi();
    testAsyncFloat32Api();
    testFrame3E();
    testAllDirectDeviceFamilies();
    testDirectAccessDoesNotUseDeviceRangeUpperBoundsAsSendGuard();
    testDWordAndOneShotHelpers();
    testFloat32Helpers();
    testWriteDWordsAndRandomWords();
    testRandomAndBlock();
    testMonitorSemanticContract();
    testUnsupportedLongFamilyCommandGuards();
    testExtendedLinkDirectLayoutSelection();
    testExtendedCanonicalMigrationDelegates();
    testLinkDirectWriteDeviceGuards();
    testTargetAndMonitoringTimerHeaders();
    testIpv4OnlyEndpointContract();
    testCompleteFrameCapacityPreflightBoundaries();
    testAsyncPreflightHasSingleCommitBoundary();
    testCooperativeSynchronousWaitContract();
    testBusyAdmissionAndInstanceIndependence();
    testLongTimerStateProjectionDoesNotOverwriteResponse();
    testCanonicalDeviceUnitContract();
    testManualCompatibilityAddressWidthContract();
    testDirectWireSpanContract();
    testLongTimerWidePointArithmeticContract();
    testHgQualifiedDeviceNeverChangesUserSelectedRequestTarget();
    testPlcErrorAndStrings();
    testStructuredPlcErrorInformationMustMatchActiveRequest();
    testPasswordAndWriteBlock();
    testRemoteControl();
    testSelfTestAndClearError();
    testWriteBlockOptions();
    testAsyncWriteBlockOptions();
    testValidationAndBoundaryFailures();
    testTransportFailuresAndReconnectHelper();
    testOverhaulContractGuards();
    testLabelAbbreviationContract();
    testRequestAndLabelPayloadBoundaries();
    testLabelWireContract();
    testProtocolFailures();
    testResponseIdentityAndAbsoluteDeadline();
    testTimeoutCloseAndOutcomeUnknownClassification();
    testTimeoutConfigurationIsIdleOnlyAndActiveDeadlineIsImmutable();
    testForeignResponseThenMalformedResponseInvalidatesSession();
    testPayloadValidationFailures();
    testAsyncRemoteControl();
    testAsyncSelfTestAndClearError();
    testHighLevelParserAndTypedHelpers();
    testHighLevelAddressFormatting();
    testHighLevelNamedReadAndPoller();
    testHighLevelDeviceRangeCatalog();
    testHighLevelplcProfileDefaults();
    testPublicProfileLimitLookup();
    testPlcProfileDescriptors();
    testQSeriesBlockRouteGuard();
    testCapabilityProfileFixtureSnapshot();
    testUnspecifiedProfileDoesNotSend();
    testHighLevelNamedWriteUsesOneRequestOrRejects();
    testHighLevelBitInWordPreflightsBothRequests();
    testHighLevelAsyncBitInWordContract();
    testHighLevelBitInWordQualifiedRoutes();
    testCapabilityProfileGuards();
    testCpuOperationState();
    testClaudeReviewRegressions();
    testStrictDeviceAndFixedResponseValidation();
    std::puts("slmp_minimal_tests: ok");
    return 0;
}
