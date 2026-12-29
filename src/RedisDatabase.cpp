#include "../include/RedisDatabase.h"

#include <mutex>
#include <fstream>
#include <sstream>
#include <algorithm>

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

//KEY-VALUE OPERATIONS

void RedisDatabase::set(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> lock(db_mutex);
    kv_data[key] = value;
}

bool RedisDatabase::get(const std::string& key, std::string& value) {
    std::lock_guard<std::mutex> lock(db_mutex);
    purgeExpired();
    auto it = kv_data.find(key);
    if (it != kv_data.end()) {
        value = it->second;
        return true;
    }
    return false;
}

std::vector<std::string> RedisDatabase::keys() {
    std::lock_guard<std::mutex> lock(db_mutex);
    purgeExpired();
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
    purgeExpired();
    if (kv_data.find(key) != kv_data.end()) return "string";
    if (list_data.find(key) != list_data.end()) return "list";
    if (hash_data.find(key) != hash_data.end()) return "hash";
    return "none";
}

bool RedisDatabase::del(const std::string& key) {
    std::lock_guard<std::mutex> lock(db_mutex);
    purgeExpired();
    bool removed = false;
    removed |= kv_data.erase(key) > 0;
    removed |= list_data.erase(key) > 0;
    removed |= hash_data.erase(key) > 0;
    return removed;
}

bool RedisDatabase::expire(const std::string& key, int seconds) {
    std::lock_guard<std::mutex> lock(db_mutex);
    purgeExpired();
    if (kv_data.find(key) != kv_data.end() || list_data.find(key) != list_data.end() || hash_data.find(key) != hash_data.end()) {
        expiry_map[key] = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
        return true;
    }
    return false;
}

void RedisDatabase::purgeExpired(){
    auto now = std::chrono::steady_clock::now();
    for(auto it = expiry_map.begin(); it != expiry_map.end();){
        if(now > it->second){
            kv_data.erase(it->first);
            list_data.erase(it->first);
            hash_data.erase(it->first);
            it = expiry_map.erase(it);
        }
        else{
            it++;
        }
    }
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

//LIST OPERATIONS

ssize_t RedisDatabase::llen(const std::string& key) {
    std::lock_guard<std::mutex> lock(db_mutex);
    auto it = list_data.find(key);
    if (it != list_data.end()) {
        return it->second.size();
    }
    return -1;
}

void RedisDatabase::lpush(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> lock(db_mutex);
    list_data[key].insert(list_data[key].begin(), value);
}

void RedisDatabase::rpush(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> lock(db_mutex);
    list_data[key].push_back(value);
}

bool RedisDatabase::lpop(const std::string& key, std::string& value) {
    std::lock_guard<std::mutex> lock(db_mutex);
    auto it = list_data.find(key);
    if (it != list_data.end() && !it->second.empty()) {
        value = it->second.front();
        it->second.erase(it->second.begin());
        return true;
    }
    return false;
}

bool RedisDatabase::rpop(const std::string& key, std::string& value) {
    std::lock_guard<std::mutex> lock(db_mutex);
    auto it = list_data.find(key);
    if (it != list_data.end() && !it->second.empty()) {
        value = it->second.back();
        it->second.pop_back();
        return true;
    }
    return false;
}

int RedisDatabase::lrem(const std::string& key, int count, const std::string& value) {
    std::lock_guard<std::mutex> lock(db_mutex);
    auto it = list_data.find(key);
    if (it == list_data.end()) return 0;
    int removed = 0;
    auto& list = it->second;
    if(count == 0){
        auto new_end = std::remove(list.begin(), list.end(), value);
        removed = std::distance(new_end, list.end());
        list.erase(new_end, list.end());
    }
    else if(count > 0){
        for(auto it = list.begin(); it != list.end() && removed < count; ){
            if(*it == value){
                it = list.erase(it);
                removed++;
            }
            else{
                ++it;
            }
        }
    }
    else{
        for(auto riter = list.rbegin(); riter != list.rend() && removed < -count; ){
            if(*riter == value){
                auto fwd_iter = riter.base();
                --fwd_iter;
                fwd_iter = list.erase(fwd_iter);
                removed++;
                riter = std::reverse_iterator<std::vector<std::string>::iterator>(fwd_iter);
            }
            else{
                ++riter;
            }
        }
    }
    return removed;
}

bool RedisDatabase::lindex(const std::string& key, int index, std::string& value) {
    std::lock_guard<std::mutex> lock(db_mutex);
    auto it = list_data.find(key);
    if (it != list_data.end()) {
        const auto& list = it->second;
        if (index < 0) index += list.size();
        if (index >= 0 && index < static_cast<int>(list.size())) {
            value = list[index];
            return true;
        }
    }
    return false;
}

bool RedisDatabase::lset(const std::string& key, int index, std::string& value) {
    std::lock_guard<std::mutex> lock(db_mutex);
    auto it = list_data.find(key);
    if (it != list_data.end()) {
        auto& list = it->second;
        if (index < 0) index += list.size();
        if (index >= 0 && index < static_cast<int>(list.size())) {
            list[index] = value;
            return true;
        }
    }
    return false;
}

std::vector<std::string> RedisDatabase::lget(const std::string& key){
    std::lock_guard<std::mutex> lock(db_mutex);
    auto it = list_data.find(key);
    if(it != list_data.end()){
        return it->second;
    }
    return {};
}

//HASH OPERATION

bool RedisDatabase::hset(const std::string& key, const std::string& field, const std::string& value){
    std::lock_guard<std::mutex> lock(db_mutex);
    hash_data[key][field] = value;
    return true;
}

bool RedisDatabase::hget(const std::string& key, const std::string& field, std::string& value){
    std::lock_guard<std::mutex> lock(db_mutex);
    auto it = hash_data.find(key);
    if(it != hash_data.end()){
        auto f = it->second.find(field);
        if(f != it->second.end()){
            value = f->second;
            return true;
        }
    }
    return false;
}

bool RedisDatabase::hexists(const std::string& key, const std::string& field){
    std::lock_guard<std::mutex> lock(db_mutex);
    auto it = hash_data.find(key);
    if(it != hash_data.end()){
        return it->second.find(field) != it->second.end();
    }
    return false;
}

bool RedisDatabase::hdel(const std::string& key, const std::string& field){
    std::lock_guard<std::mutex> lock(db_mutex);
    auto it = hash_data.find(key);
    if(it != hash_data.end()){
        return it->second.erase(field);
    }
    return false;
}

std::unordered_map<std::string, std::string> RedisDatabase::hgetall(const std::string& key){
    std::lock_guard<std::mutex> lock(db_mutex);
    if(hash_data.find(key) != hash_data.end()){
        return hash_data[key];
    }
    return {};
}

std::vector<std::string> RedisDatabase::hkeys(const std::string& key){
    std::lock_guard<std::mutex> lock(db_mutex);
    std::vector<std::string> fields;
    auto it = hash_data.find(key);
    if(it != hash_data.end()){
        for(const auto& pair : it->second){
            fields.push_back(pair.first);
        }
    }
    return fields;
}

std::vector<std::string> RedisDatabase::hvals(const std::string& key){
    std::lock_guard<std::mutex> lock(db_mutex);
    std::vector<std::string> values;
    auto it = hash_data.find(key);
    if(it != hash_data.end()){
        for(const auto& pair : it->second){
            values.push_back(pair.second);
        }
    }
    return values;
}

ssize_t RedisDatabase::hlen(const std::string& key){
    std::lock_guard<std::mutex> lock(db_mutex);
    auto it = hash_data.find(key);
    return (it != hash_data.end()) ? it->second.size() : 0;
}

bool RedisDatabase::hmset(const std::string& key, const std::vector<std::pair<std::string, std::string>>& fieldValues){
    std::lock_guard<std::mutex> lock(db_mutex);
    for(const auto& pair : fieldValues){
        hash_data[key][pair.first] = pair.second;
    }
    return true;
}

