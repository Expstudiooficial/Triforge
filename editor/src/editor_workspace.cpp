#include "triforge/editor_workspace.hpp"
#include "triforge/runtime_export.hpp"
#include "triforge/scene_presets.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include <fstream>
#include <locale>
#include <string>
#include <unordered_map>
#include <vector>

namespace triforge::editor {
namespace {
template<std::size_t N> void setText(std::array<char,N>& buf,const std::string& value){
    std::snprintf(buf.data(),buf.size(),"%s",value.c_str());
}
WidgetBounds bounds(){return {ImGui::GetItemRectMin(),ImGui::GetItemRectMax()};}
std::string lower(std::string value){
    for(char& c:value)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}
const char* typeName(const Entity& e){
    if(e.components.camera)return "Camera";
    if(e.components.light)return "Light";
    if(e.components.mesh)return "Mesh";
    return "Empty";
}
void addEntity(Workspace& w,const char* name,Components c={},Transform t={}){
    const auto id=w.document.create(name,{},t,c);
    if(!id){w.status="Unable to create entity";return;}
    w.status=std::string("Created ")+name;
}
void makeCube(Workspace& w){
    Components c;c.mesh=Mesh{MeshKind::Cube,{}};c.material=Material{};
    addEntity(w,"Cube",c);
}
void section(const char* label){ImGui::Spacing();ImGui::TextColored(ImVec4(.66f,.73f,.84f,1),"%s",label);ImGui::Separator();}
void loadProject(Workspace& w,const std::string& path){
    std::string error;
    if(w.projectFiles.load(w.document,path,error)){
        w.inspectorSource.reset();w.inspectorDraft.reset();w.gizmoDrag.reset();
        w.status="Project loaded";
    }else w.status=error;
}
void saveProject(Workspace& w){
    if(w.draftDirty()){w.status="Apply or reset inspector draft before saving";return;}
    std::string error;
    if(w.projectFiles.save(w.document,w.projectPath.data(),error))w.status="Project saved";
    else w.status=error;
}
void exportAction(Workspace& w){
    std::string error,exportError;
    if(writeProjectFile(w.exportPath.data(),[&](std::ostream& out){return exportRuntimeScene(w.document,"TriForge editor scene",out,exportError);},error))
        w.status=std::any_of(w.document.entities().begin(),w.document.entities().end(),[](const auto& e){return e.components.physics.has_value()||(e.components.material&&hasEmissive(*e.components.material));})?"Runtime v2 scene exported":"Runtime v1 scene exported";
    else w.status=exportError.empty()?error:exportError;
}
void hierarchy(Workspace& w,float width,float height){
    ImGui::BeginChild("Hierarchy",ImVec2(width,height),ImGuiChildFlags_Borders);
    section(w.locale.text("SCENE HIERARCHY"));
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##find",w.locale.text("Filter objects..."),w.search.data(),w.search.size());
    const std::string query=lower(w.search.data());
    std::unordered_map<EntityId,std::vector<const Entity*>> children;
    for(const auto& e:w.document.entities())children[e.parent.value_or(0)].push_back(&e);
    struct Row{const Entity* e;unsigned depth;};
    std::vector<Row> stack;
    if(auto it=children.find(0);it!=children.end())for(auto r=it->second.rbegin();r!=it->second.rend();++r)stack.push_back({*r,0});
    std::optional<EntityId> reparentId,reparentTarget; bool reparentRequested=false;
    while(!stack.empty()){
        const auto row=stack.back();stack.pop_back();const Entity& e=*row.e;
        if(query.empty()||lower(e.name).find(query)!=std::string::npos){
            const auto stable=std::to_string(e.id);
            ImGui::PushID(stable.c_str());
            const float indent=std::min(row.depth,12u)*12.0f;
            ImGui::Indent(indent);
            auto text=e.name+"  ["+w.locale.text(typeName(e))+"]###entity";
            // Render arbitrary names safely; unique UI IDs do not depend on names.
            if(ImGui::Selectable(text.c_str(),w.document.selection()==e.id))w.document.select(e.id);
            if(ImGui::BeginDragDropSource()){
                ImGui::SetDragDropPayload("TF_ENTITY",&e.id,sizeof(e.id));
                ImGui::TextUnformatted(e.name.c_str());ImGui::EndDragDropSource();
            }
            if(ImGui::BeginDragDropTarget()){
                if(const auto* p=ImGui::AcceptDragDropPayload("TF_ENTITY");p&&p->DataSize==sizeof(EntityId)){
                    EntityId id{};std::memcpy(&id,p->Data,sizeof(id));reparentId=id;reparentTarget=e.id;reparentRequested=true;
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::Unindent(indent);ImGui::PopID();
        }
        if(auto it=children.find(e.id);it!=children.end())for(auto r=it->second.rbegin();r!=it->second.rend();++r)stack.push_back({*r,row.depth+1});
    }
    ImGui::Separator();
    if(ImGui::Selectable(w.locale.label("Drop here to make root").c_str(),false)){
        if(w.document.selection()){reparentId=w.document.selection();reparentTarget={};reparentRequested=true;}
    }
    if(ImGui::BeginDragDropTarget()){
        if(const auto* p=ImGui::AcceptDragDropPayload("TF_ENTITY");p&&p->DataSize==sizeof(EntityId)){
            EntityId id{};std::memcpy(&id,p->Data,sizeof(id));reparentId=id;reparentTarget={};reparentRequested=true;
        }
        ImGui::EndDragDropTarget();
    }
    if(reparentRequested&&reparentId){
        const auto* entity=w.document.find(*reparentId);
        if(entity&&entity->components.physics&&reparentTarget)w.status="Physics requires a root entity";
        else w.status=w.document.reparent(*reparentId,reparentTarget)?"Hierarchy updated":"Invalid parent (cycle prevented)";
    }
    ImGui::EndChild();
}
WidgetBounds inspector(Workspace& w,float width,float height,WorkspaceFrameInfo& info){
    WidgetBounds applyBounds{};
    ImGui::BeginChild("Inspector",ImVec2(width,height),ImGuiChildFlags_Borders);
    section(w.locale.text("INSPECTOR"));
    const auto selected=w.document.selection();
    const auto* entry=selected?w.document.find(*selected):nullptr;
    if(!entry){w.inspectorSource.reset();w.inspectorDraft.reset();ImGui::TextDisabled("%s",w.locale.text("Select an object to inspect."));ImGui::EndChild();return applyBounds;}
    if(!w.inspectorSource||*w.inspectorSource!=*entry){w.inspectorSource=*entry;w.inspectorDraft=*entry;}
    auto& draft=*w.inspectorDraft;
    const auto stable=std::to_string(entry->id);ImGui::PushID(stable.c_str());
    const auto id=entry->id;
    ImGui::BeginChild("InspectorFields",ImVec2(0,-52),ImGuiChildFlags_None);
    ImGui::TextDisabled("%s %llu",w.locale.text("Entity"),static_cast<unsigned long long>(id));
    std::array<char,257> name{};setText(name,draft.name);
    ImGui::SetNextItemWidth(-1);
    if(ImGui::InputText("##name",name.data(),name.size()))draft.name=name.data();
    auto& t=draft.transform;
    section(w.locale.text("TRANSFORM"));
    ImGui::TextDisabled("%s",w.locale.text("Local position / Euler XYZ / scale"));
    auto editVector=[&](const char* label,std::array<double,3>& v){
        ImGui::SetNextItemWidth(-1);
        ImGui::TextUnformatted(w.locale.text(label));
        auto ui=std::string("##")+label;
        return ImGui::InputScalarN(ui.c_str(),ImGuiDataType_Double,v.data(),3,nullptr,nullptr,"%.3f");
    };
    editVector("Position",t.position);
    editVector("Rotation (deg)",t.rotationDegrees);
    editVector("Scale",t.scale);
    auto& c=draft.components;
    auto toggle=[&](const char* label,auto& component){
        bool enabled=component.has_value();if(ImGui::Checkbox(w.locale.label(label).c_str(),&enabled)){if(enabled)component.emplace();else component.reset();}
    };
    section(w.locale.text("COMPONENTS"));
    ImGui::BeginDisabled(entry->parent.has_value());
    bool physicsEnabled=c.physics.has_value();
    if(ImGui::Checkbox(w.locale.label("Physics body").c_str(),&physicsEnabled)){
        if(physicsEnabled){
            c.physics=Physics{};
            // Convenient initial sizes, explicitly authored world units.
            if(c.mesh&&c.mesh->kind==MeshKind::Plane){auto& p=*c.physics;p.body=BodyKind::Static;p.halfExtents={std::max(.01,std::abs(t.scale[0])*.5),.05,std::max(.01,std::abs(t.scale[2])*.5)};p.offset={0,-.05,0};}
            else if(c.mesh&&c.mesh->kind==MeshKind::Sphere){c.physics->collider=ColliderKind::Sphere;c.physics->radius=std::max({.01,std::abs(t.scale[0])*.5,std::abs(t.scale[1])*.5,std::abs(t.scale[2])*.5});}
        }else c.physics.reset();
    }
    info.physicsToggle=bounds();ImGui::EndDisabled();
    if(entry->parent)ImGui::TextDisabled("%s",w.locale.text("Physics requires a root entity"));
    if(c.physics){
        auto& p=*c.physics;int body=static_cast<int>(p.body),shape=static_cast<int>(p.collider);
        const char* bodies[]={w.locale.text("Static"),w.locale.text("Dynamic")};
        const char* colliders[]={w.locale.text("Box"),w.locale.text("Sphere"),w.locale.text("Capsule")};
        ImGui::TextUnformatted(w.locale.text("Body type"));ImGui::SetNextItemWidth(-1);
        if(ImGui::Combo("##physicsBody",&body,bodies,2))p.body=static_cast<BodyKind>(body);
        info.physicsBody=bounds();
        auto scalar=[&](const char* label,double& value){ImGui::SetNextItemWidth(125);ImGui::InputDouble(w.locale.label(label).c_str(),&value,0,0,"%.3f");};
        if(p.body==BodyKind::Dynamic)scalar("Mass",p.mass);
        scalar("Restitution",p.restitution);scalar("Friction",p.friction);scalar("Gravity scale",p.gravityScale);
        ImGui::Checkbox(w.locale.label("Use gravity").c_str(),&p.useGravity);
        ImGui::TextUnformatted(w.locale.text("Collider type"));ImGui::SetNextItemWidth(-1);
        if(ImGui::Combo("##physicsCollider",&shape,colliders,3))p.collider=static_cast<ColliderKind>(shape);
        info.physicsCollider=bounds();
        if(p.collider==ColliderKind::Box)editVector("Half extents (m)",p.halfExtents);
        else {scalar("Radius (m)",p.radius);if(p.collider==ColliderKind::Capsule)scalar("Half height (m)",p.halfHeight);}
        editVector("Collider offset",p.offset);ImGui::Checkbox(w.locale.label("Trigger").c_str(),&p.isTrigger);
        ImGui::TextDisabled("%s",w.locale.text("World-unit collider; rotation/scale not inherited"));
    }
    toggle("Camera",c.camera);
    if(c.camera){
        ImGui::SetNextItemWidth(130);
        ImGui::InputDouble(w.locale.label("FOV").c_str(),&c.camera->fovY,0,0,"%.2f");
        ImGui::SetNextItemWidth(130);
        ImGui::InputDouble(w.locale.label("Near").c_str(),&c.camera->nearPlane,0,0,"%.3f");
        ImGui::SetNextItemWidth(130);
        ImGui::InputDouble(w.locale.label("Far").c_str(),&c.camera->farPlane,0,0,"%.2f");
    }
    toggle("Light",c.light);
    if(c.light){
        int kind=static_cast<int>(c.light->kind);
        const char* labels[]={w.locale.text("Directional"),w.locale.text("Point")};
        ImGui::TextUnformatted(w.locale.text("Light type"));ImGui::SetNextItemWidth(-1);
        if(ImGui::Combo("##Light type",&kind,labels,2)){c.light->kind=static_cast<LightKind>(kind);}
        ImGui::SetNextItemWidth(130);ImGui::InputDouble(w.locale.label("Intensity").c_str(),&c.light->intensity,0,0,"%.2f");
        editVector("Light RGB",c.light->color);
        if(c.light->kind==LightKind::Point){ImGui::SetNextItemWidth(130);ImGui::InputDouble(w.locale.label("Range").c_str(),&c.light->range,0,0,"%.2f");}
    }
    toggle("Mesh",c.mesh);
    if(c.mesh){
        int kind=static_cast<int>(c.mesh->kind);
        const char* labels[]={w.locale.text("Cube"),w.locale.text("Plane"),w.locale.text("Sphere"),w.locale.text("glTF (asset path)")};
        ImGui::TextUnformatted(w.locale.text("Mesh kind"));ImGui::SetNextItemWidth(-1);
        if(ImGui::Combo("##Mesh kind",&kind,labels,4)){
            c.mesh->kind=static_cast<MeshKind>(kind);
            c.mesh->path=kind==static_cast<int>(MeshKind::Gltf)?"assets/mesh.glb":"";
        }
        if(c.mesh->kind==MeshKind::Gltf){
            std::array<char,1025> path{};setText(path,c.mesh->path);
            ImGui::TextUnformatted(w.locale.text("Asset"));ImGui::SetNextItemWidth(-1);
            if(ImGui::InputText("##Asset",path.data(),path.size())){c.mesh->path=path.data();}
            ImGui::TextDisabled("%s",w.locale.text("glTF rendering pending"));
        }
    }
    toggle("Material",c.material);
    if(c.material){
        ImGui::TextUnformatted(w.locale.text("Albedo RGB"));
        float tint[]={float(c.material->albedo[0]),float(c.material->albedo[1]),float(c.material->albedo[2])};
        ImGui::SetNextItemWidth(-1);
        if(ImGui::ColorEdit3("##materialColor",tint,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_DisplayRGB))
            for(unsigned i=0;i<3;++i)c.material->albedo[i]=std::clamp(double(tint[i]),0.,1.);
        ImGui::SetNextItemWidth(130);ImGui::InputDouble(w.locale.label("Roughness").c_str(),&c.material->roughness,0,0,"%.2f");
        ImGui::SetNextItemWidth(130);ImGui::InputDouble(w.locale.label("Metallic").c_str(),&c.material->metallic,0,0,"%.2f");
        editVector("Emissive RGB",c.material->emissive);
        ImGui::SetNextItemWidth(120);ImGui::InputDouble(w.locale.label("Emissive intensity").c_str(),&c.material->emissiveIntensity,0,0,"%.2f");
        ImGui::TextDisabled("%s",w.locale.text("HDR emission uses linear values above 1"));

    }
    ImGui::EndChild();
    ImGui::Separator();
    const bool dirty=draft!=*w.inspectorSource;
    ImGui::BeginDisabled(!dirty);
    if(ImGui::Button(w.locale.label("Apply changes").c_str())){
        if(w.document.updateProperties(id,draft.name,draft.transform,draft.components)){
            w.status="Inspector changes applied (one undo step)";
            w.inspectorSource=draft;
        }else w.status="Invalid name, transform or component values";
    }
    applyBounds=bounds();
    ImGui::SameLine();
    if(ImGui::Button(w.locale.label("Reset draft").c_str()))draft=*w.inspectorSource;
    ImGui::EndDisabled();
    if(dirty)ImGui::TextDisabled("%s",w.locale.text("Unapplied changes"));

    ImGui::PopID();ImGui::EndChild();return applyBounds;
}
WidgetBounds viewport(Workspace& w,float width,float height,WorkspaceFrameInfo& info){
    auto& handles=info.gizmoHandles;bool navigationChanged=false;
    WidgetBounds imageBounds{};
    ImGui::BeginChild("Viewport",ImVec2(width,height),ImGuiChildFlags_Borders,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
    section(w.locale.text("SCENE VIEWPORT"));
    if(w.cameraNavigationAvailable){
        const char* mode=w.editorCamera?"Editor view":"Game camera";
        const std::string modeLabel=std::string(w.locale.text(mode))+"###camera-mode";
        if(ImGui::Button(modeLabel.c_str())){
            if(w.editorCamera)w.editorCamera.reset();else w.editorCamera=OrbitCamera{};
            navigationChanged=true;w.cameraDragButton=-1;
        }
        info.cameraMode=bounds();
        ImGui::SameLine();ImGui::BeginDisabled(!w.editorCamera||!w.document.selection()||!w.viewportFocus);
        if(ImGui::Button(w.locale.label("Focus selection").c_str())&&w.editorCamera&&w.document.selection()&&w.viewportFocus)
            if(auto pivot=w.viewportFocus(*w.document.selection()))navigationChanged=w.editorCamera->focus(*pivot);
        info.focusCamera=bounds();ImGui::EndDisabled();
        ImGui::SameLine();ImGui::BeginDisabled(!w.editorCamera);
        if(ImGui::Button(w.locale.label("Reset view").c_str())){w.editorCamera=OrbitCamera{};navigationChanged=true;}
        info.resetCamera=bounds();ImGui::EndDisabled();
        ImGui::SameLine();ImGui::TextDisabled("?");
        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",w.locale.text("Right drag: orbit | Middle drag: pan | Wheel: zoom"));
        if(w.directAvailable){ImGui::SameLine();ImGui::BeginDisabled(!w.selectedPluginRenderer.empty()||w.previewQuality==PreviewQuality::Ultra);
            if(ImGui::Checkbox(w.locale.label("Direct OpenGL").c_str(),&w.directEnabled))navigationChanged=true;
            info.directToggle=bounds();ImGui::EndDisabled();
        }
    }
    if(w.qualityAvailable){
        const char* names[]={"Draft","Balanced","High","Auto","Ultra"};
        int selected=std::clamp(static_cast<int>(w.previewQuality),0,4);
        ImGui::SetNextItemWidth(125);
        bool open=ImGui::BeginCombo(w.locale.label("Preview quality").c_str(),w.locale.text(names[selected]));
        info.qualityPicker=bounds();
        if(open){
            for(int i=0;i<5;++i){
                if((i==3&&!w.adaptiveAvailable)||(i==4&&!w.ultraAvailable))continue;
                ImGui::BeginDisabled(i==4&&!w.selectedPluginRenderer.empty());
                if(ImGui::Selectable(w.locale.label(names[i]).c_str(),selected==i)){
                    w.previewQuality=static_cast<PreviewQuality>(i);navigationChanged=true;
                }
                info.qualityOptions.push_back(bounds());ImGui::EndDisabled();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();ImGui::SetNextItemWidth(110);
        ImGui::BeginDisabled(w.previewQuality==PreviewQuality::Draft);
        if(ImGui::SliderFloat(w.locale.label("Exposure").c_str(),&w.previewExposure,.2f,2.f,"%.2f"))navigationChanged=true;
        info.exposureSlider=bounds();ImGui::EndDisabled();
        ImGui::SameLine();ImGui::BeginDisabled(w.previewQuality==PreviewQuality::Draft);
        if(ImGui::Button(w.locale.label("Post effects").c_str()))ImGui::OpenPopup(w.locale.label("Preview post-processing").c_str());
        info.postButton=bounds();ImGui::EndDisabled();
        if(ImGui::BeginPopup(w.locale.label("Preview post-processing").c_str())){
            if(ImGui::Checkbox(w.locale.label("Bloom").c_str(),&w.previewPost.bloom))navigationChanged=true;
            info.bloomToggle=bounds();
            if(ImGui::Checkbox(w.locale.label("FXAA").c_str(),&w.previewPost.fxaa))navigationChanged=true;
            info.fxaaToggle=bounds();
            auto effect=[&](const char* label,float& v,float min,float max){ImGui::SetNextItemWidth(130);if(ImGui::SliderFloat(w.locale.label(label).c_str(),&v,min,max,"%.2f"))navigationChanged=true;};
            effect("Bloom threshold",w.previewPost.bloomThreshold,0,10);
            effect("Bloom intensity",w.previewPost.bloomIntensity,0,4);
            effect("Vignette",w.previewPost.vignette,0,1);
            effect("Saturation",w.previewPost.saturation,0,2);
            effect("Contrast",w.previewPost.contrast,0,2);
            if(ImGui::Button(w.locale.label("Reset effects").c_str())){w.previewPost=PostEffects{};navigationChanged=true;}
            ImGui::EndPopup();
        }
        if(w.previewQuality==PreviewQuality::Auto&&w.adaptiveAvailable&&!w.selectedPluginRenderer.empty())
            ImGui::TextDisabled("%s",w.locale.text("Auto paused for plugin renderer"));
        else if(w.previewQuality==PreviewQuality::Auto&&w.adaptiveAvailable){
            ImGui::TextDisabled("%s: %s | %s %.1f ms | %s %.1f ms",
                w.locale.text("Auto tier"),w.locale.text(w.adaptiveTier.c_str()),w.locale.text("Target"),w.adaptiveTargetMs,
                w.locale.text("Average"),w.adaptiveAverageMs);
            if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",w.locale.text("Real rendered frame-loop samples only; idle and cached frames ignored."));
        }
        if(w.previewDiagnostics){
            const auto& d=*w.previewDiagnostics;
            ImGui::TextDisabled("%s %.1f ms | %d x %d | %zu %s | %s",w.locale.text(d.directOpenGl?"Last OpenGL render":"Last CPU render"),
                d.renderMilliseconds,d.width,d.height,d.triangles,w.locale.text("triangles"),
                w.locale.text(d.cacheHit?"Cached":"Rendered"));
            if(d.ultraScale){ImGui::SameLine();ImGui::TextDisabled("Ultra: %dx %s%s",d.ultraScale,d.ultraScale>1?"SSAA":"FXAA",d.ambientOcclusionApplied?" + AO":"");}
            if(d.postApplied){ImGui::SameLine();ImGui::TextDisabled("%s",w.locale.text(d.hdrTarget?"HDR post":"Post without HDR"));}
            if(ImGui::IsItemHovered())ImGui::SetTooltip("%s: %zu | %s: %s",w.locale.text("Drawn entities"),
                d.entities,w.locale.text("Shadows"),w.locale.text(d.shadowsRendered?"Yes":"No"));
        }
    }
    if(w.viewportTexture&&w.viewportTextureSize.x>0&&w.viewportTextureSize.y>0){
        ImGui::TextDisabled("%s",w.viewportLabel.empty()?w.locale.text("Scene frame"):w.locale.text(w.viewportLabel.c_str()));
        auto area=ImGui::GetContentRegionAvail();
        auto scale=std::max(0.01f,std::min(area.x/w.viewportTextureSize.x,area.y/w.viewportTextureSize.y));
        ImVec2 size{w.viewportTextureSize.x*scale,w.viewportTextureSize.y*scale};
        ImGui::SetCursorPosX(ImGui::GetCursorPosX()+std::max(0.f,(area.x-size.x)*.5f));
        ImGui::Image(w.viewportTexture,size,{0,w.viewportFlipY?1.f:0.f},{1,w.viewportFlipY?0.f:1.f});
        imageBounds=bounds();
        const bool hovered=ImGui::IsItemHovered();
        bool clicked=ImGui::IsItemClicked(ImGuiMouseButton_Left);
        if(w.editorCamera&&w.cameraNavigationAvailable){
            auto& io=ImGui::GetIO();
            if(w.cameraDragButton>=0&&!ImGui::IsMouseDown(w.cameraDragButton))w.cameraDragButton=-1;
            if(hovered&&w.cameraDragButton<0&&!w.gizmoDrag){
                if(ImGui::IsMouseClicked(ImGuiMouseButton_Right))w.cameraDragButton=ImGuiMouseButton_Right;
                else if(ImGui::IsMouseClicked(ImGuiMouseButton_Middle))w.cameraDragButton=ImGuiMouseButton_Middle;
            }
            if(w.cameraDragButton>=0){
                clicked=false;
                if(io.MouseDelta.x!=0||io.MouseDelta.y!=0){
                    if(w.cameraDragButton==ImGuiMouseButton_Right)navigationChanged|=w.editorCamera->orbit(io.MouseDelta.x,io.MouseDelta.y);
                    else navigationChanged|=w.editorCamera->pan(io.MouseDelta.x,io.MouseDelta.y,size.y);
                }
            }
            if(hovered&&io.MouseWheel!=0&&!w.gizmoDrag){navigationChanged|=w.editorCamera->zoom(io.MouseWheel);clicked=false;}
        }
        if(navigationChanged||w.cameraDragButton>=0||w.previewActive){clicked=false;w.gizmoDrag.reset();}
        const ImVec2 mouse=ImGui::GetIO().MousePos;
        const double iw=imageBounds.max.x-imageBounds.min.x,ih=imageBounds.max.y-imageBounds.min.y;
        auto map=[&](ViewportPoint p){return ImVec2(imageBounds.min.x+static_cast<float>(p.u*iw),imageBounds.min.y+static_cast<float>(p.v*ih));};
        std::optional<TranslationGizmo> g;
        if(!w.previewActive&&!navigationChanged&&w.cameraDragButton<0&&w.showMoveGizmo&&w.viewportGizmo&&w.document.selection())g=w.viewportGizmo(*w.document.selection());
        if(w.gizmoDrag&&(!g||g->id!=w.gizmoDrag->geometry.id||g->revision!=w.gizmoDrag->geometry.revision||
                         w.transformTool!=w.gizmoDrag->tool||w.snapTransforms!=w.gizmoDrag->snap||
                         std::abs(iw-w.gizmoDrag->imageSize.x)>.5||std::abs(ih-w.gizmoDrag->imageSize.y)>.5||
                         ImGui::IsKeyPressed(ImGuiKey_Escape))){
            w.gizmoDrag.reset();w.status="Gizmo drag cancelled";
        }
        bool gizmoClick=false;
        if(g){
            auto* dl=ImGui::GetWindowDrawList();dl->PushClipRect(imageBounds.min,imageBounds.max,true);
            ImVec2 pivot=map(g->pivot);dl->AddCircleFilled(pivot,4,IM_COL32(232,233,238,255));
            const ImU32 colors[]={IM_COL32(235,90,90,255),IM_COL32(90,212,125,255),IM_COL32(92,151,255,255)};
            const char* names[]={"X","Y","Z"};
            float best=15*15;int hitAxis=-1;
            for(unsigned axis=0;axis<3;++axis){
                if(!g->axes[axis].visible)continue;
                auto unitEnd=map(g->axes[axis].unitEnd);
                float dx=unitEnd.x-pivot.x,dy=unitEnd.y-pivot.y;
                float len=std::sqrt(dx*dx+dy*dy);if(len<3)continue;
                dx/=len;dy/=len;ImVec2 tip{pivot.x+dx*54,pivot.y+dy*54};
                if(tip.x<imageBounds.min.x||tip.y<imageBounds.min.y||tip.x>imageBounds.max.x||tip.y>imageBounds.max.y)continue;
                handles[axis]={{tip.x-7,tip.y-7},{tip.x+7,tip.y+7}};
                float fromX=mouse.x-pivot.x,fromY=mouse.y-pivot.y,along=fromX*dx+fromY*dy;
                float perpendicular=fromX*dy-fromY*dx;
                float distance=perpendicular*perpendicular;
                if(clicked&&along>=13&&along<=65&&distance<best){best=distance;hitAxis=static_cast<int>(axis);}
                dl->AddLine(pivot,tip,colors[axis],3);
                if(w.transformTool==TransformTool::Move)dl->AddTriangleFilled(tip,{tip.x-dx*12-dy*5,tip.y-dy*12+dx*5},{tip.x-dx*12+dy*5,tip.y-dy*12-dx*5},colors[axis]);
                else if(w.transformTool==TransformTool::Rotate)dl->AddCircle(tip,7,colors[axis],20,3);
                else dl->AddRectFilled({tip.x-5,tip.y-5},{tip.x+5,tip.y+5},colors[axis],1);
                dl->AddText(ImVec2(tip.x+7,tip.y-7),colors[axis],names[axis]);
            }
            if(hitAxis>=0&&!w.gizmoDrag){
                const auto* selected=w.document.find(g->id);
                if(selected&&w.draftDirty()){gizmoClick=true;w.status="Apply or reset inspector draft before transforming";}
                else if(selected){w.gizmoDrag=Workspace::GizmoDrag{*g,static_cast<unsigned>(hitAxis),selected->transform,mouse,w.transformTool,w.snapTransforms,{static_cast<float>(iw),static_cast<float>(ih)}};gizmoClick=true;w.status="Dragging transform axis";}
            }
            if(w.gizmoDrag){
                const auto& drag=*w.gizmoDrag;
                const auto next=gizmoTransform(drag.geometry,drag.axis,drag.tool,drag.original,
                    (mouse.x-drag.startMouse.x)/iw,(mouse.y-drag.startMouse.y)/ih,iw,ih,drag.snap);
                if(next){
                    char msg[110];const auto axis=drag.axis;
                    if(drag.tool==TransformTool::Move){
                        auto amount=next->position[axis]-drag.original.position[axis];
                        const auto a=drag.geometry.axes[axis];auto axisEnd=map(a.unitEnd);
                        double depth=drag.geometry.pivotW+amount*(a.unitW-drag.geometry.pivotW);
                        if(depth>drag.geometry.nearPlane){
                            float scale=static_cast<float>(amount*a.unitW/depth);
                            dl->AddCircle({pivot.x+(axisEnd.x-pivot.x)*scale,pivot.y+(axisEnd.y-pivot.y)*scale},8,colors[axis],0,2);
                        }
                        std::snprintf(msg,sizeof(msg),"%s %s: %+.3f m",w.locale.text("Move"),names[axis],amount);
                    }else if(drag.tool==TransformTool::Rotate)
                        std::snprintf(msg,sizeof(msg),"%s %s: %+.1f°",w.locale.text("Rotate"),names[axis],next->rotationDegrees[axis]-drag.original.rotationDegrees[axis]);
                    else std::snprintf(msg,sizeof(msg),"%s %s: %.3fx",w.locale.text("Scale"),names[axis],next->scale[axis]/drag.original.scale[axis]);
                    dl->AddText({imageBounds.min.x+8,imageBounds.min.y+8},colors[axis],msg);
                }
                if(ImGui::IsMouseReleased(ImGuiMouseButton_Left)){
                    auto* current=w.document.find(drag.geometry.id);
                    if(next&&current&&current->transform==drag.original){
                        if(*next==drag.original)w.status="No transform change";
                        else w.status=w.document.setTransform(drag.geometry.id,*next)?"Transform applied (one undo step)":"Invalid transform";
                    }else w.status="Gizmo drag cancelled";
                    w.gizmoDrag.reset();
                }
            }
            dl->PopClipRect();
        }
        if(clicked&&!gizmoClick&&!w.gizmoDrag&&w.viewportPick){
            const auto hit=w.viewportPick((mouse.x-imageBounds.min.x)/iw,(mouse.y-imageBounds.min.y)/ih);
            if(!hit.valid)w.status="Preview not current; selection unchanged";
            else if(w.document.select(hit.entity))w.status=hit.entity?"Selected visible object":"Selection cleared";
            else w.status="Preview entity no longer exists";
        }
    }else{
        w.gizmoDrag.reset();w.cameraDragButton=-1;
        const ImVec2 origin=ImGui::GetCursorScreenPos(),area=ImGui::GetContentRegionAvail();
        ImGui::InvisibleButton("##emptyViewport",ImVec2(std::max(area.x,1.f),std::max(area.y,1.f)));
        auto* dl=ImGui::GetWindowDrawList();
        const ImVec2 end{origin.x+area.x,origin.y+area.y};
        dl->AddRectFilled(origin,end,IM_COL32(23,29,39,255),5);
        // Decorative coordinate grid, explicitly not a rendered scene.
        for(float x=origin.x+20;x<end.x;x+=32)dl->AddLine(ImVec2(x,origin.y),ImVec2(x,end.y),IM_COL32(40,49,60,255));
        for(float y=origin.y+20;y<end.y;y+=32)dl->AddLine(ImVec2(origin.x,y),ImVec2(end.x,y),IM_COL32(40,49,60,255));
        ImVec2 center{origin.x+area.x/2,origin.y+area.y/2};
        const char* msg=w.viewportLabel.empty()?w.locale.text("Renderer connection pending"):w.locale.text(w.viewportLabel.c_str());
        auto size=ImGui::CalcTextSize(msg);
        dl->AddRectFilled({center.x-size.x/2-12,center.y-18},{center.x+size.x/2+12,center.y+18},IM_COL32(18,23,31,255),6);
        dl->AddText({center.x-size.x/2,center.y-size.y/2},IM_COL32(180,198,219,255),msg);
        dl->AddText({origin.x+8,origin.y+8},IM_COL32(112,193,188,255),w.locale.text("Editor layout / no GPU frame"));
    }
    ImGui::EndChild();return imageBounds;
}
}
Workspace::Workspace(){
    setText(projectPath,"scene.tfedit");setText(exportPath,"scene.tfscene.json");
    Components camera;camera.camera=Camera{};Transform ct;ct.position={0,1.6,6};addEntity(*this,"Main Camera",camera,ct);
    Components light;light.light=Light{};Transform lt;lt.position={0,10,0};lt.rotationDegrees={-50,-30,0};addEntity(*this,"Directional Light",light,lt);
    Components cube;cube.mesh=Mesh{MeshKind::Cube,{}};cube.material=Material{{.8,.25,.12},.5,0};Transform transform;transform.position={0,.5,0};transform.rotationDegrees={0,30,0};addEntity(*this,"Cube",cube,transform);
    Components plane;plane.mesh=Mesh{MeshKind::Plane,{}};plane.material=Material{{.28,.3,.32},.9,0};Transform pt;pt.scale={8,1,8};addEntity(*this,"Ground",plane,pt);
    document.select(3);projectFiles.markBaseline(document);status="Sample project loaded";
}
void applyEditorTheme(){
    auto& style=ImGui::GetStyle();ImGui::StyleColorsDark(&style);
    style.WindowRounding=0;style.ChildRounding=6;style.FrameRounding=4;style.GrabRounding=4;
    style.WindowPadding={12,10};style.FramePadding={7,5};style.ItemSpacing={8,6};
    auto& c=style.Colors;
    // Near-black neutral graphite, restrained cool-blue active states.
    c[ImGuiCol_WindowBg]={.025f,.028f,.034f,1};c[ImGuiCol_ChildBg]={.055f,.059f,.068f,1};
    c[ImGuiCol_PopupBg]={.065f,.069f,.078f,1};c[ImGuiCol_Border]={.145f,.15f,.17f,1};
    c[ImGuiCol_FrameBg]={.095f,.102f,.115f,1};c[ImGuiCol_FrameBgHovered]={.14f,.16f,.19f,1};
    c[ImGuiCol_FrameBgActive]={.18f,.21f,.26f,1};
    c[ImGuiCol_Button]={.115f,.125f,.145f,1};c[ImGuiCol_ButtonHovered]={.19f,.24f,.32f,1};c[ImGuiCol_ButtonActive]={.20f,.30f,.47f,1};
    c[ImGuiCol_Header]={.15f,.22f,.33f,1};c[ImGuiCol_HeaderHovered]={.20f,.28f,.42f,1};c[ImGuiCol_HeaderActive]={.23f,.33f,.51f,1};
    c[ImGuiCol_CheckMark]={.47f,.66f,.98f,1};c[ImGuiCol_Text]={.91f,.92f,.94f,1};
    c[ImGuiCol_TextDisabled]={.50f,.53f,.58f,1};c[ImGuiCol_Separator]={.145f,.15f,.17f,1};
    c[ImGuiCol_ScrollbarBg]={.032f,.035f,.04f,1};c[ImGuiCol_ScrollbarGrab]={.19f,.20f,.23f,1};

}
WorkspaceFrameInfo drawEditorWorkspace(Workspace& w){
    WorkspaceFrameInfo info{};
    auto* vp=ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("TriForge Workspace",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::TextColored(ImVec4(.88f,.92f,.98f,1),"TRIFORGE");ImGui::SameLine();ImGui::TextDisabled("Exp_studio");ImGui::SameLine();ImGui::TextDisabled("%s",w.locale.text("Editor"));
    ImGui::SameLine();ImGui::TextDisabled("%zu %s",w.document.entities().size(),w.locale.text("objects"));
    if(w.unsaved()){ImGui::SameLine();ImGui::TextColored(ImVec4(1,.74f,.35f,1),"%s",w.locale.text("Unsaved changes"));}
    auto languages=w.locale.languages();
    std::string currentName=w.locale.current();
    for(const auto& l:languages)if(l.id==w.locale.current())currentName=l.name;
    ImGui::SameLine();ImGui::SetNextItemWidth(155);
    bool languageOpen=ImGui::BeginCombo(w.locale.label("Language").c_str(),currentName.c_str());
    info.languagePicker=bounds();
    if(languageOpen){
        for(const auto& l:languages){
            const auto label=l.name+(l.translated<w.locale.keyCount()?" ("+std::to_string(l.translated)+"/"+std::to_string(w.locale.keyCount())+")":"")+"###language-"+l.id;
            if(ImGui::Selectable(label.c_str(),l.id==w.locale.current()))w.locale.select(l.id);
            info.languageOptions.push_back(bounds());
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if(ImGui::Button(w.locale.label("Updates").c_str()))ImGui::OpenPopup(w.locale.label("Editor updates").c_str());
    info.updatesButton=bounds();
    if(w.updatePrompt){ImGui::OpenPopup(w.locale.label("Editor updates").c_str());w.updatePrompt=false;}
    if(ImGui::BeginPopupModal(w.locale.label("Editor updates").c_str(),nullptr,ImGuiWindowFlags_AlwaysAutoResize)){
        ImGui::Text("%s: %s",w.locale.text("Installed version"),editorVersion);
        const auto& result=w.updateResult;
        const char* status="Update feed not configured";
        switch(result.state){
            case UpdateState::Checking:status="Checking for updates...";break;
            case UpdateState::Current:status="You have the latest version";break;
            case UpdateState::Available:status="Update available";break;
            case UpdateState::Older:status="Installed version is newer; downgrade ignored";break;
            case UpdateState::Error:status="Update check failed";break;
            default:break;
        }
        ImGui::TextUnformatted(w.locale.text(status));
        if(!result.version.empty())ImGui::Text("%s: %s",w.locale.text("Feed version"),result.version.c_str());
        if(!result.notes.empty()){ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+340);ImGui::TextUnformatted(result.notes.c_str());ImGui::PopTextWrapPos();}
        if(!result.error.empty()){ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+340);ImGui::TextUnformatted(result.error.c_str());ImGui::PopTextWrapPos();}
        ImGui::BeginDisabled(!w.checkUpdates||result.state==UpdateState::Checking);
        if(ImGui::Button(w.locale.label("Check for updates").c_str())&&w.checkUpdates)w.checkUpdates();
        info.checkUpdateButton=bounds();ImGui::EndDisabled();
        if(result.state==UpdateState::Available){
            if(result.artifact)ImGui::Text("%s: %s",w.locale.text("Package listed (not verified)"),result.artifact->kind.c_str());
            ImGui::TextUnformatted(w.locale.text("Installation requires a verified signed release package."));
            ImGui::BeginDisabled();ImGui::Button(w.locale.label("Install update").c_str());
            info.installUpdateButton=bounds();ImGui::EndDisabled();
        }
        ImGui::SameLine();
        if(ImGui::Button(w.locale.label("Not now").c_str()))ImGui::CloseCurrentPopup();
        info.dismissUpdateButton=bounds();ImGui::EndPopup();
    }
    ImGui::SameLine();ImGui::BeginDisabled(!w.inspectPluginAction||w.previewActive);
    if(ImGui::Button(w.locale.label("Plugins").c_str()))ImGui::OpenPopup(w.locale.label("Plugin manager").c_str());
    info.pluginButton=bounds();ImGui::EndDisabled();
    if(ImGui::BeginPopupModal(w.locale.label("Plugin manager").c_str(),nullptr,ImGuiWindowFlags_AlwaysAutoResize)){
        ImGui::TextUnformatted(w.locale.text("Native plugins have full application permissions."));
        ImGui::SetNextItemWidth(375);ImGui::InputTextWithHint("##pluginPath",w.locale.text("Local plugin.tfplugin manifest"),w.pluginPath.data(),w.pluginPath.size());
        ImGui::SameLine();if(ImGui::Button(w.locale.label("Inspect plugin").c_str())&&w.inspectPluginAction)w.inspectPluginAction(w.pluginPath.data());
        info.inspectPluginButton=bounds();
        if(w.pluginCandidate){
            const auto& candidate=*w.pluginCandidate;
            ImGui::Separator();ImGui::Text("%s | %s",candidate.name.c_str(),candidate.version.c_str());
            ImGui::TextUnformatted(candidate.id.c_str());
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+420);
            ImGui::TextUnformatted(candidate.library.string().c_str());
            ImGui::TextUnformatted(w.locale.text("Only trust a plugin if you trust its author. Loading runs native code."));
            ImGui::PopTextWrapPos();
            if(ImGui::Button(w.locale.label("Load trusted plugin").c_str())&&w.loadPluginAction)w.loadPluginAction();
            info.trustPluginButton=bounds();
            ImGui::SameLine();if(ImGui::Button(w.locale.label("Cancel").c_str()))w.pluginCandidate.reset();
            info.cancelPluginButton=bounds();
        }
        ImGui::Separator();ImGui::TextUnformatted(w.locale.text("Loaded plugins"));
        for(const auto& plugin:w.activePlugins)ImGui::Text("%s | %s",plugin.name.c_str(),plugin.version.c_str());
        ImGui::BeginDisabled(w.activePlugins.empty());
        if(ImGui::Button(w.locale.label("Unload last plugin").c_str())&&w.unloadPluginAction)w.unloadPluginAction();
        info.unloadPluginButton=bounds();ImGui::EndDisabled();
        ImGui::Separator();ImGui::TextUnformatted(w.locale.text("Preview renderer"));
        if(ImGui::Button(w.locale.label("Built-in renderer").c_str()))w.selectedPluginRenderer.clear();
        info.builtinRendererButton=bounds();
        for(const auto& provider:w.pluginRenderers){
            const auto label=provider+"###"+provider;
            if(ImGui::Selectable(label.c_str(),w.selectedPluginRenderer==provider,ImGuiSelectableFlags_NoAutoClosePopups)){w.selectedPluginRenderer=provider;if(w.previewQuality==PreviewQuality::Ultra)w.previewQuality=PreviewQuality::Balanced;}
            info.pluginRendererButtons.push_back(bounds());
        }
        if(!w.selectedPluginRenderer.empty())ImGui::TextUnformatted(w.locale.text("Plugin preview active; built-in picking and gizmos unavailable."));
        ImGui::Separator();ImGui::TextUnformatted(w.locale.text("Plugin commands"));
        const auto commands=w.pluginCommands; // callbacks may refresh the registry vectors
        for(const auto& command:commands){
            const auto label=command.label+"###"+command.qualifiedId;
            if(ImGui::Button(label.c_str())&&w.invokePluginAction)w.invokePluginAction(command.qualifiedId);
            info.pluginCommandButtons.push_back(bounds());
        }
        if(!w.pluginStatus.empty()){ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+420);ImGui::TextUnformatted(w.pluginStatus.c_str());ImGui::PopTextWrapPos();}
        if(ImGui::Button(w.locale.label("Close").c_str())){w.pluginCandidate.reset();ImGui::CloseCurrentPopup();}
        info.closePluginButton=bounds();ImGui::EndPopup();
    }
    if(w.openAgentPanel){ImGui::SameLine();if(ImGui::Button(w.locale.label("AI / MCP").c_str()))w.openAgentPanel();}
    ImGui::BeginDisabled(w.previewActive);
    if(ImGui::Button(w.locale.label("+ Cube").c_str()))makeCube(w);
    info.addCube=bounds();ImGui::SameLine();
    if(ImGui::Button(w.locale.label("+ Empty").c_str()))addEntity(w,"Empty");
    ImGui::SameLine();ImGui::BeginDisabled(!w.document.canUndo());
    if(ImGui::Button(w.locale.label("Undo").c_str())){w.document.undo();w.status="Undone";}
    info.undo=bounds();ImGui::EndDisabled();ImGui::SameLine();
    ImGui::BeginDisabled(!w.document.canRedo());
    if(ImGui::Button(w.locale.label("Redo").c_str())){w.document.redo();w.status="Redone";}
    ImGui::EndDisabled();ImGui::SameLine();
    ImGui::BeginDisabled(!w.document.selection());
    if(ImGui::Button(w.locale.label("Duplicate").c_str())&&w.document.selection())w.status=w.document.duplicateSubtree(*w.document.selection())?"Duplicated subtree":"Duplicate failed";
    ImGui::SameLine();
    if(ImGui::Button(w.locale.label("Delete").c_str())&&w.document.selection())w.status=w.document.eraseSubtree(*w.document.selection())?"Deleted (undo available)":"Delete failed";
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if(!w.previewActive){
        ImGui::BeginDisabled(!w.previewCommand);
        if(ImGui::Button(w.locale.label("Play").c_str())&&w.previewCommand){
            if(w.draftDirty())w.status="Apply or reset inspector draft before starting preview";
            else {w.gizmoDrag.reset();w.previewCommand(PreviewCommand::Start);}
        }
        info.playPreview=bounds();ImGui::EndDisabled();
        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",w.locale.text("Physics preview: authored bodies, or primitive fallback"));
    }else{
        const char* action=w.previewPaused?"Resume":"Pause";
        const auto label=std::string(w.locale.text(action))+"###pause-preview";
        if(ImGui::Button(label.c_str())&&w.previewCommand)w.previewCommand(PreviewCommand::PauseResume);
        info.pausePreview=bounds();
        ImGui::SameLine();ImGui::BeginDisabled(!w.previewPaused);
        if(ImGui::Button(w.locale.label("Step").c_str())&&w.previewCommand)w.previewCommand(PreviewCommand::Step);
        info.stepPreview=bounds();ImGui::EndDisabled();
        ImGui::SameLine();if(ImGui::Button(w.locale.label("Stop").c_str())&&w.previewCommand)w.previewCommand(PreviewCommand::Stop);
        info.stopPreview=bounds();
    }
    ImGui::SameLine();ImGui::Checkbox(w.locale.label("Gizmos").c_str(),&w.showMoveGizmo);
    const char* tools[]={"Move","Rotate","Scale"};
    for(unsigned i=0;i<3;++i){
        ImGui::SameLine();const bool active=w.transformTool==static_cast<TransformTool>(i);
        if(active)ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(.25f,.40f,.67f,1));
        if(ImGui::Button(w.locale.label(tools[i]).c_str()))w.transformTool=static_cast<TransformTool>(i);
        info.transformTools[i]=bounds();if(active)ImGui::PopStyleColor();
    }
    ImGui::SameLine();ImGui::Checkbox(w.locale.label("Snap").c_str(),&w.snapTransforms);info.snapTool=bounds();
    if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",w.locale.text("Move: 0.25 m | Rotate: 15 deg | Scale: 0.1x"));
    ImGui::Separator();
    auto area=ImGui::GetContentRegionAvail();
    float left=std::clamp(area.x*.20f,160.f,250.f),right=std::clamp(area.x*.25f,230.f,320.f);
    float center=std::max(180.f,area.x-left-right-2*ImGui::GetStyle().ItemSpacing.x);
    float mainH=std::max(200.f,area.y-165.f);
    ImGui::BeginDisabled(w.previewActive);hierarchy(w,left,mainH);ImGui::EndDisabled();
    ImGui::SameLine();info.viewportImage=viewport(w,center,mainH,info);ImGui::SameLine();
    ImGui::BeginDisabled(w.previewActive);info.applyInspector=inspector(w,right,mainH,info);ImGui::EndDisabled();
    ImGui::BeginDisabled(w.previewActive);
    ImGui::BeginChild("FilesAndAssets",ImVec2(0,104),ImGuiChildFlags_Borders);
    ImGui::TextColored(ImVec4(.66f,.73f,.84f,1),"%s",w.locale.text("PROJECT / ASSETS"));
    if(ImGui::Button(w.locale.label("Plane").c_str())){Components c;c.mesh=Mesh{MeshKind::Plane,{}};c.material=Material{};addEntity(w,"Plane",c);}
    ImGui::SameLine();if(ImGui::Button(w.locale.label("Sphere").c_str())){Components c;c.mesh=Mesh{MeshKind::Sphere,{}};c.material=Material{};addEntity(w,"Sphere",c);}
    ImGui::SameLine();if(ImGui::Button(w.locale.label("Camera").c_str())){Components c;c.camera=Camera{};addEntity(w,"Camera",c);}
    ImGui::SameLine();if(ImGui::Button(w.locale.label("Point light").c_str())){Components c;c.light=Light{LightKind::Point};addEntity(w,"Point Light",c);}
    ImGui::SameLine();if(ImGui::Button(w.locale.label("Material Studio").c_str()))ImGui::OpenPopup(w.locale.label("Load Material Studio?").c_str());
    info.materialStudio=bounds();
    if(ImGui::BeginPopupModal(w.locale.label("Load Material Studio?").c_str(),nullptr,ImGuiWindowFlags_AlwaysAutoResize)){
        ImGui::TextUnformatted(w.locale.text(w.unsaved()?"Discard unsaved changes and load Material Studio?":"Replace the current document with Material Studio?"));
        if(ImGui::Button(w.locale.label("Load scene").c_str())){
            w.document=makeMaterialStudio();w.inspectorSource.reset();w.inspectorDraft.reset();
            w.gizmoDrag.reset();w.status="Material Studio loaded (unsaved)";ImGui::CloseCurrentPopup();
        }
        info.loadDemoConfirm=bounds();
        ImGui::SameLine();if(ImGui::Button(w.locale.label("Cancel").c_str()))ImGui::CloseCurrentPopup();
        info.loadDemoCancel=bounds();
        ImGui::EndPopup();
    }
    ImGui::SameLine();if(ImGui::Button(w.locale.label("Neon Studio").c_str()))ImGui::OpenPopup(w.locale.label("Load Neon Studio?").c_str());
    info.neonStudio=bounds();
    if(ImGui::BeginPopupModal(w.locale.label("Load Neon Studio?").c_str(),nullptr,ImGuiWindowFlags_AlwaysAutoResize)){
        ImGui::TextUnformatted(w.locale.text(w.unsaved()?"Discard unsaved changes and load Neon Studio?":"Replace the current document with Neon Studio?"));
        if(ImGui::Button(w.locale.label("Load scene").c_str())){
            w.document=makeNeonStudio();w.inspectorSource.reset();w.inspectorDraft.reset();w.gizmoDrag.reset();
            w.previewQuality=PreviewQuality::Balanced;w.previewPost={};w.previewPost.bloom=true;w.previewPost.fxaa=true;w.previewPost.vignette=.25f;
            if(w.editorCamera){w.editorCamera=OrbitCamera{};w.editorCamera->target={0,1,0};w.editorCamera->yawDegrees=0;w.editorCamera->pitchDegrees=8;w.editorCamera->distance=6;}
            w.status="Neon Studio loaded (unsaved)";ImGui::CloseCurrentPopup();
        }
        info.neonConfirm=bounds();ImGui::SameLine();if(ImGui::Button(w.locale.label("Cancel").c_str()))ImGui::CloseCurrentPopup();
        info.neonCancel=bounds();ImGui::EndPopup();
    }
    ImGui::SetNextItemWidth(230);ImGui::InputText("##project",w.projectPath.data(),w.projectPath.size());ImGui::SameLine();
    if(ImGui::Button(w.locale.label("Save").c_str()))saveProject(w);
    info.saveProject=bounds();
    ImGui::SameLine();if(ImGui::Button(w.locale.label("Load").c_str())){
        if(w.unsaved()){
            w.pendingLoadPath=w.projectPath.data();ImGui::OpenPopup(w.locale.label("Discard unsaved changes?").c_str());
        }else loadProject(w,w.projectPath.data());
    }
    info.loadProject=bounds();
    if(ImGui::BeginPopupModal(w.locale.label("Discard unsaved changes?").c_str(),nullptr,ImGuiWindowFlags_AlwaysAutoResize)){
        ImGui::TextUnformatted(w.locale.text("Loading a project will replace unsaved changes."));
        if(ImGui::Button(w.locale.label("Discard and load").c_str())){loadProject(w,w.pendingLoadPath);w.pendingLoadPath.clear();ImGui::CloseCurrentPopup();}
        info.loadConfirm=bounds();
        ImGui::SameLine();if(ImGui::Button(w.locale.label("Cancel").c_str())){w.pendingLoadPath.clear();ImGui::CloseCurrentPopup();}
        info.loadCancel=bounds();ImGui::EndPopup();
    }
    ImGui::SameLine();ImGui::SetNextItemWidth(230);ImGui::InputText("##export",w.exportPath.data(),w.exportPath.size());ImGui::SameLine();
    if(ImGui::Button(w.locale.label("Export scene").c_str()))exportAction(w);
    info.exportScene=bounds();
    ImGui::EndChild();ImGui::EndDisabled();
    if(w.previewActive)ImGui::TextColored(ImVec4(.46f,.76f,.98f,1),"%s | %s %zu",w.locale.text("Physics preview"),w.locale.text("Steps"),w.previewSteps);
    ImGui::TextDisabled("%s",w.locale.text("CONSOLE"));ImGui::SameLine();ImGui::TextUnformatted(w.locale.text(w.status.c_str()));
    ImGui::End();return info;
}
}
