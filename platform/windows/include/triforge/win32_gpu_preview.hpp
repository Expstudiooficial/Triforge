#pragma once
#include "triforge/direct_viewport.hpp"
#include <memory>
#include <string>
#include <vector>
namespace triforge::platform {
// Offscreen WGL FBO viewport read back for the existing native GDI editor UI.
// A real driver is required; false returns a reason, never a placeholder frame.
// Construct, refresh and destroy on the same Win32 editor owner thread.
class Win32GpuPreview {
public:
    Win32GpuPreview();
    ~Win32GpuPreview();
    Win32GpuPreview(const Win32GpuPreview&)=delete;
    Win32GpuPreview& operator=(const Win32GpuPreview&)=delete;
    bool refresh(const editor::Document&,int,int,const std::optional<editor::OrbitCamera>&,
                 const editor::PreviewRenderOptions&,std::string& error);
    const std::vector<std::uint8_t>& rgba() const noexcept;
    editor::PreviewDiagnostics diagnostics() const noexcept;
    const std::string& driver() const noexcept;
    editor::ViewportHit pick(double,double,std::uint64_t) const;
    std::optional<std::array<double,3>> worldPivot(editor::EntityId,std::uint64_t) const;
    std::optional<editor::TranslationGizmo> gizmo(editor::EntityId,std::uint64_t) const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
