#pragma once
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace oceanblast {
// One visitor for both directions: a field that is saved cannot be forgotten on load.
class StateStream {
public:
    StateStream() = default;
    explicit StateStream(std::vector<uint8_t> image) : data(std::move(image)), reading(true) {}
    bool loading() const { return reading; }
    bool complete() const { return !failed && (!reading || position == data.size()); }
    const std::vector<uint8_t>& image() const { return data; }
    void bytes(void* target, size_t size) {
        if (!reading) {
            const auto* source = static_cast<const uint8_t*>(target);
            data.insert(data.end(), source, source + size);
        } else if (failed || size > data.size() - position) failed = true;
        else { std::memcpy(target, data.data() + position, size); position += size; }
    }
    // Members need fixed-width types; use count() for size_t, which differs in 32-bit builds.
    template <class... T> void values(T&... fields) {
        static_assert((std::is_trivially_copyable_v<T> && ...) && !(std::is_pointer_v<T> || ...));
        (bytes(&fields, sizeof fields), ...);
    }
    template <class... T> void counts(T&... fields) { (count(fields), ...); }
private:
    void count(size_t& field) {
        uint64_t wide = field;
        values(wide);
        field = static_cast<size_t>(wide);
    }
    std::vector<uint8_t> data;
    size_t position = 0;
    bool reading = false, failed = false;
};
} // namespace oceanblast
