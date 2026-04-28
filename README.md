# Concurrent Multithreaded Web Server (C++)

I built a **multithreaded HTTP web server from scratch in C++** to learn how real servers handle concurrency at the OS level.
The server accepts raw TCP connections, parses basic HTTP requests, and serves static files from a `www/` folder.

## What it does (in plain words)

- A client connects (browser / curl / load test tool).
- The **main thread** accepts the socket and drops it into a **thread pool queue**.
- A **worker thread** picks it up, reads the HTTP headers, parses a `GET /path`, and sends the file back.

## Highlights

- **Custom thread pool** using `std::mutex` + `std::condition_variable`
- **POSIX sockets**: `socket`, `bind`, `listen`, `accept`, `recv`, `send`, `close`
- **HTTP parsing**: request line + headers (enough for GET)
- **Static file server** with basic **MIME type** detection
- **Safety**: blocks simple path traversal (`..`)
- **Clean shutdown**: handles `Ctrl + C` (SIGINT / SIGTERM)

## Tech used

C++, POSIX Sockets, Multithreading / Concurrency, Operating Systems

## How to run (Windows → use WSL)

This server uses POSIX APIs, so compile/run it inside **WSL (Ubuntu)**.

### Build

```bash
cd "/mnt/c/Users/hriday verma/OneDrive/Desktop/project2"
sudo apt update
sudo apt install -y build-essential
make -j
```

### Run

```bash
./bin/webserver --port 8080 --root ./www --threads 8
```

Open `http://localhost:8080/`.

## Load testing (optional)

### With ApacheBench

```bash
sudo apt install -y apache2-utils
ab -n 20000 -c 200 http://127.0.0.1:8080/
```

### With wrk

```bash
sudo apt install -y wrk
wrk -t8 -c200 -d15s http://127.0.0.1:8080/
```

## Folder structure

- `src/` → implementation
- `include/` → headers
- `www/` → static files
- `bin/` → compiled binary

