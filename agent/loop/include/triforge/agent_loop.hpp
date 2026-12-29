#pragma once
#include "triforge/agent_tools.hpp"
#include "triforge/providers.hpp"
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace triforge::agent {
enum class RunState { Ready, WaitingForModel, Dispatching, Finished, Cancelled, Blocked, Failed, BudgetExhausted };
enum class Disclosure { Goal, OutboundPrompt, ToolArguments, ToolResult, ModelAnswer };
// Trusted host callback: return false to stop before disclosure/dispatch.
// The host should deny credential material and sensitive project content.
// This callback is never remotely configurable and must not log its input.
using DisclosureGate = std::function<bool(Disclosure,std::string_view)>;
struct RunOptions {
    bool userEnabled = false;           // explicit per-session remote agent opt-in
    std::string model, effort;          // fixed for this run, selected by owner
    std::vector<std::string> allowedTools; // owner-selected from registered tools
    unsigned maxModelTurns = 8;         // 1..16
    unsigned maxToolCalls = 6;          // 0..15
    unsigned outputTokensPerTurn = 2048; // 1..8192, total request cap 32768
    std::size_t maxPromptBytes = 64*1024; // <= 96 KiB
    std::size_t maxToolResultBytes = 8*1024; // <= 16 KiB
};
struct ModelRequest {
    std::uint64_t ticket{};
    std::string model, effort, prompt;
    unsigned outputTokens{};
};
// Worker entry point. The Session (and its key) remains exclusively with the
// trusted provider worker. Neither a model request nor the agent contains a key.
providers::TextResult requestModel(providers::Session&,const providers::Transport&,const ModelRequest&);
// Mobile-friendly state machine. Construct and use exclusively on the editor
// owner thread. Only copies of ModelRequest leave that thread. Tool execution
// occurs synchronously within acceptModelReply on the owner thread.
class AgentRun final {
public:
    AgentRun(Tools&,RunOptions,std::string userGoal,DisclosureGate);
    AgentRun(const AgentRun&)=delete;
    AgentRun& operator=(const AgentRun&)=delete;
    AgentRun(AgentRun&&)=delete;
    AgentRun& operator=(AgentRun&&)=delete;
    std::optional<ModelRequest> nextModelRequest();
    // False means ignored (stale ticket, wrong thread, cancelled/already consumed).
    bool acceptModelReply(std::uint64_t ticket,const providers::TextResult&);
    void cancel();
    RunState state() const;
    const std::string& message() const; // final local answer or safe status
    unsigned modelTurns() const;
    unsigned successfulTools() const;
    unsigned successfulEdits() const;
private:
    const std::thread::id owner_;
    Tools& tools_;
    RunOptions options_;
    DisclosureGate gate_;
    RunState state_=RunState::Blocked;
    std::string goal_, catalog_, history_, message_;
    unsigned turns_=0, calls_=0, successes_=0, edits_=0;
    std::uint64_t waitingTicket_=0;
    bool cancelDuringDispatch_=false;
    std::vector<Descriptor> admitted_;
    bool onOwner() const noexcept;
    void assertOwner() const;
    bool disclose(Disclosure,std::string_view);
    void stop(RunState,std::string);
};
} // namespace triforge::agent
