#pragma once
#include "triforge/editor_document.hpp"
#include "triforge/editor_camera.hpp"
#include "triforge/preview_quality.hpp"
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>
namespace triforge::editor {
struct PluginManifest {
    std::string id,name,version;
    std::filesystem::path manifest,library;
    std::uintmax_t librarySize=0;
    std::filesystem::file_time_type libraryTime{};
    bool operator==(const PluginManifest&) const=default;
};
std::optional<PluginManifest> inspectPlugin(const std::filesystem::path&,std::string& error);
struct PluginCommand {std::string qualifiedId,label;};
struct PluginPreviewFrame {
    int width=0,height=0;std::vector<std::uint8_t> rgba;
    std::uint64_t revision=0;double milliseconds=0;
};
class PluginHost {
public:
    explicit PluginHost(Document&);
    ~PluginHost();
    PluginHost(const PluginHost&)=delete;
    PluginHost& operator=(const PluginHost&)=delete;
    bool load(const PluginManifest&,bool explicitlyTrusted,std::string& error);
    bool unloadLast(std::string& error);
    bool invoke(const std::string& qualifiedId,std::string& error);
    std::vector<PluginManifest> plugins() const;
    std::vector<PluginCommand> commands() const;
    const std::string& lastLog() const;
    std::vector<std::string> previewRenderers() const;
    const PluginPreviewFrame* renderPreview(const std::string& provider,const Document& scene,
        int width,int height,const std::optional<OrbitCamera>& camera,const PreviewRenderOptions& options,std::string& error);
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}
