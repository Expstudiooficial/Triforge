#pragma once
#include "triforge/editor_document.hpp"
#include "engine/Json.h"
#include <functional>
#include <string>
#include <vector>

namespace triforge::agent {
using Json = engine::Json;
enum class Mode { Ask, Auto, FullPower };
enum class Risk { Read, Edit, Destructive };
struct Descriptor {
    std::string name, description, schema;
    Risk risk;
};
struct Result {
    bool ok;
    std::string text;
};
struct AuditEntry {
    std::string tool;
    bool ok;
    std::string outcome;
};
// Approval is supplied only by the trusted editor host, never by arguments/model.
// Host owns the lifetime of Document and must dispatch on its UI/owner thread.
class Tools {
public:
    using Approve = std::function<bool(const Descriptor&,const Json&)>;
    using Audit = std::function<void(const AuditEntry&)>;
    explicit Tools(editor::Document&, Mode=Mode::Ask, Approve={}, Audit={});
    const std::vector<Descriptor>& list() const noexcept { return descriptors_; }
    Result call(const std::string& name, const Json& args);
    void setMode(Mode m) noexcept { mode_=m; }
private:
    struct Entry {
        Descriptor desc;
        std::function<Result(const Json&)> action;
    };
    void add(Descriptor, std::function<Result(const Json&)>);
    editor::Document& doc_;
    Mode mode_;
    Approve approve_;
    Audit audit_;
    std::vector<Entry> entries_;
    std::vector<Descriptor> descriptors_;
};
std::string jsonString(const std::string&);
std::string jsonEncode(const Json&);
bool uniqueKeys(const Json&);
}
