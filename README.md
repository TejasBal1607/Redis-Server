# Redis Server in C++17

A multithreaded, in-memory key-value database server built from scratch in C++17 using POSIX TCP sockets, the RESP2 wire protocol, and snapshot-based disk persistence. It accepts connections from the official `redis-cli` client as well as raw TCP tools like `nc` (netcat).

## Overview and Problem Statement

Disk-based relational databases (MySQL, PostgreSQL) excel at durability and complex relational queries, but every read and write carries disk I/O latency. Many backend workloads need microsecond-level access to ephemeral or frequently accessed data rather than complex SQL joins.

This server solves that by keeping data directly in RAM inside hash maps (`std::unordered_map`) and dynamic arrays (`std::vector`), exposed over TCP on port `6379`. Typical real-world use cases for an in-memory store like Redis include:

* **Caching:** Storing hot API responses or computed results to reduce load on primary databases.
* **Session Storage:** Holding fast-expiring user login tokens and session state with TTLs.
* **Rate Limiting:** Tracking per-user request counts inside short time windows.
* **Queues and Leaderboards:** Using lists and keyed structures for lightweight job queues and ordered lookups.

## Core CS Concepts Applied

| Subject | Concept | Where It Lives in This Project |
| :--- | :--- | :--- |
| Computer Networks | TCP byte stream vs. discrete messages, IPv4 sockets, Big-Endian byte order (`htons`), `SO_REUSEADDR` / `TIME_WAIT`, RESP2 framing and deserialization | `src/RedisServer.cpp`, `src/RedisCommandHandler.cpp` |
| Operating Systems | File descriptors (`server_socket` vs. `client_socket`), thread-per-client concurrency, detached background disk I/O thread, `std::mutex` synchronization, `std::atomic<bool>`, `SIGINT` signal handling, monotonic clocks (`steady_clock`) | `src/main.cpp`, `src/RedisServer.cpp`, `src/RedisDatabase.cpp` |
| OOP and Design Patterns | Separation of concerns across `.h` / `.cpp` interfaces, Meyers' Singleton (`getInstance()`), RAII locking (`std::lock_guard`), C-to-C++ callback bridge (`globalServer`) | `include/*.h`, `src/RedisDatabase.cpp`, `src/RedisServer.cpp` |
| DBMS and DSA | RAM-first key-value storage, average O(1) hash-map lookups, list vs. vector tradeoffs, lazy TTL expiration, snapshot persistence (`dump.my_rdb`), STL erase-remove idiom and iterator safety | `src/RedisDatabase.cpp` |

## Project Structure

```text
.
├── include/
│   ├── RedisCommandHandler.h
│   ├── RedisDatabase.h
│   └── RedisServer.h
├── src/
│   ├── main.cpp
│   ├── RedisCommandHandler.cpp
│   ├── RedisDatabase.cpp
│   └── RedisServer.cpp
├── build/
├── dump.my_rdb
└── Makefile
```

* **`src/main.cpp`**: Startup orchestrator. Parses optional CLI port, loads `dump.my_rdb` before accepting connections, constructs `RedisServer`, spawns the detached 300-second persistence thread, and enters `server.run()`.
* **`src/RedisServer.cpp`**: Networking and concurrency engine. Runs `socket() -> setsockopt(SO_REUSEADDR) -> bind() -> listen(10)`, spawns one `std::thread` per accepted client, relays raw strings to `RedisCommandHandler`, and handles `SIGINT` shutdown.
* **`src/RedisCommandHandler.cpp`**: Stateless protocol translator and router. Parses RESP2 arrays (with a plain-text whitespace fallback), normalizes command names, validates arity, catches invalid integer arguments, invokes `RedisDatabase`, and formats RESP2 replies.
* **`src/RedisDatabase.cpp`**: Thread-safe Meyers' Singleton storage engine, lazy TTL manager, and `dump.my_rdb` serializer/deserializer.

## Memory and Hardware Ownership Map

| Component | Location | Shared or Private | Lifetime |
| :--- | :--- | :--- | :--- |
| `port`, `argc`/`argv`, `server` | Main Thread Stack (RAM) | Private to Main Thread | Entire process run |
| `char buffer[1024]`, `tokens`, `request`, `response` | Worker Thread Stack (RAM; string payloads on Heap) | Private per Client Thread | Single loop iteration |
| `globalServer*`, `RedisDatabase instance`, `db_mutex` | Static / Global Data Segment (RAM) | Shared across all threads | First `getInstance()` until exit |
| Entries in `kv_data`, `list_data`, `hash_data`, `expiry_map` | Process Heap (RAM) | Shared (guarded by `db_mutex`) | Until deleted, expired, flushed, or exit |
| `server_socket`, `client_socket`, TCP Rx/Tx buffers | OS Kernel Space (RAM) | Managed via process file descriptors | `server_socket`: full run; `client_socket`: per client |
| `dump.my_rdb` | Disk (SSD / HDD) | Persistent file | Survives restarts |

## Build and Run

### Prerequisites

* Linux or WSL environment
* `g++` with C++17 support and POSIX threads (`-pthread`)
* `make`
* Optional client tools: `redis-cli` or `nc` (netcat)

### Makefile Targets

The project compiles all `src/*.cpp` files into `build/*.o` with `-std=c++17 -Wall -pthread -O2 -Iinclude` and links the executable `my_redis_server`.

```bash
make
make run
make rebuild
make clean
```

### Running on a Custom Port

The default port is `6379`. Pass a port number as the first argument to override it:

```bash
./my_redis_server 6380
```

Press `Ctrl+C` (`SIGINT`) to trigger `shutdown()`, dump the database to `dump.my_rdb`, and close the listening socket.

## Testing and Usage

### With `redis-cli`

```bash
redis-cli -p 6379
```

Example session:

```text
127.0.0.1:6379> PING
PONG
127.0.0.1:6379> SET city Patiala
OK
127.0.0.1:6379> GET city
"Patiala"
127.0.0.1:6379> EXPIRE city 30
OK
127.0.0.1:6379> RPUSH fruits apple banana mango
(integer) 1
127.0.0.1:6379> LGET fruits
1) "apple"
2) "banana"
3) "mango"
127.0.0.1:6379> HMSET user:1 name Tejas role dev
OK
127.0.0.1:6379> HGETALL user:1
1) "role"
2) "dev"
3) "name"
4) "Tejas"
```

### With Raw RESP2 via `nc`

Because typing `\r\n` interactively in `nc` sends literal backslash characters instead of CRLF bytes (`0x0D 0x0A`), use `printf` to send actual raw RESP2 bytes:

```bash
printf '*2\r\n$4\r\nECHO\r\n$5\r\nhello\r\n' | nc -w 1 127.0.0.1 6379
```

### With Plain-Text Fallback via `nc`

Any input that does not start with `*` is tokenized on whitespace using `std::istringstream`:

```bash
nc 127.0.0.1 6379
```

Type commands such as `PING` or `ECHO hello` directly and press Enter.

## Protocol and Supported Commands

### RESP2 Reply Types

| Type | Prefix | Wire Format | Example |
| :--- | :--- | :--- | :--- |
| Simple String | `+` | `+<text>\r\n` | `+PONG\r\n`, `+OK\r\n` |
| Error | `-` | `-Error: <message>\r\n` | `-Error: Unknown command 'FOO'\r\n` |
| Integer | `:` | `:<number>\r\n` | `:1\r\n`, `:0\r\n` |
| Bulk String | `$` | `$<byteLen>\r\n<bytes>\r\n` | `$7\r\nPatiala\r\n` |
| Null Bulk String | `$` | `$-1\r\n` | `$-1\r\n` |
| Array | `*` | `*<count>\r\n` followed by Bulk Strings | `*2\r\n$3\r\nfoo\r\n$3\r\nbar\r\n` |

### Command Reference (30 Commands)

Commands are case-insensitive (`get`, `Get`, and `GET` are normalized to uppercase).

#### Basic and Persistence

| Command | Arguments | Reply | Notes |
| :--- | :--- | :--- | :--- |
| `PING` | none | Simple String | Returns `+PONG\r\n` |
| `ECHO` | `<message>` | Simple String | Echoes `tokens[1]` |
| `FLUSHALL` | none | Simple String | Clears `kv_data`, `list_data`, and `hash_data` |
| `DUMP` | none | Simple String / Error | Immediately writes snapshot to `dump.my_rdb` |
| `LOAD` | none | Simple String / Error | Replaces in-memory data with contents of `dump.my_rdb` |

#### Key-Value Operations

| Command | Arguments | Reply | Notes |
| :--- | :--- | :--- | :--- |
| `SET` | `<key> <value>` | Simple String | Stores string value in `kv_data` |
| `GET` | `<key>` | Bulk String / Null | Calls `purgeExpired()` before lookup |
| `KEYS` | none | Array | Calls `purgeExpired()`, lists keys across all three stores |
| `TYPE` | `<key>` | Simple String | Returns `string`, `list`, `hash`, or `none` |
| `DEL` | `<key>` | Integer | Removes key from all stores using bitwise `\|=` (no short-circuit) |
| `EXPIRE` | `<key> <seconds>` | Simple String / Error | Stores monotonic deadline in `expiry_map`; validates integer via `try/catch` |
| `RENAME` | `<oldKey> <newKey>` | Simple String / Error | Moves key within its owning store |

#### List Operations

| Command | Arguments | Reply | Notes |
| :--- | :--- | :--- | :--- |
| `LLEN` | `<key>` | Integer | Returns list size, or `-1` if key is missing |
| `LPUSH` | `<key> <val> [val ...]` | Integer | Inserts each value sequentially at index `0`; returns `:1` |
| `RPUSH` | `<key> <val> [val ...]` | Integer | Appends each value at the tail; returns `:1` |
| `LPOP` | `<key>` | Bulk String / Null | Pops and returns first element |
| `RPOP` | `<key>` | Bulk String / Null | Pops and returns last element |
| `LREM` | `<key> <count> <val>` | Integer | `0` removes all (erase-remove), `> 0` removes head-to-tail, `< 0` removes tail-to-head via signed index loop |
| `LINDEX` | `<key> <index>` | Bulk String / Null | Supports negative indices (`-1` is last element) |
| `LSET` | `<key> <index> <val>` | Simple String / Error | Updates element at index; supports negative indices |
| `LGET` | `<key>` | Array | Custom helper returning the entire list as a RESP array (real Redis uses `LRANGE`) |

#### Hash Operations

| Command | Arguments | Reply | Notes |
| :--- | :--- | :--- | :--- |
| `HSET` | `<key> <field> <value>` | Simple String | Sets field in nested hash map |
| `HGET` | `<key> <field>` | Bulk String / Null | Returns field value or `$-1\r\n` |
| `HEXISTS` | `<key> <field>` | Integer | Returns `:1` if field exists, `:0` otherwise |
| `HDEL` | `<key> <field>` | Integer | Returns `:1` if deleted, `:0` otherwise |
| `HKEYS` | `<key>` | Array | Returns all field names |
| `HVALS` | `<key>` | Array | Returns all field values |
| `HGETALL` | `<key>` | Array | Flat array of alternating fields and values (length `2 * map.size()`) |
| `HLEN` | `<key>` | Integer | Returns field count, or `0` if missing |
| `HMSET` | `<key> <f1> <v1> [f2 v2 ...]` | Simple String / Error | Requires at least 4 tokens and an even total token count |

## Persistence Format (`dump.my_rdb`)

Snapshots are written in binary mode (`std::ios::binary`) using a tagged, count-prefixed text format:

```text
K city Patiala
L fruits 2
  apple
  banana
H user:1 2
  name Tejas
  role dev
```

Snapshots are triggered automatically on startup (`load()`), every 300 seconds via the detached persistence thread (`dump()`), on `SIGINT` shutdown (`dump()`), and manually via `DUMP` / `LOAD`.

## Design Decisions and Known Limitations

### Intentional Design Choices

* **Thread-per-client + `std::mutex` vs. Event Loop:** One `std::thread` per client with a shared Singleton and `std::lock_guard` keeps the code straightforward and readable compared to non-blocking `poll()`/`epoll()` state machines, at the cost of per-thread stack memory and lock contention during disk dumps.
* **Monotonic TTL Clock:** `expiry_map` uses `std::chrono::steady_clock` rather than `system_clock` so NTP wall-clock adjustments cannot break expiration deadlines.
* **Private `purgeExpired()` Without Locking:** `std::mutex` is non-recursive, so `purgeExpired()` assumes its public caller already holds `db_mutex` to prevent self-deadlocks.
* **Signed Backward Loop in `LREM` (`count < 0`):** Iterating backward with a signed `int` index avoids `reverse_iterator::base()` off-by-one bugs and iterator invalidation because erasing index `i` does not shift elements at indices `< i`.
* **Hybrid RESP2 Framing:** Reading exact byte lengths (`$<len>\r\n<bytes>\r\n`) avoids delimiter collisions inside payloads.

### Known Limitations and Deviations from Production Redis

* **Single `recv()` / `send()` Call:** Each loop iteration uses one `recv()` into a fixed 1024-byte stack buffer and one `send()`. Commands larger than 1023 bytes or fragmented across TCP packets are not accumulated with `read_full()` / `write_all()` loops.
* **Parser Edge Cases:** `parseRESPCommand()` calls `std::stoi` without `try/catch` and does not reject negative element counts or bulk string lengths.
* **`LGET` Missing Error CRLF:** Calling `LGET` without a key returns `-Error: LGET requires a key` without a trailing `\r\n`, which can leave strict RESP clients waiting for end-of-line.
* **TTL Scope and Scaling:** `purgeExpired()` runs in O(N) over `expiry_map` and is only called in key-value methods (`get`, `keys`, `type`, `del`, `expire`), not in list or hash commands. `rename()` does not migrate TTL entries to `newKey`, and `flushAll()` does not clear `expiry_map` or rewrite `dump.my_rdb`.
* **Snapshot Format Constraints:** Space-delimited `>>` extraction in `load()` breaks when keys, values, or hash fields contain spaces. `expiry_map` is not persisted, an empty line stops loading early, and `line.substr(2)` in the `H` branch assumes lines of at least 2 characters.
* **Signal Handling and Thread Cleanup:** `signalHandler()` performs non-async-signal-safe work (`std::cout`, `dump()`, mutex locking) and calls `exit(signum)` directly, bypassing the `t.join()` loop in `run()`. Finished client `std::thread` objects also remain inside the `threads` vector until server exit.
* **List Complexity and Return Values:** `std::vector` makes `LPUSH` and `LPOP` O(N) rather than O(1) (real Redis uses a quicklist). `LPUSH` and `RPUSH` return `:1` instead of the updated list length, and `LLEN` returns `-1` for missing keys instead of `0`.

## Possible Next Improvements

1. Replace single `recv()`/`send()` calls with buffered `read_full()`/`write_all()` framing loops for arbitrary payload sizes.
2. Swap the thread-per-client model for a single-threaded non-blocking `epoll` event loop (and `io_uring` or a worker thread for disk persistence).
3. Replace `expiry_map` linear scans with an array-encoded min-heap (O(1) next expiry, O(log N) update/delete) and migrate TTLs on `RENAME` and clear them on `FLUSHALL`.
4. Switch `dump.my_rdb` to length-prefixed binary TLV serialization (preserving spaces, newlines, and TTL deadlines) and refactor `processCommand()` into per-command `static` handler functions.
5. Make `SIGINT` handling async-signal-safe by only flipping a `volatile sig_atomic_t` flag and handling shutdown/joining cleanly inside the main loop.

# Architecture and Execution Flowcharts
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
