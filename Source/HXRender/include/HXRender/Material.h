#pragma once

#include "HXCore/Math.h"

#include <string>
#include <vector>

namespace hx {

struct Material {
    std::string Name = "Default";
    Vec4 BaseColor{0.8f, 0.8f, 0.85f, 1.0f};
    float Metallic = 0.0f;
    float Roughness = 0.5f;
    float ToonThreshold = 0.5f;
    bool Toon = false;
};

} // namespace hx
