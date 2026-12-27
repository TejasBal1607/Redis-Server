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