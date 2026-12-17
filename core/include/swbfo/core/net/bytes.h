#pragma once

#include <bit>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace swbfo::core::net {

static_assert(std::endian::native == std::endian::little, "packets are little-endian; add byte swapping");

// Appends little-endian values to a packet.
// The most bytes a blob carries (a bug report's screenshot comes in parts
// this size: one message, about 41 link frames).
inline constexpr size_t max_blob = 48 * 1024;

class ByteWriter {
public:
    template <typename T>
        requires std::is_arithmetic_v<T>
    void put(T value) {
        const size_t at = data_.size();
        data_.resize(at + sizeof(T));
        std::memcpy(data_.data() + at, &value, sizeof(T));
    }
    void put_string(const std::string& value);       // u8 length + bytes, at most 255
    void put_long_string(const std::string& value);  // u16 length + bytes, at most 2048
    void put_blob(std::span<const uint8_t> value);   // u16 length + bytes, at most max_blob

    const std::vector<uint8_t>& data() const { return data_; }

private:
    std::vector<uint8_t> data_;
};

// Reads little-endian values from a packet. Throws PacketError past the end.
class ByteReader {
public:
    explicit ByteReader(std::span<const uint8_t> data) : data_(data) {}

    template <typename T>
        requires std::is_arithmetic_v<T>
    T get() {
        need(sizeof(T));
        T value;
        std::memcpy(&value, data_.data() + at_, sizeof(T));
        at_ += sizeof(T);
        return value;
    }
    std::string get_string();
    std::string get_long_string();
    std::vector<uint8_t> get_blob();

    bool at_end() const { return at_ == data_.size(); }

private:
    void need(size_t bytes) const;

    std::span<const uint8_t> data_;
    size_t at_ = 0;
};

struct PacketError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

} // namespace swbfo::core::net
