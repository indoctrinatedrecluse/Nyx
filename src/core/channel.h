#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace nyx {

// Newline-delimited JSON over a Windows named pipe. One client at a time (the
// theme host); a later client waits until the first one detaches.
//
// All pipe I/O happens on one server thread: it polls the client with
// PeekNamedPipe (so a pending read never blocks a write on the same synchronous
// handle) and drains an outbox that send() fills from the main loop.
class PipeServer {
public:
    using LineHandler = std::function<void(std::string line)>;
    using VoidHandler = std::function<void()>;

    PipeServer() = default;
    ~PipeServer();

    PipeServer(const PipeServer&) = delete;
    PipeServer& operator=(const PipeServer&) = delete;

    // onLine runs on the server thread; onConnect runs on the server thread
    // right after a host attaches (handlers should only flag the main loop).
    void start(std::string pipePath, LineHandler onLine, VoidHandler onConnect);
    void stop();

    // Queues one line for the attached host. Returns false when no host is
    // attached or the outbox is full (the line is dropped).
    bool send(const std::string& line);

private:
    void acceptLoop();

    std::string pipePath_;
    LineHandler onLine_;
    VoidHandler onConnect_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::mutex mutex_;
    void* conn_ = nullptr;       // HANDLE of the attached client, guarded by mutex_
    void* listening_ = nullptr;  // HANDLE currently inside ConnectNamedPipe
    std::deque<std::string> outbox_;
};

}  // namespace nyx
