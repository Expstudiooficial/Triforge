#pragma once
#ifdef _WIN32
#include "triforge/live_agent_bridge.hpp"
namespace triforge::agent {
class LocalPipe {
public:
    explicit LocalPipe(LiveBridge&);
    ~LocalPipe();
    LocalPipe(const LocalPipe&)=delete;
    LocalPipe& operator=(const LocalPipe&)=delete;
    bool started() const noexcept;
    // Endpoint includes random instance identifier, safe to copy to the local MCP host.
    std::string endpoint() const;
    void stop() noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
// Client-side framing; only accepts a local \\\\.\\pipe\\TriForge-<32 hex> endpoint.
// No TCP, HTTP, remote pipe or arbitrary host file access.
std::string localPipeRequest(const std::string& endpoint,const std::string& request);
}
#endif
