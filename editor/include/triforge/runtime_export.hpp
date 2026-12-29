#pragma once
#include "triforge/editor_document.hpp"
#include <map>
#include <optional>

namespace triforge::editor {
// Emits Muse runtime interchange v1. Validation happens before output.
bool exportRuntimeScene(const Document&, const std::string& sceneName, std::ostream&, std::string& error);
// Compatibility overload for older callers with an explicit external component map.
bool exportRuntimeScene(const Document&, const std::map<EntityId,Components>&,
                        const std::string& sceneName, std::ostream&, std::string& error);
}
