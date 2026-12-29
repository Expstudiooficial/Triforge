#include "triforge/scene_presets.hpp"
#include <sstream>
#include <stdexcept>
namespace triforge::editor {
Document makeMaterialStudio(){
    Document doc;
    auto add=[&](const std::string& name,Transform t,Components c){
        auto id=doc.create(name,{},t,c);
        if(!id)throw std::runtime_error("Unable to create material studio entity");
        return *id;
    };
    Transform cameraT;cameraT.position={0,2.7,9.0};cameraT.rotationDegrees={-12,0,0};
    Components camera;camera.camera=Camera{42,.1,100};add("Studio camera",cameraT,camera);
    Transform sunT;sunT.position={-3,7,5};sunT.rotationDegrees={-43,-27,0};
    Components sun;sun.light=Light{LightKind::Directional,{1,.94,.84},3.1,10};add("Warm sun",sunT,sun);
    Transform fillT;fillT.position={-4,3,3};
    Components fill;fill.light=Light{LightKind::Point,{.55,.72,1},6.5,11};add("Blue studio fill",fillT,fill);
    Transform rimT;rimT.position={4,2.7,-2.5};
    Components rim;rim.light=Light{LightKind::Point,{1,.68,.38},6.5,10};add("Warm rim",rimT,rim);
    Transform groundT;groundT.scale={15,1,14};
    Components ground;ground.mesh=Mesh{MeshKind::Plane,{}};ground.material=Material{{.07,.09,.13},.9,0};
    add("Slate floor",groundT,ground);
    struct Swatch{const char* name;std::array<double,3> color;double rough,metal;};
    const Swatch materials[]={
        {"Polished gold",{.82,.52,.10},.15,1},
        {"Brushed gold",{.82,.52,.10},.62,1},
        {"Glazed cobalt",{.04,.23,.78},.16,0},
        {"Matte cobalt",{.04,.23,.78},.82,0},
        {"Satin steel",{.63,.69,.76},.34,1}
    };
    EntityId chosen=0;unsigned n=0;
    for(const auto& m:materials){
        const double x=(static_cast<double>(n)-2)*1.5;
        Transform base;base.position={x,.13,0};base.scale={1.30,.26,1.30};
        Components pedestal;pedestal.mesh=Mesh{MeshKind::Cube,{}};pedestal.material=Material{{.085,.10,.13},.78,0};
        add("Pedestal "+std::to_string(n+1),base,pedestal);
        Transform sphere;sphere.position={x,.91,0};sphere.scale={1.3,1.3,1.3};
        Components c;c.mesh=Mesh{MeshKind::Sphere,{}};c.material=Material{m.color,m.rough,m.metal};
        auto id=add(m.name,sphere,c);if(n==2)chosen=id;++n;
    }
    doc.select(chosen);
    // Material preset is a new clean project; creation history is not user-authored.
    std::stringstream serialized;if(!doc.save(serialized))throw std::runtime_error("Studio save failed");
    Document result;std::string error;if(!result.load(serialized,error))throw std::runtime_error(error);
    return result;
}
Document makeNeonStudio(){
    Document doc;
    auto add=[&](const std::string& n,Transform t,Components c){
        auto id=doc.create(n,{},t,c);if(!id)throw std::runtime_error("Unable to create Neon Studio entity");return *id;
    };
    Transform cameraT;cameraT.position={0,1.8,7.2};cameraT.rotationDegrees={-8,0,0};
    Components camera;camera.camera=Camera{50,.1,100};add("Studio camera",cameraT,camera);
    Components key;key.light=Light{LightKind::Directional,{.68,.78,1},.6,10};Transform kt;kt.rotationDegrees={-40,-25,0};add("Cool key",kt,key);
    auto primitive=[&](std::string name,MeshKind kind,std::array<double,3> pos,std::array<double,3> scale,Material material){
        Transform t;t.position=pos;t.scale=scale;Components c;c.mesh=Mesh{kind,{}};c.material=material;return add(name,t,c);
    };
    Material charcoal{{.025,.03,.045},.55,.18};
    primitive("Graphite floor",MeshKind::Plane,{0,0,0},{9,1,9},charcoal);
    primitive("Backdrop",MeshKind::Cube,{0,1.7,-2.4},{9,3.4,.15},charcoal);
    const std::array<double,3> colors[]={{.03,.8,1},{1,.035,.28},{1,.44,.03}};
    const char* names[]={"Cyan emitter","Magenta emitter","Amber emitter"};
    EntityId chosen=0;
    for(int i=0;i<3;++i){
        double x=(i-1)*1.8;
        Material glow{{.04,.04,.05},.35,0,colors[i],4.5};
        Material stand{{.045,.055,.075},.42,.4};
        primitive("Display pedestal "+std::to_string(i+1),MeshKind::Cube,{x,.17,0},{1.25,.34,1.25},stand);
        auto id=primitive(names[i],MeshKind::Sphere,{x,.86,0},{1.1,1.1,1.1},glow);if(i==1)chosen=id;
        primitive("Light strip "+std::to_string(i+1),MeshKind::Cube,{x,.19,.64},{1.0,.07,.07},glow);
        Components fill;fill.light=Light{LightKind::Point,colors[i],2,3};Transform f;f.position={x,1.05,.75};add("Colored fill "+std::to_string(i+1),f,fill);
    }
    doc.select(chosen);auto clean=doc.simulationCopy({});if(!clean)throw std::runtime_error("Unable to clone Neon Studio");return *clean;
}

}
