#pragma once
#include "triforge/agent_tools.hpp"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
namespace triforge::agent {
// The editor thread owns this bridge and its Document. Worker threads submit
// requests, never access Document or permission mode directly.
class LiveBridge {
public:
    using Gate=std::function<std::optional<std::string>(const Descriptor&)>;
    using Changed=std::function<void(const Descriptor&)>;
    LiveBridge(editor::Document&, Mode=Mode::Ask, Tools::Approve={}, Tools::Audit={}, Gate={}, Changed={});
    LiveBridge(const LiveBridge&)=delete;
    LiveBridge& operator=(const LiveBridge&)=delete;
    ~LiveBridge();
    // Request JSON: {"operation":"list"} or {"operation":"call","name":...,"arguments":{}}
    // Reply JSON: {"ok":true|false,"text":...}, where text is result JSON or error.
    // Pending requests expire before execution. Once execution begins, return
    // its actual outcome (including a host approval dialog), never a fake timeout.
    std::string submit(const std::string&,std::chrono::milliseconds pendingTimeout=std::chrono::seconds(5));
    std::size_t pump(std::size_t maxRequests=1);
    void setMode(Mode);
    void stop() noexcept;
private:
    struct Request {
        std::string input,output;
        bool started=false,done=false;
        std::condition_variable changed;
    };
    void requireOwner() const;
    std::string run(const std::string&);
    Tools tools_;Tools::Audit rejectedAudit_;Gate gate_;Changed changed_;
    const std::thread::id owner_;
    std::mutex mutex_;
    std::deque<std::shared_ptr<Request>> waiting_;
    bool stopping_=false;
};
}
