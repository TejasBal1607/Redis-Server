#ifndef REDIS_DATABASE_H
#define REDIS_DATABASE_H

#include <string>
#include <mutex>
#include <unordered_map>
#include <chrono>
#include <vector>
#include <sys/types.h>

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
        std::unordered_map<std::string, std::chrono::steady_clock::time_point> expiry_map;

    public:
        static RedisDatabase& getInstance();

        bool dump(const std::string& filename);
        bool load(const std::string& filename);
        bool flushAll();

        void set(const std::string& key, const std::string& value);
        bool get(const std::string& key, std::string& value);
        std::vector<std::string> keys();
        std::string type(const std::string& key);
        bool del(const std::string& key);
        bool expire(const std::string& key, int seconds);
        void purgeExpired();
        bool rename(const std::string& oldKey, const std::string& newKey);

        ssize_t llen(const std::string& key);
        void lpush(const std::string& key, const std::string& values);
        void rpush(const std::string& key, const std::string& values);
        bool lpop(const std::string& key, std::string& value);
        bool rpop(const std::string& key, std::string& value);
        int lrem(const std::string& key, int count, const std::string& value);
        bool lindex(const std::string& key, int index, std::string& value);
        bool lset(const std::string& key, int index, std::string& value);
        std::vector<std::string> lget(const std::string& key);

        bool hset(const std::string& key, const std::string& field, const std::string& value);
        bool hget(const std::string& key, const std::string& field, std::string& value);
        bool hexists(const std::string& key, const std::string& field);
        bool hdel(const std::string& key, const std::string& field);
        std::unordered_map<std::string, std::string> hgetall(const std::string& key);
        std::vector<std::string> hkeys(const std::string& key);
        std::vector<std::string> hvals(const std::string& key);
        ssize_t hlen(const std::string& key);
        bool hmset(const std::string& key, const std::vector<std::pair<std::string, std::string>>& fieldValues);

};

#endif