#include "../include/RedisCommandHandler.h"
#include "../include/RedisDatabase.h"

#include <vector>
#include <sstream>
#include <algorithm>
#include <iostream>
#include <sys/types.h>

//RESP parser
std::vector<std::string> parseRESPCommand(const std::string& input){
    std::vector<std::string> tokens;
    if(input.empty()) return tokens;

    if(input[0] != '*'){
        std::istringstream iss(input);
        std::string token;
        while(iss >> token){
            tokens.push_back(token);
        }
        return tokens;
    }

    size_t pos = 0;
    if(input[pos] != '*') return tokens;
    pos++;

    //crlf = carriage return + line feed
    size_t crlf = input.find("\r\n", pos);
    if(crlf == std::string::npos) return tokens;

    int numElements = std::stoi(input.substr(pos, crlf - pos));
    pos = crlf + 2;

    for(int i = 0; i < numElements; i++){
        if(pos >= input.size() || input[pos] != '$') break;
        pos++;

        crlf = input.find("\r\n", pos);
        if(crlf == std::string::npos) break;
        int len = std::stoi(input.substr(pos, crlf - pos));
        pos = crlf + 2;

        if(pos + len > input.size()) break;
        tokens.push_back(input.substr(pos, len));
        pos += len + 2; 
    }
    return tokens;
}

RedisCommandHandler::RedisCommandHandler() {}

std::string RedisCommandHandler::processCommand(const std::string& commandline) {
    auto tokens = parseRESPCommand(commandline);
    if(tokens.empty()) return "-Error: Empty command\r\n";

    std::cout << "Received command: " << commandline << std::endl;
    for(auto& token : tokens){
        std::cout << "Token: " << token << std::endl;
    }

    std::string cmd = tokens[0];
    std::transform(cmd.begin(), cmd.end(), cmd.begin(), ::toupper);
    std::ostringstream response;

    RedisDatabase& db = RedisDatabase::getInstance();
    //BASIC COMMANDS
    if(cmd == "PING"){
        response << "+PONG\r\n";
    }
    else if(cmd == "ECHO"){
        if(tokens.size() < 2){
            response << "-Error: ECHO requires a message\r\n";
        }
        else{
            response << "+" << tokens[1] << "\r\n";
        }
    }
    else if(cmd == "FLUSHALL"){
        db.flushAll();
        response << "+OK\r\n";
    }
    else if(cmd == "DUMP"){
        if(db.dump("dump.my_rdb")){
            response << "+OK\r\n";
        }
        else{
            response << "-Error: Failed to dump database to dump.my_rdb\r\n";
        }
    }
    else if(cmd == "LOAD"){
        if(db.load("dump.my_rdb")){
            response << "+OK\r\n";
        }
        else{
            response << "-Error: Failed to load database from dump.my_rdb\r\n";
        }
    }
    
    //KEY-VALUE OPERATIONS
    else if(cmd == "SET"){
        if(tokens.size() < 3){
            response << "-Error: SET requires a key and a value\r\n";
        }
        else{
            db.set(tokens[1], tokens[2]);
            response << "+OK\r\n";
        }
    }
    else if(cmd == "GET"){
        if(tokens.size() < 2){
            response << "-Error: GET requires a key\r\n";
        }
        else{
            std::string value;
            if(db.get(tokens[1], value)){
                response << "$" << value.size() << "\r\n" << value << "\r\n";
            }
            else{
                response << "$-1\r\n"; // Null bulk string
            }
        }
    }
    else if(cmd == "KEYS"){
        auto allKeys = db.keys();
        response << "*" << allKeys.size() << "\r\n";
        for(const auto& key : allKeys){
            response << "$" << key.size() << "\r\n" << key << "\r\n";
        }
    }
    else if(cmd == "TYPE"){
        if(tokens.size() < 2){
            response << "-Error: TYPE requires a key\r\n";
        }
        else{
            std::string type = db.type(tokens[1]);
            response << "+" << type << "\r\n";
        }
    }
    else if(cmd == "DEL"){
        if(tokens.size() < 2){
            response << "-Error: DEL requires a key\r\n";
        }
        else{
            bool deleted = db.del(tokens[1]);
            response << ":" << (deleted ? 1 : 0) << "\r\n";
        }
    }
    else if(cmd == "EXPIRE"){
        if(tokens.size() < 3){
            response << "-Error: EXPIRE requires a key and a timeout\r\n";
        }
        else{
            try{
                if(db.expire(tokens[1], std::stoi(tokens[2]))){
                    response << "+OK\r\n";
                }
                else{
                    response << "-Error: EXPIRE failed\r\n";
                }
            }
            catch(const std::exception& e){
                response << "-Error: Invalid Timeout\r\n";
            }
        }
    }
    else if(cmd == "RENAME"){
        if(tokens.size() < 3){
            response << "-Error: RENAME requires an old key and a new key\r\n";
        }
        else{
            if(db.rename(tokens[1], tokens[2])){
                response << "+OK\r\n";
            }
            else{
                response << "-Error: RENAME failed\r\n";
            }
        }
    }
    
    //LIST OPERATIONS
    else if(cmd == "LLEN"){
        if(tokens.size() < 2){
            response << "-Error: LLEN requires a key\r\n";
        }
        else{
            ssize_t len = db.llen(tokens[1]);
            response << ":" << std::to_string(len) << "\r\n";
        }
    }
    else if(cmd == "LPUSH"){
        if(tokens.size() < 3){
            response << "-Error: LPUSH requires a key and at least one value\r\n";
        }
        else{
            for(size_t i=2; i<tokens.size(); i++){
                db.lpush(tokens[1], tokens[i]);
            }
            response << ":1\r\n";
        }
    }
    else if(cmd == "RPUSH"){
        if(tokens.size() < 3){
            response << "-Error: RPUSH requires a key and at least one value\r\n";
        }
        else{
            for(size_t i=2; i<tokens.size(); i++){
                db.rpush(tokens[1], tokens[i]);
            }
            response << ":1\r\n";
        }
    }
    else if(cmd == "LPOP"){
        if(tokens.size() < 2){
            response << "-Error: LPOP requires a key\r\n";
        }
        else{
            std::string value;
            if(db.lpop(tokens[1], value)){
                response << "$" << value.size() << "\r\n" << value << "\r\n";
            }
            else{
                response << "$-1\r\n"; // Null bulk string
            }
        }
    }
    else if(cmd == "RPOP"){
        if(tokens.size() < 2){
            response << "-Error: RPOP requires a key\r\n";
        }
        else{
            std::string value;
            if(db.rpop(tokens[1], value)){
                response << "$" << value.size() << "\r\n" << value << "\r\n";
            }
            else{
                response << "$-1\r\n"; // Null bulk string
            }
        }
    }
    else if(cmd == "LREM"){
        if(tokens.size() < 4){
            response << "-Error: LREM requires a key, a count, and a value\r\n";
        }
        else{
            try{
                int removed = db.lrem(tokens[1], std::stoi(tokens[2]), tokens[3]);
                response << ":" << removed << "\r\n";
            }
            catch(const std::exception& e){
                response << "-Error: Invalid count for LREM\r\n";
            }
        }
    }
    else if(cmd == "LINDEX"){
        if(tokens.size() < 3){
            response << "-Error: LINDEX requires a key and an index\r\n";
        }
        else{
            try{
                std::string value;
                if(db.lindex(tokens[1], std::stoi(tokens[2]), value)){
                    response << "$" << value.size() << "\r\n" << value << "\r\n";
                }
                else{
                    response << "$-1\r\n"; // Null bulk string
                }
            }
            catch(const std::exception& e){
                response << "-Error: Invalid index for LINDEX\r\n";
            }
        }
    }
    else if(cmd == "LSET"){
        if(tokens.size() < 4){
            response << "-Error: LSET requires a key, an index, and a value\r\n";
        }
        else{
            try{
                std::string value = tokens[3];
                if(db.lset(tokens[1], std::stoi(tokens[2]), value)){
                    response << "+OK\r\n";
                }
                else{
                    response << "-Error: LSET failed\r\n";
                }
            }
            catch(const std::exception& e){
                response << "-Error: Invalid Index\r\n";
            }
        }
    }
    else if(cmd == "LGET"){
        if(tokens.size() < 2){
            response << "-Error: LGET requires a key";
        }
        else{
            auto elements = db.lget(tokens[1]);
            response << "*" << elements.size() << "\r\n";
            for(const auto& e : elements){
                response << "$" << e.size() << "\r\n" << e << "\r\n";
            }
        }
    }
    
    //HASH OPERATIONS
    else if(cmd == "HSET"){
        if(tokens.size() < 4){
            response << "-Error: HSET requires a key, a field, and a value\r\n";
        }
        else{
            db.hset(tokens[1], tokens[2], tokens[3]);
            response << "+OK\r\n";
        }
    }
    else if(cmd == "HGET"){
        if(tokens.size() < 3){
            response << "-Error: HGET requires a key and a field\r\n";
        }
        else{
            std::string value;
            if(db.hget(tokens[1], tokens[2],value)){
                response << "$" + std::to_string(value.size()) + "\r\n" + value + "\r\n";
            }
            else{
                response << "$-1\r\n";
            }
        }
    }
    else if(cmd == "HEXISTS"){
        if(tokens.size() < 3){
            response << "-Error: HEXISTS requires a key and a field\r\n";
        }
        else{
            bool exists = db.hexists(tokens[1], tokens[2]);
            response << ":" << (exists? 1 : 0) << "\r\n";
        }
    }
    else if(cmd == "HDEL"){
        if(tokens.size() < 3){
            response << "-Error: HDEL requires a key and a field\r\n";
        }
        else{
            bool deleted = db.hdel(tokens[1], tokens[2]);
            response << ":" << (deleted ? 1 : 0) << "\r\n";
        }
    }
    else if(cmd == "HKEYS"){
        if(tokens.size() < 2){
            response << "-Error: HKEYS requires a key\r\n";
        }
        else{
            auto allHKeys = db.hkeys(tokens[1]);
            response << "*" << allHKeys.size() << "\r\n";
            for(const auto& hkey : allHKeys){
                response << "$" << hkey.size() << "\r\n" << hkey << "\r\n";
            }
        }
    }
    else if(cmd == "HVALS"){
        if(tokens.size() < 2){
            response << "-Error: HVALS requires a key\r\n";
        }
        else{
            auto allHVals = db.hvals(tokens[1]);
            response << "*" << allHVals.size() << "\r\n";
            for(const auto& hval : allHVals){
                response << "$" << hval.size() << "\r\n" << hval << "\r\n";
            }
        }
    }
    else if(cmd == "HGETALL"){
        if(tokens.size() < 2){
            response << "-Error: HGETALL requires a key\r\n";
        }
        else{
            auto hash = db.hgetall(tokens[1]);
            response << "*" << hash.size()*2 << "\r\n";
            for(const auto& pair : hash){
                response << "$" << pair.first.size() << "\r\n" << pair.first << "\r\n";
                response << "$" << pair.second.size() << "\r\n" << pair.second << "\r\n";
            }
        }
    }
    else if(cmd == "HLEN"){
        if(tokens.size() < 2){
            response << "-Error: HLEN requires a key\r\n";
        }
        else{
            ssize_t len = db.hlen(tokens[1]);
            response << ":" << len << "\r\n";
        }
    }
    else if(cmd == "HMSET"){
        if(tokens.size() < 4 || tokens.size()%2 == 1){
            response << "-Error: HMSET requires a key and field-value pairs\r\n";
        }
        else{
            std::vector<std::pair<std::string, std::string>> fieldValues;
            for(size_t i =2; i<tokens.size(); i+= 2){
                fieldValues.emplace_back(tokens[i], tokens[i+1]);
            }
            db.hmset(tokens[1], fieldValues);
            response << "+OK\r\n";
        }
    }
    else{
        response << "-Error: Unknown command '" << cmd << "'\r\n";
    }

    return response.str();
}