#include "../include/RedisDatabase.h"

#include <mutex>
#include <fstream>
#include <sstream>

RedisDatabase& RedisDatabase::getInstance() {
    static RedisDatabase instance;
    return instance;
}

bool RedisDatabase::dump(const std::string& filename) {
    std::lock_guard<std::mutex> lock(db_mutex);
    std::ofstream ofs(filename, std::ios::binary);
    if (!ofs) return false;

    for (const auto& kv : kv_data){
        ofs << "K " << kv.first << " " << kv.second << "\n";
    }
    for (const auto& list : list_data){
        ofs << "L " << list.first << " " << list.second.size() << "\n";
        for (const auto& item : list.second){
            ofs << "  " << item << "\n";
        }
    }
    for (const auto& hash : hash_data){
        ofs << "H " << hash.first << " " << hash.second.size() << "\n";
        for (const auto& field : hash.second){
            ofs << "  " << field.first << " " << field.second << "\n";
        }
    }
    return true;
}

bool RedisDatabase::load(const std::string& filename) {
    std::lock_guard<std::mutex> lock(db_mutex);
    std::ifstream ifs(filename, std::ios::binary);
    if (!ifs) return false;

    kv_data.clear();
    list_data.clear();
    hash_data.clear();

    std::string line;
    while(std::getline(ifs, line)){
        if(line.empty()) break;
        std::istringstream iss(line);
        char type;
        iss >> type;
        if(type == 'K'){
            std::string key, value;
            iss >> key >> value;
            kv_data[key] = value;
        }
        else if(type == 'L'){
            std::string key;
            size_t size;
            iss >> key >> size;
            std::vector<std::string> list(size);
            for(size_t i = 0; i < size; ++i){
                std::getline(ifs, list[i]);
                if(list[i].size() > 2) list[i] = list[i].substr(2); // Remove leading spaces
            }
            list_data[key] = list;
        }
        else if(type == 'H'){
            std::string key;
            size_t size;
            iss >> key >> size;
            std::unordered_map<std::string, std::string> hash;
            for(size_t i = 0; i < size; ++i){
                std::string field, value;
                std::getline(ifs, line);
                std::istringstream field_iss(line.substr(2)); // Remove leading spaces
                field_iss >> field >> value;
                hash[field] = value;
            }
            hash_data[key] = hash;
        }
    }

    return true;
}

bool RedisDatabase::flushAll() {
    std::lock_guard<std::mutex> lock(db_mutex);
    kv_data.clear();
    list_data.clear();
    hash_data.clear();
    return true;
}

void RedisDatabase::set(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> lock(db_mutex);
    kv_data[key] = value;
}

bool RedisDatabase::get(const std::string& key, std::string& value) {
    std::lock_guard<std::mutex> lock(db_mutex);
    auto it = kv_data.find(key);
    if (it != kv_data.end()) {
        value = it->second;
        return true;
    }
    return false;
}

std::vector<std::string> RedisDatabase::keys() {
    std::lock_guard<std::mutex> lock(db_mutex);
    std::vector<std::string> allKeys;
    for (const auto& kv : kv_data) {
        allKeys.push_back(kv.first);
    }
    for (const auto& list : list_data) {
        allKeys.push_back(list.first);
    }
    for (const auto& hash : hash_data) {
        allKeys.push_back(hash.first);
    }
    return allKeys;
}

std::string RedisDatabase::type(const std::string& key) {
    std::lock_guard<std::mutex> lock(db_mutex);
    if (kv_data.find(key) != kv_data.end()) return "string";
    if (list_data.find(key) != list_data.end()) return "list";
    if (hash_data.find(key) != hash_data.end()) return "hash";
    return "none";
}

bool RedisDatabase::del(const std::string& key) {
    std::lock_guard<std::mutex> lock(db_mutex);
    bool removed = false;
    removed |= kv_data.erase(key) > 0;
    removed |= list_data.erase(key) > 0;
    removed |= hash_data.erase(key) > 0;
    return removed;
}

bool RedisDatabase::expire(const std::string& key, int seconds) {
    std::lock_guard<std::mutex> lock(db_mutex);
    if (kv_data.find(key) != kv_data.end() || list_data.find(key) != list_data.end() || hash_data.find(key) != hash_data.end()) {
        expiry_map[key] = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
        return true;
    }
    return false;
}

bool RedisDatabase::rename(const std::string& oldKey, const std::string& newKey) {
    std::lock_guard<std::mutex> lock(db_mutex);
    if (kv_data.find(oldKey) != kv_data.end()) {
        kv_data[newKey] = kv_data[oldKey];
        kv_data.erase(oldKey);
        return true;
    }
    if (list_data.find(oldKey) != list_data.end()) {
        list_data[newKey] = list_data[oldKey];
        list_data.erase(oldKey);
        return true;
    }
    if (hash_data.find(oldKey) != hash_data.end()) {
        hash_data[newKey] = hash_data[oldKey];
        hash_data.erase(oldKey);
        return true;
    }
    return false;
}