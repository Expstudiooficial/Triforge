#pragma once
#include "triforge/editor_document.hpp"
#include "engine/Physics.h"
#include <cstddef>
#include <string>
namespace triforge::editor {
// Isolated optional editor physics preview, no project contract mutation.
class PhysicsPreview {
public:
    bool start(const Document&,std::string& error);
    bool active() const {return preview_.has_value();}
    bool paused() const {return paused_;}
    void pause(bool p){if(active()){paused_=p;accumulator_=0;}}
    void stop();
    bool advance(double seconds,std::string& error);
    bool singleStep(std::string& error);
    const Document* document() const {return preview_?&*preview_:nullptr;}
    std::size_t steps() const{return steps_;}
    std::size_t dynamicBodies() const{return dynamic_.size();}
    std::size_t contacts() const{return world_.lastStats().contacts;}
private:
    struct Body {EntityId id;engine::Entity runtime;Transform original;};
    bool step(std::string& error);
    engine::Scene scene_;
    engine::PhysicsWorld world_;
    std::optional<Document> preview_;
    std::vector<Body> dynamic_;
    bool paused_=false;
    double accumulator_=0;
    std::size_t steps_=0;
};
}
