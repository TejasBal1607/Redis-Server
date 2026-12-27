#ifndef REDIS_DATABASE_H
#define REDIS_DATABASE_H

#include <string>
#include <mutex>
#include <unordered_map>

class RedisDatabase {
    private:
        RedisDatabase() = default;
        ~RedisDatabase() = default;
        RedisDatabase(const RedisDatabase&) = delete;
        RedisDatabase& operator=(const RedisDatabase&) = delete;
        std::mutex db_mutex;
        std::unordered_map<std::string, std::string> kv_data;
        std::unordered_map<std::string, std::vector<std::string>> list_data;
        std::unordered_map<std::string, std::unordered_map<std::string, std::string>> hash_data;

    public:
        static RedisDatabase& getInstance();

        bool dump(const std::string& filename);
        bool load(const std::string& filename);
};

#endif