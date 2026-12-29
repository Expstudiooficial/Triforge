#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "triforge/editor_document.hpp"
#include "triforge/software_viewport.hpp"
#include "triforge/project_files.hpp"
#include "engine/GlRenderer.h"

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
    const ed::PreviewFrame& frame() const { return activeGles_?glesFrame_:(activeUltra_?ultraFrame_:viewport_.frame()); }
    std::uint64_t frameRevision() const { return displayRevision_; }
    int renderScale() const { return activeGles_?glesScale_:(activeUltra_?ultraScale_:1); }
    const std::string& renderBackend() const { return renderBackend_; }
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
    bool refreshGles(int width,int height,unsigned quality);
    // Worker-owned, runtime EGL pbuffer; reused scene/meshes and context.
    engine::HeadlessWindow glesWindow_{engine::WindowDesc{"TriForge offscreen",1,1}};
    engine::GlRenderer glesRenderer_;
    ed::PreviewFrame glesFrame_;
    std::shared_ptr<engine::SceneLoadResult> glesScene_;
    engine::Entity glesTransient_=engine::kInvalidEntity;
    std::string glesLastScene_;
    ed::OrbitCamera glesLastCamera_;
    unsigned glesQuality_=99;
    int glesScale_=1;
    bool activeGles_=false,glesFailed_=false;
    std::string glesError_,glesBackend_;
    std::string renderBackend_="CPU rasterizer";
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
