#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <sstream>
#include <iomanip>
#include <compare>

// Подключаем Windows CNG API
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>

// Автоматическая линковка криптографии Windows
#pragma comment(lib, "Bcrypt.lib")

class NodeId {
public:
    std::array<uint8_t, 20> bytes{};

    NodeId() = default;
    explicit NodeId(const std::array<uint8_t, 20>& rawBytes) : bytes(rawBytes) {}

    // СТАTIС-МЕТОД: Генерация случайного ID через Windows CNG
    static NodeId GenerateRandom() {
        NodeId newId;

        // BCryptGenRandom генерирует криптографически стойкие случайные байты.
        // BCRYPT_USE_SYSTEM_PREFERRED_RNG указывает Windows использовать 
        // наиболее безопасный системный алгоритм генерации.
        NTSTATUS status = BCryptGenRandom(
            nullptr,
            newId.bytes.data(),
            static_cast<ULONG>(newId.bytes.size()),
            BCRYPT_USE_SYSTEM_PREFERRED_RNG
        );

        // Если что-то пошло не так (крайне маловероятно), возвращаем пустой ID
        if (status != 0) { // 0 означает STATUS_SUCCESS
            std::fill(newId.bytes.begin(), newId.bytes.end(), 0);
        }

        return newId;
    }

    // Операция XOR
    NodeId operator^(const NodeId& other) const {
        NodeId result;
        for (size_t i = 0; i < 20; ++i) {
            result.bytes[i] = this->bytes[i] ^ other.bytes[i];
        }
        return result;
    }

    // Оператор сравнения C++20
    auto operator<=>(const NodeId& other) const = default;

    // Определение индекса k-ведра (k-bucket) относительно текущего узла
    int GetBucketIndex(const NodeId& other) const {
        NodeId distance = *this ^ other;
        for (size_t i = 0; i < 20; ++i) {
            if (distance.bytes[i] == 0) continue;

            for (int bit = 7; bit >= 0; --bit) {
                if ((distance.bytes[i] >> bit) & 1) {
                    return static_cast<int>((i * 8) + (7 - bit));
                }
            }
        }
        return -1; // Совпадающие ID
    }

    // Вывод в HEX
    std::string ToHexString() const {
        std::stringstream ss;
        // Настраиваем поток на вывод HEX в нижнем регистре с ведущими нулями
        ss << std::hex << std::setfill('0');
        for (const auto& byte : bytes) {
            ss << std::setw(2) << static_cast<unsigned int>(byte);
        }
        return ss.str();
    }

};
