#pragma once

#include <cstdint>
#include <string>

namespace PlayerBar {

    constexpr float HEIGHT = 64.0f;
    constexpr float MARGIN = 12.0f;
    constexpr float DOCK_HEIGHT = 64.0f;

    bool visible();
    bool docked();
    void setDocked(bool value);
    float reserved();
    float top();
    void draw();
    void shield(bool active);

    bool track(const std::string& id, float x, float y, float w, double position, double duration, float buffered,
               double& target, bool blocked);
    void volume(const std::string& id, float right, float centerY, bool blocked);
    std::string clock(double seconds);
    void controls(const std::string& scope, float cx, float cy, bool blocked, uint32_t rest, uint32_t hover);
}
