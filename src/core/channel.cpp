#include "channel.h"

#ifdef _WIN32
#include <windows.h>

#include <chrono>
#endif

namespace nyx {

PipeServer::~PipeServer() { stop(); }

void PipeServer::start(std::string pipePath, LineHandler onLine, VoidHandler onConnect)
{
    if (running_) return;
    pipePath_ = std::move(pipePath);
    onLine_ = std::move(onLine);
    onConnect_ = std::move(onConnect);
    running_ = true;
    thread_ = std::thread(&PipeServer::acceptLoop, this);
}

void PipeServer::stop()
{
    if (!running_.exchange(false)) return;
#ifdef _WIN32
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (listening_) {
            // Unblocks ConnectNamedPipe; the accept loop notices running_ is false.
            CloseHandle(static_cast<HANDLE>(listening_));
            listening_ = nullptr;
        }
    }
#endif
    if (thread_.joinable()) thread_.join();
}

bool PipeServer::send(const std::string& line)
{
#ifdef _WIN32
    std::lock_guard<std::mutex> lock(mutex_);
    if (!conn_) return false;
    if (outbox_.size() >= 1024) return false;  // stalled host: drop rather than grow
    outbox_.push_back(line);
    return true;
#else
    (void)line;
    return false;
#endif
}

void PipeServer::acceptLoop()
{
#ifdef _WIN32
    const std::wstring wpath(pipePath_.begin(), pipePath_.end());
    while (running_) {
        HANDLE h = CreateNamedPipeW(wpath.c_str(), PIPE_ACCESS_DUPLEX,
                                    PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                                    PIPE_UNLIMITED_INSTANCES, 65536, 65536, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            continue;
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!running_) {
                CloseHandle(h);
                break;
            }
            listening_ = h;
        }

        BOOL connected = ConnectNamedPipe(h, nullptr);
        if (!connected && GetLastError() == ERROR_PIPE_CONNECTED) connected = TRUE;

        bool ownsInstance = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ownsInstance = (listening_ == h);
            listening_ = nullptr;
            if (ownsInstance && connected && running_) {
                conn_ = h;
                outbox_.clear();
            } else {
                connected = FALSE;
            }
        }
        if (!connected) {
            if (ownsInstance) CloseHandle(h);
            continue;
        }

        if (onConnect_) onConnect_();

        // Serve the one attached client until it detaches or we are stopped.
        // Never call ReadFile without PeekNamedPipe saying bytes are there.
        std::string buffer;
        bool clientGone = false;
        while (running_ && !clientGone) {
            std::string outgoing;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                while (!outbox_.empty()) {
                    outgoing += outbox_.front();
                    outgoing.push_back('\n');
                    outbox_.pop_front();
                }
            }
            if (!outgoing.empty()) {
                std::size_t offset = 0;
                while (offset < outgoing.size()) {
                    DWORD written = 0;
                    if (!WriteFile(h, outgoing.data() + offset,
                                   static_cast<DWORD>(outgoing.size() - offset), &written, nullptr) ||
                        written == 0) {
                        clientGone = true;
                        break;
                    }
                    offset += written;
                }
                if (clientGone) break;
            }

            DWORD available = 0;
            if (!PeekNamedPipe(h, nullptr, 0, nullptr, &available, nullptr)) {
                clientGone = true;
                break;
            }
            if (available == 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
                continue;
            }

            char chunk[8192];
            DWORD n = 0;
            const DWORD want =
                available < sizeof(chunk) ? available : static_cast<DWORD>(sizeof(chunk));
            if (!ReadFile(h, chunk, want, &n, nullptr) || n == 0) {
                clientGone = true;
                break;
            }
            buffer.append(chunk, n);
            std::size_t pos = 0;
            while ((pos = buffer.find('\n')) != std::string::npos) {
                std::string line = buffer.substr(0, pos);
                buffer.erase(0, pos + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!line.empty() && onLine_) onLine_(line);
            }
            if (buffer.size() > (1u << 20)) buffer.clear();  // runaway client guard
        }

        bool ownsHandle = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (conn_ == h) {
                conn_ = nullptr;
                outbox_.clear();
                ownsHandle = true;
            }
        }
        if (ownsHandle) CloseHandle(h);
    }
#endif
}

}  // namespace nyx
