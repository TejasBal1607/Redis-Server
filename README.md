## 1. Master Architecture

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

## 2. Concurrent Execution Flow (3 Threads + `SIGINT`)

```mermaid
sequenceDiagram
    participant Main as Main Thread
    participant OS as OS Kernel and Disk
    participant Pers as Persistence Thread
    participant W1 as Worker Thread 1 (fd 4)
    participant W2 as Worker Thread 2 (fd 5)
    participant DB as RedisDatabase and db_mutex

    Main->>OS: load dump.my_rdb (Disk to Heap RAM)
    Main->>Main: RedisServer(port) sets globalServer and SIGINT
    Main->>Pers: spawn and detach() (returns immediately)
    Main->>OS: socket, setsockopt, bind, listen(10)

    par Main Thread Accept Loop
        Main->>OS: accept() blocks for Client 1
        OS-->>Main: returns client_socket fd 4
        Main->>W1: spawn Worker Thread 1 (fd 4, 1KB stack buffer)
        Main->>OS: accept() blocks for Client 2
        OS-->>Main: returns client_socket fd 5
        Main->>W2: spawn Worker Thread 2 (fd 5, 1KB stack buffer)
        Main->>OS: accept() waits for next client
    and Worker 1 Loop
        loop While Client 1 Connected
            W1->>OS: memset then recv() blocks on Rx buffer
            OS-->>W1: raw RESP bytes
            W1->>DB: parse, lock db_mutex, purgeExpired, read or write Heap
            DB-->>W1: unlock db_mutex, return RESP reply
            W1->>OS: send() to Tx buffer
        end
        W1->>OS: on bytes 0 or less (EOF), break and close(fd 4)
    and Worker 2 Loop
        loop While Client 2 Connected
            W2->>OS: recv() waits for bytes
            OS-->>W2: raw RESP bytes
            W2->>DB: waits if db_mutex held by W1 or Pers
            DB-->>W2: lock, execute, unlock, return reply
            W2->>OS: send() to Tx buffer
        end
        W2->>OS: on EOF, break and close(fd 5)
    and Background Persistence Loop
        loop Forever (until exit)
            Pers->>Pers: sleep_for(300s) - 0% CPU
            Pers->>DB: dump dump.my_rdb locks db_mutex
            Note over W1,W2: Client threads pause while dump writes disk
            DB->>OS: write K, L, H blocks to Disk
            DB-->>Pers: unlock db_mutex
        end
    end

    Note over Main,DB: Asynchronous Interrupt Path (any instruction)
    OS-->>Main: Ctrl+C delivers SIGINT (signal 2)
    Main->>DB: signalHandler calls shutdown, atomic running = false, dump to Disk
    Main->>OS: close(server_socket) then exit(2)
    Note over Main,Pers: exit(2) kills all threads immediately, bypassing t.join() in run()
```

## 3. Single Request Data Flow & Mutex Gate (`GET city`)

```mermaid
flowchart TD
    A["redis-cli sends GET city<br/>as *2 CRLF $3 CRLF GET CRLF $4 CRLF city CRLF<br/>over TCP port 6379 to NIC"] --> B["OS Kernel TCP Receive Buffer (fd 4)"]
    B --> C["recv(client_socket, buffer, 1023, 0)<br/>copies to Worker Stack buffer and request string"]
    C --> D["cmdHandler.processCommand(request)<br/>calls parseRESPCommand(request)"]
    D --> E{"Starts with * ?"}
    E -->|"Yes"| F["Parse *2, $3 GET, $4 city"]
    E -->|"No"| G["Plain-text istringstream fallback"]
    F --> H["tokens = GET, city"]
    G --> H
    H --> I["Uppercase tokens(0) to GET<br/>Check tokens.size() at least 2<br/>Call db.get(city, value)"]
    I --> J{"Is db_mutex currently held<br/>by another thread?"}
    J -->|"Yes (e.g. dump or Worker 2)"| K["OS puts Worker Thread to sleep<br/>until owner returns and unlocks"]
    K --> J
    J -->|"No (Free)"| L["Worker Thread acquires db_mutex<br/>via std::lock_guard"]
    L --> M["1. purgeExpired() (no lock, avoids self-deadlock)<br/>scans expiry_map and erases expired keys<br/>with it = expiry_map.erase(it)"]
    M --> N["2. kv_data.find(city)"]
    N --> O{"Key found?"}
    O -->|"Yes"| P["Set value = Patiala<br/>return true"]
    O -->|"No"| Q["return false"]
    P --> R["3. Function returns<br/>lock_guard unlocks db_mutex<br/>OS wakes next waiting thread"]
    Q --> R
    R --> S{"Result"}
    S -->|"true"| T["Format Bulk String<br/>$7 CRLF Patiala CRLF"]
    S -->|"false"| U["Format Null Bulk String<br/>$-1 CRLF"]
    T --> V["send() copies bytes to<br/>OS Kernel TCP Send Buffer (fd 4)"]
    U --> V
    V --> W["Kernel packetizes and sends via NIC<br/>redis-cli prints Patiala or (nil)"]
```

*(Note: `CRLF` in the diagram above represents `\r\n`.)*
