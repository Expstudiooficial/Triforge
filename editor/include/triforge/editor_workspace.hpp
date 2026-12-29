#pragma once
#include "triforge/editor_document.hpp"
#include "triforge/app_updates.hpp"
#include "triforge/plugin_host.hpp"
#include "triforge/editor_camera.hpp"
#include "triforge/preview_quality.hpp"
#include "triforge/project_files.hpp"
#include "triforge/localization.hpp"
#include "triforge/viewport_selection.hpp"
#include <imgui.h>
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace triforge::editor {
enum class PreviewCommand { Start, PauseResume, Step, Stop };
enum class WorkspacePage { Scene, Home, Assets, Settings };
struct Workspace {
    Document document;
    WorkspacePage page=WorkspacePage::Scene;
    std::vector<std::string> recentProjects; // saved project files in app directory plus confirmed save/load paths
    std::array<char,512> newProjectPath{};
    Localization locale;
    UpdateResult updateResult;
    std::function<void()> checkUpdates;
    std::function<void()> openAgentPanel;
    bool updatePrompt=false;
    std::array<char,512> pluginPath{};
    std::optional<PluginManifest> pluginCandidate;
    std::vector<PluginManifest> activePlugins;
    std::vector<PluginCommand> pluginCommands;
    std::vector<std::string> pluginRenderers;
    std::string selectedPluginRenderer;
    std::string pluginStatus;
    std::function<void(const std::string&)> inspectPluginAction,invokePluginAction;
    std::function<void()> loadPluginAction,unloadPluginAction;
    ProjectFiles projectFiles;
    std::string pendingLoadPath;
    bool pendingLoadPrompt=false;
    bool draftDirty() const { return inspectorSource && inspectorDraft && *inspectorSource != *inspectorDraft; }
    bool unsaved() const { return projectFiles.dirty(document) || draftDirty(); }
    std::array<char,256> search{};
    std::array<char,512> projectPath{};
    std::array<char,512> exportPath{};
    std::string status{"Ready"};
    std::optional<Entity> inspectorSource;
    std::optional<Entity> inspectorDraft;
    // The host renderer supplies a real scene texture using its ImGui backend.
    // A null texture explicitly means no render integration yet.
    std::string viewportLabel;
    std::function<ViewportHit(double,double)> viewportPick;
    std::function<std::optional<std::array<double,3>>(EntityId)> viewportFocus;
    bool cameraNavigationAvailable=false;
    bool qualityAvailable=false;
    bool adaptiveAvailable=false;
    bool ultraAvailable=false;
    std::string adaptiveTier="Balanced";
    double adaptiveAverageMs=0,adaptiveTargetMs=1000./30.;
    std::uint64_t adaptiveSamples=0;
    bool directAvailable=false,directEnabled=false,viewportFlipY=false;
    PreviewQuality previewQuality=PreviewQuality::Balanced;
    float previewExposure=.85f;
    PostEffects previewPost;
    std::optional<PreviewDiagnostics> previewDiagnostics;
    std::function<void(PreviewCommand)> previewCommand;
    bool previewActive=false,previewPaused=false;
    std::size_t previewSteps=0;
    std::optional<OrbitCamera> editorCamera;
    int cameraDragButton=-1;
    std::function<std::optional<TranslationGizmo>(EntityId)> viewportGizmo;
    struct GizmoDrag {
        TranslationGizmo geometry;
        unsigned axis=0;
        Transform original;
        ImVec2 startMouse;
        TransformTool tool=TransformTool::Move;
        bool snap=false;
        ImVec2 imageSize;
    };
    std::optional<GizmoDrag> gizmoDrag;
    bool showMoveGizmo=true;
    TransformTool transformTool=TransformTool::Move;
    bool snapTransforms=false;
    ImTextureID viewportTexture{};
    ImVec2 viewportTextureSize{};
    Workspace();
};
struct WidgetBounds { ImVec2 min{},max{}; };
struct WorkspaceFrameInfo { WidgetBounds homePage,scenePage,assetsPage,settingsPage,agentPanelButton,newProjectButton,newProjectConfirm,newProjectCancel; std::vector<WidgetBounds> recentProjectButtons; WidgetBounds resetViewportSettings; WidgetBounds addCube,undo,exportScene,applyInspector,viewportImage,materialStudio,loadDemoConfirm,loadDemoCancel,saveProject,loadProject,loadConfirm,loadCancel; std::array<WidgetBounds,3> gizmoHandles{},transformTools{}; WidgetBounds physicsToggle,physicsBody,physicsCollider,neonStudio,neonConfirm,neonCancel; WidgetBounds snapTool,languagePicker,cameraMode,focusCamera,resetCamera,playPreview,pausePreview,stepPreview,stopPreview; std::vector<WidgetBounds> languageOptions; WidgetBounds qualityPicker,exposureSlider,postButton,bloomToggle,fxaaToggle,directToggle; std::vector<WidgetBounds> qualityOptions; WidgetBounds updatesButton,checkUpdateButton,dismissUpdateButton,installUpdateButton,pluginButton,inspectPluginButton,trustPluginButton,cancelPluginButton,unloadPluginButton,closePluginButton; std::vector<WidgetBounds> pluginCommandButtons,pluginRendererButtons; WidgetBounds builtinRendererButton; };
void applyEditorTheme();
WorkspaceFrameInfo drawEditorWorkspace(Workspace&);
}
