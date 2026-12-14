#include "HXRuntime/PhysicsWorld.h"

#include "HXCore/Log.h"

#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Geometry/Plane.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <thread>

JPH_SUPPRESS_WARNINGS

namespace hx {

namespace {
using namespace JPH;

constexpr ObjectLayer kNonMoving = 0;
constexpr ObjectLayer kMoving = 1;
constexpr uint kNumLayers = 2;

class BPLayerInterfaceImpl final : public BroadPhaseLayerInterface {
public:
    BPLayerInterfaceImpl() {
        mObjectToBroadPhase[kNonMoving] = BroadPhaseLayer(0);
        mObjectToBroadPhase[kMoving] = BroadPhaseLayer(1);
    }
    uint GetNumBroadPhaseLayers() const override { return kNumLayers; }
    BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer layer) const override {
        return mObjectToBroadPhase[std::min<uint>(layer, kNumLayers - 1)];
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(BroadPhaseLayer layer) const override {
        return layer == BroadPhaseLayer(0) ? "NON_MOVING" : "MOVING";
    }
#endif
private:
    BroadPhaseLayer mObjectToBroadPhase[kNumLayers];
};

class ObjectVsBroadPhaseLayerFilterImpl final : public ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(ObjectLayer objectLayer, BroadPhaseLayer broadPhaseLayer) const override {
        if (objectLayer == kNonMoving) return broadPhaseLayer == BroadPhaseLayer(1);
        return true;
    }
};

class ObjectLayerPairFilterImpl final : public ObjectLayerPairFilter {
public:
    bool ShouldCollide(ObjectLayer a, ObjectLayer b) const override {
        if (a == kNonMoving) return b == kMoving;
        return true;
    }
};

JPH::Vec3 ToJolt(const hx::Vec3& v) { return JPH::Vec3(v.x, v.y, v.z); }
hx::Vec3 FromJolt(const JPH::Vec3& v) { return hx::Vec3{v.GetX(), v.GetY(), v.GetZ()}; }
}

struct PhysicsWorld::Impl {
    std::unique_ptr<TempAllocatorImpl> Temp;
    std::unique_ptr<JobSystemThreadPool> Jobs;
    BPLayerInterfaceImpl BroadPhaseLayers;
    ObjectVsBroadPhaseLayerFilterImpl ObjectVsBroadPhase;
    ObjectLayerPairFilterImpl ObjectPair;
    PhysicsSystem System;
    Ref<CharacterVirtual> Character;
    std::vector<BodyID> Bodies;
    bool Initialized = false;
    bool Registered = false;

    Impl() {
        RegisterDefaultAllocator();
        Factory::sInstance = new Factory();
        RegisterTypes();
        Temp = std::make_unique<TempAllocatorImpl>(10 * 1024 * 1024);
        Jobs = std::make_unique<JobSystemThreadPool>(
            cMaxPhysicsJobs, cMaxPhysicsBarriers, std::max(1u, std::thread::hardware_concurrency() - 1));
        Registered = true;
        System.Init(4096, 0, 4096, 4096, BroadPhaseLayers, ObjectVsBroadPhase, ObjectPair);
        Initialized = true;
    }
    ~Impl() {
        if (Initialized) {
            BodyInterface& interface = System.GetBodyInterface();
            for (BodyID body : Bodies) {
                if (!body.IsInvalid()) {
                    interface.RemoveBody(body);
                    interface.DestroyBody(body);
                }
            }
        }
        if (Registered) {
            UnregisterTypes();
            delete Factory::sInstance;
            Factory::sInstance = nullptr;
            Registered = false;
        }
    }
};

PhysicsWorld::PhysicsWorld() : m_impl(std::make_unique<Impl>()) {}
PhysicsWorld::~PhysicsWorld() = default;

void PhysicsWorld::Reset(Scene& scene) {
    if (!m_impl || !m_impl->Initialized) return;
    BodyInterface& interface = m_impl->System.GetBodyInterface();
    for (BodyID body : m_impl->Bodies) {
        if (!body.IsInvalid()) {
            interface.RemoveBody(body);
            interface.DestroyBody(body);
        }
    }
    m_impl->Bodies.assign(scene.Entities.size(), BodyID());
    for (size_t i = 0; i < scene.Entities.size(); ++i) {
        Entity& entity = scene.Entities[i];
        entity.Velocity = {};
        if (!entity.Collision && !entity.Physics) continue;
        const Vec3 half{std::max(0.01f, std::abs(entity.ColliderSize.x * entity.Scale.x) * 0.5f),
                        std::max(0.01f, std::abs(entity.ColliderSize.y * entity.Scale.y) * 0.5f),
                        std::max(0.01f, std::abs(entity.ColliderSize.z * entity.Scale.z) * 0.5f)};
        BodyCreationSettings settings;
        if (entity.Capsule) {
            const float radius = std::max(0.1f, std::min(half.x, half.z));
            const float halfHeight = std::max(0.05f, half.y - radius);
            settings = BodyCreationSettings(new JPH::CapsuleShape(halfHeight, radius),
                                            RVec3(entity.Position.x, entity.Position.y, entity.Position.z),
                                            Quat::sIdentity(),
                                            entity.Physics ? EMotionType::Dynamic : EMotionType::Static,
                                            entity.Physics ? kMoving : kNonMoving);
        } else {
            settings = BodyCreationSettings(new JPH::BoxShape(ToJolt(half)),
                                            RVec3(entity.Position.x, entity.Position.y, entity.Position.z),
                                            Quat::sIdentity(),
                                            entity.Physics ? EMotionType::Dynamic : EMotionType::Static,
                                            entity.Physics ? kMoving : kNonMoving);
        }
        settings.mAllowSleeping = true;
        settings.mFriction = 0.6f;
        m_impl->Bodies[i] = interface.CreateAndAddBody(settings, EActivation::Activate);
    }
    // Static ground fallback for scenes without a collider.
    BodyCreationSettings ground(new JPH::BoxShape(JPH::Vec3(100.0f, 0.05f, 100.0f)), RVec3(0.0f, -0.1f, 0.0f),
                                 Quat::sIdentity(), EMotionType::Static, kNonMoving);
    interface.CreateAndAddBody(ground, EActivation::DontActivate);
    HX_LOG_MODULE_INFO("Jolt", "物理世界已重置：%zu 个实体", scene.Entities.size());
}

bool PhysicsWorld::Raycast(const Vec3& origin, const Vec3& direction, float maxDistance, Vec3& hit,
                           float& distance) const {
    if (!m_impl || !m_impl->Initialized || maxDistance <= 0.0f) return false;
    const Vec3 normalized = hx::Length(direction) > 1e-6f ? hx::Normalize(direction) : Vec3{0.0f, 0.0f, -1.0f};
    RRayCast ray(RVec3(origin.x, origin.y, origin.z), ToJolt(normalized) * maxDistance);
    RayCastResult result;
    if (!m_impl->System.GetNarrowPhaseQuery().CastRay(ray, result)) return false;
    distance = result.mFraction * maxDistance;
    hit = origin + normalized * distance;
    return true;
}

void PhysicsWorld::UpdateCharacter(const Vec3& position, const Vec3& velocity, const Vec3& gravity,
                                   float deltaSeconds, Vec3& outPosition, bool& grounded) {
    if (!m_impl || !m_impl->Initialized) return;
    if (!m_impl->Character) {
        Ref<CharacterVirtualSettings> settings = new CharacterVirtualSettings();
        settings->mShape = new CapsuleShape(0.6f, 0.35f);
        settings->mMaxSlopeAngle = JPH::DegreesToRadians(45.0f);
        settings->mSupportingVolume = Plane(JPH::Vec3::sAxisY(), -0.35f);
        m_impl->Character = new CharacterVirtual(settings, RVec3(position.x, position.y, position.z),
                                                  Quat::sIdentity(), &m_impl->System);
    }
    m_impl->Character->SetLinearVelocity(ToJolt(velocity));
    CharacterVirtual::ExtendedUpdateSettings updateSettings;
    m_impl->Character->ExtendedUpdate(deltaSeconds, ToJolt(gravity), updateSettings, BroadPhaseLayerFilter(),
                                      ObjectLayerFilter(), BodyFilter(), ShapeFilter(), *m_impl->Temp);
    outPosition = FromJolt(m_impl->Character->GetPosition());
    grounded = m_impl->Character->IsSupported();
}

void PhysicsWorld::Update(Scene& scene, float deltaSeconds) {    if (!m_impl || !m_impl->Initialized || !scene.PhysicsEnabled) return;
    const float dt = std::clamp(deltaSeconds, 0.0f, 0.05f);
    if (dt <= 0.0f) return;
    if (m_impl->Bodies.size() != scene.Entities.size()) Reset(scene);
    m_impl->System.Update(dt, 1, m_impl->Temp.get(), m_impl->Jobs.get());
    BodyInterface& interface = m_impl->System.GetBodyInterface();
    for (size_t i = 0; i < m_impl->Bodies.size() && i < scene.Entities.size(); ++i) {
        const BodyID body = m_impl->Bodies[i];
        if (body.IsInvalid()) continue;
        Entity& entity = scene.Entities[i];
        if (!entity.Physics) continue;
        const RVec3 position = interface.GetPosition(body);
        entity.Position = Vec3{static_cast<float>(position.GetX()), static_cast<float>(position.GetY()),
                               static_cast<float>(position.GetZ())};
    }
}

} // namespace hx
