#pragma once
#include "triforge/editor_document.hpp"
#include <string>
#include <string_view>
#include <vector>
namespace triforge::mobile {
namespace ed=triforge::editor;
enum class PluginAction { SpawnPrimitive, ApplyMaterial, TransformDelta, ConfigureLight, ConfigureCamera, ConfigurePhysics, RenameEntity };
struct PluginCommand {
    std::string id,name,description,argumentsJson;
    PluginAction action=PluginAction::SpawnPrimitive;
    std::string entityName;
    ed::Transform transform;
    ed::Components components;
};
struct PluginManifest {
    std::string id,name,release,description;
    std::vector<PluginCommand> commands;
};
struct PluginInspection {
    bool ok=false;
    PluginManifest manifest;
    std::string error;
};
struct PluginResult {
    bool ok=false;
    std::string message;
};
// Pure inspection; no files, code, runtime loading, callbacks or effects.
PluginInspection inspectPluginManifest(std::string_view bytes);
std::string pluginInspectionJson(const PluginInspection&);
// A trusted UI must review the exact manifest bytes and verify enabled state.
// This method never authorizes or toggles trust itself, and performs only one
// bounded, undoable Document operation using validated typed values.
PluginResult invokePluginCommand(ed::Document&,std::string_view manifest,
        std::string_view commandId,bool trustedEnabled);
std::string pluginResultJson(const PluginResult&,bool saved);
}
