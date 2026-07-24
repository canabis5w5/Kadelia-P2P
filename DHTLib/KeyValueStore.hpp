#pragma once
#include "Id.hpp"
#include <string>
#include <unordered_map>
#include <shared_mutex>
#include <vector>

// Хэш-функция для использования NodeId в качестве ключа в std::unordered_map
struct NodeIdHash {
    size_t operator()(const NodeId& id) const {
        // Простой и быстрый комбинированный хэш из первых байт ID
        size_t hash = 0;
        for (size_t i = 0; i < sizeof(size_t) && i < 20; ++i) {
            hash = (hash << 8) | id.bytes[i];
        }
        return hash;
    }
};

class KeyValueStore {
private:
    // Хранилище: Ключ (NodeId) -> Значение (строка / бинарные данные)
    std::unordered_map<NodeId, std::string, NodeIdHash> store;
    mutable std::shared_mutex storeMutex;

public:
    KeyValueStore() = default;

    // Сохранить значение по ключу
    void Put(const NodeId& key, const std::string& value) {
        std::unique_lock lock(storeMutex);
        store[key] = value;
    }

    // Получить значение по ключу (возвращает true, если найдено)
    bool Get(const NodeId& key, std::string& outValue) const {
        std::shared_lock lock(storeMutex);
        auto it = store.find(key);
        if (it != store.end()) {
            outValue = it->second;
            return true;
        }
        return false;
    }
};
