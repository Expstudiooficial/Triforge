#pragma once
#include "triforge/agent_loop.hpp"
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace triforge::mobile {
enum ToolGroups : unsigned { SceneSummary=1, CreatePrimitives=2, Transforms=4, Materials=8, DeleteNew=16 };
// Owner-worker scoped adapter. Only selected group tools can be used, with
// access restricted to this run's new IDs or the explicitly selected entity.
class MobileAgentScope final {
public:
    using Cancelled=std::function<bool()>;
    using Persist=std::function<bool()>;
    MobileAgentScope(editor::Document&,bool userEnabled,agent::Mode,unsigned groups,bool includeSelection,
        std::string model,std::string effort,std::string goal,agent::Tools::Approve,Cancelled,Persist);
    MobileAgentScope(const MobileAgentScope&)=delete;
    MobileAgentScope& operator=(const MobileAgentScope&)=delete;
    std::optional<agent::ModelRequest> next();
    bool accept(std::uint64_t ticket,const providers::TextResult&);
    void cancel();
    agent::RunState state() const;
    std::string message() const;
    unsigned turns() const;
    unsigned tools() const;
    unsigned edits() const;
    std::size_t admittedTools() const {return admitted_.size();}
    const std::string& audit() const {return audit_;}
private:
    editor::Document& doc_;
    Cancelled cancelled_;
    Persist persist_;
    std::set<editor::EntityId> allowedIds_;
    std::vector<std::string> admitted_;
    std::unique_ptr<agent::Tools> tools_;
    std::unique_ptr<agent::AgentRun> run_;
    std::string audit_,status_;
    bool disclosure(agent::Disclosure,std::string_view) const;
    bool stopped() const;
};
}
