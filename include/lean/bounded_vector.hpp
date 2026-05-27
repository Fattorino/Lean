#pragma once

#include <cstdint>
#include <cstddef>

namespace lean {

template <typename T, std::size_t Capacity>
struct BoundedVector {
    T _data[Capacity]{};
    uint32_t _size{0};

    void push_back(const T& val) {
        if (_size < Capacity) {
            _data[_size++] = val;
        }
        // If capacity is reached, fail silently to prevent node crash
    }

    void clear() { _size = 0; }
    
    std::size_t size() const { return _size; }
    std::size_t capacity() const { return Capacity; }
    bool empty() const { return _size == 0; }
    
    T* begin() { return _data; }
    T* end() { return _data + _size; }
    const T* begin() const { return _data; }
    const T* end() const { return _data + _size; }
    
    T& operator[](std::size_t index) { return _data[index]; }
    const T& operator[](std::size_t index) const { return _data[index]; }
};

} // namespace lean
