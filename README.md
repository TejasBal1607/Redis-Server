```mermaid

flowchart TB
    subgraph EXT["External World (Clients and Hardware)"]
        CLI["redis-cli or nc Client"]
        KEY["Keyboard Ctrl+C"]
    end

    subgraph KERNEL["OS Kernel Space (Linux / WSL)"]
        NIC["TCP/IP Stack and Socket FDs<br/>server_socket (fd 3) / client_socket (fd 4..N)"]
        RX["Kernel TCP Rx Buffer"]
        TX["Kernel TCP Tx Buffer"]
        SIG["Signal Dispatcher (SIGINT = 2)"]
        VFS["Filesystem / VFS"]
    end

    subgraph PROC["User-Space Process RAM (my_redis_server)"]
        subgraph MAIN["src/main.cpp (Main Thread)"]
            M1["Parse argv(1) to port (6379)"]
            M2["RedisDatabase::getInstance().load(dump.my_rdb)"]
            M3["RedisServer server(port)<br/>sets globalServer and signal(SIGINT)"]
            M4["Spawn and detach persistenceThread"]
            M5["server.run()"]
            M1 --> M2
            M2 --> M3
            M3 --> M4
            M4 --> M5
        end

        subgraph PERSIST["Background Persistence Thread (Detached)"]
            P1["sleep_for(300s) - 0% CPU"]
            P2["db.dump(dump.my_rdb)"]
            P1 --> P2
            P2 --> P1
        end

        subgraph SRV["src/RedisServer.cpp"]
            S1["socket, setsockopt(SO_REUSEADDR), bind, listen(10)"]
            S2["while(running): accept()"]
            S3["signalHandler(signum)<br/>globalServer shutdown then exit()"]
            S4["Worker Thread Stack (per client)<br/>buffer(1024), memset, recv(), send(), close()"]
            S1 --> S2
            S2 -->|"spawn std::thread (fd by value, handler ref)"| S4
        end

        subgraph CMD["src/RedisCommandHandler.cpp (Stateless)"]
            C1["parseRESPCommand()<br/>RESP array or plain-text fallback"]
            C2["processCommand()<br/>uppercase cmd, arity check, try/catch"]
            C3["Format RESP2 Reply<br/>Simple, Error, Int, Bulk, Null, Array"]
            C1 --> C2
            C2 --> C3
        end

        subgraph DB["src/RedisDatabase.cpp (Singleton in Static/Heap RAM)"]
            D1["std::lock_guard(db_mutex)<br/>blocks competing threads"]
            D2["purgeExpired() (private, no lock)"]
            D3["Heap Maps:<br/>kv_data, list_data, hash_data, expiry_map"]
            D4["dump() / load()"]
            D1 --> D2
            D2 --> D3
            D1 --> D4
        end
    end

    subgraph DISK["Non-Volatile Disk (SSD / HDD)"]
        RDB[("dump.my_rdb<br/>K, L, H text blocks")]
    end

    CLI -->|"TCP bytes (port 6379)"| NIC
    NIC --> RX
    TX --> NIC
    NIC -->|"RESP reply"| CLI

    KEY --> SIG
    SIG --> S3
    S3 -->|"dump before exit"| D1

    M4 -.->|"starts detached loop"| P1
    M5 --> S1
    M2 -->|"1st call constructs Singleton"| D1
    P2 --> D1

    RX -->|"recv()"| S4
    S4 -->|"request string"| C1
    C2 -->|"db.method()"| D1
    D3 -->|"result or bool"| C3
    C3 -->|"response string"| S4
    S4 -->|"send()"| TX

    D4 <-->|"ifstream / ofstream"| VFS
    VFS <--> RDB

```
