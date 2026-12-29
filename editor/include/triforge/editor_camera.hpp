#pragma once
#include <array>
namespace triforge::editor {
// Transient editor navigation state; never serialized into the game document.
struct OrbitCamera {
    std::array<double,3> target{0,.5,0};
    double yawDegrees=25,pitchDegrees=18,distance=6.5;
    bool operator==(const OrbitCamera&) const=default;
    bool valid() const;
    std::array<double,3> eye() const;
    bool orbit(double dx,double dy);
    bool pan(double dx,double dy,double viewportHeight);
    bool zoom(double wheel);
    bool focus(const std::array<double,3>& point);
};
}
