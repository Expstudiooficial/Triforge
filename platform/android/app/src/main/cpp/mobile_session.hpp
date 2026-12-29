#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "triforge/editor_document.hpp"
#include "triforge/software_viewport.hpp"
#include "triforge/project_files.hpp"

namespace triforge::mobile {
namespace ed = triforge::editor;
// Calls are serialized by the Android host. Project path is app-private;
// import/export accept bytes, never an externally chosen native file path.
class Session {
public:
    explicit Session(std::filesystem::path workingFile);
    const ed::Document& document() const { return document_; }
    // Trusted native owner-worker only; never exposed as a direct provider tool.
    ed::Document& agentDocument() { return document_; }
    const ed::PreviewFrame& frame() const { return activeUltra_?ultraFrame_:viewport_.frame(); }
    std::uint64_t frameRevision() const { return displayRevision_; }
    int renderScale() const { return activeUltra_?ultraScale_:1; }
    const std::string& status() const { return status_; }
    bool canAutosave() const { return !saveBlocked_; }
    bool select(ed::EntityId id);
    bool pick(double u,double v,std::uint64_t displayedRevision);
    bool orbit(double dx,double dy);
    bool zoom(double wheel);
    bool create(unsigned primitive);
    bool removeSelection();
    bool duplicateSelection();
    bool undo();
    bool redo();
    bool applyTransform(const ed::Transform& t);
    bool rename(std::string name);
    bool save();
    bool preset(unsigned kind);
    bool importProject(std::string_view bytes);
    std::optional<std::string> exportProject();
    bool refresh(int width,int height,unsigned quality);
private:
    bool changed(std::string_view message);
    bool reject(std::string message);
    bool replace(ed::Document candidate, std::string_view message);
    bool quarantineInvalid();
    ed::Document document_;
    ed::SoftwareViewport viewport_;
    ed::OrbitCamera camera_;
    ed::PreviewFrame ultraFrame_;
    std::shared_ptr<engine::SceneLoadResult> ultraScene_;
    std::string ultraLastScene_;
    ed::OrbitCamera ultraLastCamera_;
    std::uint64_t displayRevision_=0;
    bool activeUltra_=false;
    int ultraScale_=1;
    ed::ProjectFiles files_;
    std::filesystem::path workingFile_;
    std::string status_;
    bool saveBlocked_=false;
};
}
