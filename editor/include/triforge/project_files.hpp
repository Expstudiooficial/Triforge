#pragma once
#include "triforge/editor_document.hpp"
#include <filesystem>
#include <functional>
#include <ostream>
#include <string>
namespace triforge::editor {
// Writes to a unique sibling staging directory; replace target only after
// successful serialization and close. No power-loss durability guarantee.
bool writeProjectFile(const std::filesystem::path&, const std::function<bool(std::ostream&)>&, std::string& error);
class ProjectFiles {
public:
    bool dirty(const Document& d) const { return d.entities()!=saved_; }
    void markBaseline(const Document& d) { saved_=d.entities(); }
    bool save(const Document&, const std::filesystem::path&, std::string& error);
    bool load(Document&, const std::filesystem::path&, std::string& error);
private:
    std::vector<Entity> saved_;
};
}
