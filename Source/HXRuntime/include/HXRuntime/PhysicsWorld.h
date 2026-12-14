#pragma once

#include "HXRender/Scene.h"
#include <memory>

namespace hx {

// Lightweight AABB physics for gameplay prototypes. Dynamic entities fall with
// scene gravity and collide with the ground and static collider entities.
class PhysicsWorld {
public:
    PhysicsWorld();
    ~PhysicsWorld();
    void Update(Scene& scene, float deltaSeconds);
    void Reset(Scene& scene);
    bool Raycast(const Vec3& origin, const Vec3& direction, float maxDistance, Vec3& hit,
                 float& distance) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace hx
