#include "HXEditor/SkeletalEditor.h"

#include "HXCore/BuildConfig.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXRender/SkeletalModel.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <assimp/anim.h>
#include <assimp/cimport.h>
#include <assimp/mesh.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#if HX_PLATFORM_WINDOWS
#include <windows.h>
#include <commdlg.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <numeric>
#include <sstream>
#include <unordered_map>

namespace hx {
namespace {

#if !HX_PLATFORM_WINDOWS
struct HMODULE { int unused = 0; };
#endif

struct AssimpApi {
    HMODULE Module = nullptr;
    const aiScene* (*Import)(const char*, unsigned int) = nullptr;
    void (*Release)(const aiScene*) = nullptr;
    const char* (*Error)() = nullptr;

    ~AssimpApi() { Close(); }

    bool Load() {
#if HX_PLATFORM_WINDOWS
        const std::string exeDir = FileSystem::ExecutableDir();
        std::filesystem::path dir = std::filesystem::path(std::u8string(
            reinterpret_cast<const char8_t*>(exeDir.data()), exeDir.size()));
        for (int i = 0; i < 7; ++i) {
            const std::filesystem::path candidate = dir / "Tools" / "assimp" / "Assimp64.dll";
            std::error_code ec;
            if (std::filesystem::exists(candidate, ec)) {
                Module = LoadLibraryW(candidate.wstring().c_str());
                break;
            }
            const auto parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        if (!Module) {
            Module = LoadLibraryW(L"Assimp64.dll");
        }
        if (!Module) return false;
        Import = reinterpret_cast<const aiScene* (*)(const char*, unsigned int)>(
            GetProcAddress(Module, "aiImportFile"));
        Release = reinterpret_cast<void (*)(const aiScene*)>(GetProcAddress(Module, "aiReleaseImport"));
        Error = reinterpret_cast<const char* (*)()>(GetProcAddress(Module, "aiGetErrorString"));
        return Import && Release;
#else
        return false;
#endif
    }

    void Close() {
#if HX_PLATFORM_WINDOWS
        if (Module) FreeLibrary(Module);
#endif
        Module = nullptr;
        Import = nullptr;
        Release = nullptr;
    }
};

Mat4 FromAi(const aiMatrix4x4& m) {
    Mat4 r;
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row) r.m[c * 4 + row] = m[row][c];
    return r;
}

Vec3 FromAi(const aiVector3D& v) {
    return Vec3{v.x, v.y, v.z};
}

SkelPose Decompose(const aiMatrix4x4& matrix) {
    aiVector3D scaling;
    aiVector3D translation;
    aiQuaternion rotation;
    matrix.Decompose(scaling, rotation, translation);
    SkelPose pose;
    pose.Translation = FromAi(translation);
    pose.Scale = FromAi(scaling);
    const float sinr = 2.0f * (rotation.w * rotation.x + rotation.y * rotation.z);
    const float cosr = 1.0f - 2.0f * (rotation.x * rotation.x + rotation.y * rotation.y);
    const float sinp = 2.0f * (rotation.w * rotation.y - rotation.z * rotation.x);
    const float siny = 2.0f * (rotation.w * rotation.z + rotation.x * rotation.y);
    const float cosy = 1.0f - 2.0f * (rotation.y * rotation.y + rotation.z * rotation.z);
    pose.Rotation.x = Degrees(std::atan2(sinr, cosr));
    pose.Rotation.y = Degrees(std::asin(std::clamp(sinp, -1.0f, 1.0f)));
    pose.Rotation.z = Degrees(std::atan2(siny, cosy));
    return pose;
}

aiVector3D SamplePosition(const aiNodeAnim* channel, double tick) {
    if (!channel || channel->mNumPositionKeys == 0) return aiVector3D(0, 0, 0);
    const aiVectorKey* keys = channel->mPositionKeys;
    if (tick <= keys[0].mTime) return keys[0].mValue;
    for (unsigned i = 1; i < channel->mNumPositionKeys; ++i) {
        if (tick > keys[i].mTime) continue;
        const double span = std::max(1e-6, keys[i].mTime - keys[i - 1].mTime);
        const double t = std::clamp((tick - keys[i - 1].mTime) / span, 0.0, 1.0);
        return keys[i - 1].mValue + (keys[i].mValue - keys[i - 1].mValue) * ai_real(t);
    }
    return keys[channel->mNumPositionKeys - 1].mValue;
}

aiQuaternion SampleRotation(const aiNodeAnim* channel, double tick) {
    if (!channel || channel->mNumRotationKeys == 0) return aiQuaternion();
    const aiQuatKey* keys = channel->mRotationKeys;
    if (tick <= keys[0].mTime) return keys[0].mValue;
    for (unsigned i = 1; i < channel->mNumRotationKeys; ++i) {
        if (tick > keys[i].mTime) continue;
        const double span = std::max(1e-6, keys[i].mTime - keys[i - 1].mTime);
        const double t = std::clamp((tick - keys[i - 1].mTime) / span, 0.0, 1.0);
        aiQuaternion result;
        aiQuaternion::Interpolate(result, keys[i - 1].mValue, keys[i].mValue, ai_real(t));
        return result;
    }
    return keys[channel->mNumRotationKeys - 1].mValue;
}

aiVector3D SampleScale(const aiNodeAnim* channel, double tick) {
    if (!channel || channel->mNumScalingKeys == 0) return aiVector3D(1, 1, 1);
    const aiVectorKey* keys = channel->mScalingKeys;
    if (tick <= keys[0].mTime) return keys[0].mValue;
    for (unsigned i = 1; i < channel->mNumScalingKeys; ++i) {
        if (tick > keys[i].mTime) continue;
        const double span = std::max(1e-6, keys[i].mTime - keys[i - 1].mTime);
        const double t = std::clamp((tick - keys[i - 1].mTime) / span, 0.0, 1.0);
        return keys[i - 1].mValue + (keys[i].mValue - keys[i - 1].mValue) * ai_real(t);
    }
    return keys[channel->mNumScalingKeys - 1].mValue;
}

SkelPose PoseFromAi(const aiVector3D& p, const aiQuaternion& q, const aiVector3D& s) {
    SkelPose pose;
    pose.Translation = FromAi(p);
    pose.Scale = FromAi(s);
    const float sinr = 2.0f * (q.w * q.x + q.y * q.z);
    const float cosr = 1.0f - 2.0f * (q.x * q.x + q.y * q.y);
    const float sinp = 2.0f * (q.w * q.y - q.z * q.x);
    const float siny = 2.0f * (q.w * q.z + q.x * q.y);
    const float cosy = 1.0f - 2.0f * (q.y * q.y + q.z * q.z);
    pose.Rotation.x = Degrees(std::atan2(sinr, cosr));
    pose.Rotation.y = Degrees(std::asin(std::clamp(sinp, -1.0f, 1.0f)));
    pose.Rotation.z = Degrees(std::atan2(siny, cosy));
    return pose;
}

bool PointInTriangle(float px, float py, const ImVec2& a, const ImVec2& b, const ImVec2& c) {
    const float d1 = (px - b.x) * (a.y - b.y) - (a.x - b.x) * (py - b.y);
    const float d2 = (px - c.x) * (b.y - c.y) - (b.x - c.x) * (py - c.y);
    const float d3 = (px - a.x) * (c.y - a.y) - (c.x - a.x) * (py - a.y);
    const bool hasNeg = d1 < 0 || d2 < 0 || d3 < 0;
    const bool hasPos = d1 > 0 || d2 > 0 || d3 > 0;
    return !(hasNeg && hasPos);
}

std::string OpenDialog(const char* filter, const char* title) {
#if HX_PLATFORM_WINDOWS
    wchar_t path[MAX_PATH] = {};
    wchar_t wideFilter[1024] = {};
    MultiByteToWideChar(CP_UTF8, 0, filter, -1, wideFilter, 1024);
    wchar_t wideTitle[256] = {};
    MultiByteToWideChar(CP_UTF8, 0, title, -1, wideTitle, 256);
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrFilter = wideFilter;
    dialog.lpstrFile = path;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrTitle = wideTitle;
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&dialog)) return {};
    char utf8[MAX_PATH * 4] = {};
    WideCharToMultiByte(CP_UTF8, 0, path, -1, utf8, sizeof(utf8), nullptr, nullptr);
    return utf8;
#else
    (void)filter;
    (void)title;
    return {};
#endif
}

std::string SaveDialog(const char* filter, const char* title, const char* defaultExt) {
#if HX_PLATFORM_WINDOWS
    wchar_t path[MAX_PATH] = {};
    wchar_t wideFilter[1024] = {};
    MultiByteToWideChar(CP_UTF8, 0, filter, -1, wideFilter, 1024);
    wchar_t wideTitle[256] = {};
    MultiByteToWideChar(CP_UTF8, 0, title, -1, wideTitle, 256);
    wchar_t wideExt[32] = {};
    MultiByteToWideChar(CP_UTF8, 0, defaultExt, -1, wideExt, 32);
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrFilter = wideFilter;
    dialog.lpstrFile = path;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrTitle = wideTitle;
    dialog.lpstrDefExt = wideExt;
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&dialog)) return {};
    char utf8[MAX_PATH * 4] = {};
    WideCharToMultiByte(CP_UTF8, 0, path, -1, utf8, sizeof(utf8), nullptr, nullptr);
    return utf8;
#else
    (void)filter;
    (void)title;
    (void)defaultExt;
    return {};
#endif
}

} // namespace

SkeletalEditor::SkeletalEditor() {
    NewDemoDocument();
}

void SkeletalEditor::Open() {
    m_visible = true;
}

void SkeletalEditor::OpenMeshEditor() {
    m_visible = true;
    m_meshEditorVisible = true;
}

void SkeletalEditor::OpenAdvancedPage() {
    m_visible = true;
    m_page = 1;
    m_requestedPage = 1;
}

void SkeletalEditor::Toggle() {
    m_visible = !m_visible;
    if (!m_visible) m_meshEditorVisible = false;
}

void SkeletalEditor::SetStatus(const std::string& text) {
    m_status = text;
    HX_LOG_MODULE_INFO("Skeleton", "%s", text.c_str());
}

void SkeletalEditor::EnsureAnimation() {
    if (m_animations.empty()) {
        SkelAnimation animation;
        animation.Name = "Idle";
        animation.Duration = 2.0f;
        m_animations.push_back(animation);
    }
    m_animationIndex = std::clamp(m_animationIndex, 0, static_cast<int>(m_animations.size()) - 1);
    if (m_animations[m_animationIndex].Keys.empty()) {
        SkelKeyframe key;
        key.Time = 0.0f;
        key.Poses = CurrentPoses();
        m_animations[m_animationIndex].Keys.push_back(key);
    }
}

void SkeletalEditor::NewDemoDocument() {
    m_bones.clear();
    m_vertices.clear();
    m_indices.clear();
    m_animations.clear();
    auto add = [&](const std::string& name, int parent, const Vec3& translation) {
        SkelBone bone;
        bone.Name = name;
        bone.Parent = parent;
        bone.Pose.Translation = translation;
        m_bones.push_back(bone);
        return static_cast<int>(m_bones.size()) - 1;
    };
    const int root = add("Root", -1, {0, 0, 0});
    const int hip = add("Hip", root, {0, 1.0f, 0});
    const int spine = add("Spine", hip, {0, 0.55f, 0});
    add("Head", spine, {0, 0.55f, 0});
    add("Arm_L", spine, {0.35f, 0.25f, 0});
    add("Arm_R", spine, {-0.35f, 0.25f, 0});
    // The demo mesh is authored in rest space around Spine's bind position.
    m_bones[static_cast<size_t>(spine)].InverseBind = Mat4::Translation(Vec3{0.0f, -1.55f, 0.0f});
    const float vertices[][3] = {
        {-0.2f, 0.2f, -0.12f}, {0.2f, 0.2f, -0.12f}, {0.2f, 1.55f, -0.12f}, {-0.2f, 1.55f, -0.12f},
        {-0.2f, 0.2f, 0.12f},  {0.2f, 0.2f, 0.12f},  {0.2f, 1.55f, 0.12f},  {-0.2f, 1.55f, 0.12f},
    };
    for (const auto& v : vertices) {
        SkelVertex vertex;
        vertex.Position = Vec3{v[0], v[1], v[2]};
        vertex.Normal = Vec3{0, 0, 1};
        vertex.Bone0 = spine;
        vertex.Weight0 = 1.0f;
        m_vertices.push_back(vertex);
    }
    const uint32_t faces[] = {0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1,
                              1, 5, 6, 1, 6, 2, 2, 6, 7, 2, 7, 3, 3, 7, 4, 3, 4, 0};
    m_indices.assign(std::begin(faces), std::end(faces));
    RecalculateNormals();
    m_animations.clear();
    SkelAnimation animation;
    animation.Name = "Idle";
    animation.Duration = 2.0f;
    SkelKeyframe a;
    a.Time = 0.0f;
    a.Poses = CurrentPoses();
    SkelKeyframe b = a;
    b.Time = 1.0f;
    b.Poses[4].Rotation.z = 25.0f;
    b.Poses[5].Rotation.z = -25.0f;
    SkelKeyframe c = a;
    c.Time = 2.0f;
    animation.Keys = {a, b, c};
    m_animations.push_back(animation);
    m_time = 0.0f;
    m_selectedBone = spine;
    std::snprintf(m_boneName, sizeof(m_boneName), "%s", m_bones[static_cast<size_t>(spine)].Name.c_str());
    m_selectedTriangle = 0;
    m_selectedVertex = 0;
    m_documentPath.clear();
    SetStatus("已创建示例骨架：6 根骨骼、8 个顶点、12 个三角面");
}

std::vector<SkelPose> SkeletalEditor::CurrentPoses() const {
    std::vector<SkelPose> poses;
    poses.reserve(m_bones.size());
    for (const SkelBone& bone : m_bones) poses.push_back(bone.Pose);
    return poses;
}

void SkeletalEditor::ApplyPoseToBones(const std::vector<SkelPose>& poses) {
    for (size_t i = 0; i < m_bones.size() && i < poses.size(); ++i) m_bones[i].Pose = poses[i];
}

void SkeletalEditor::SampleAnimation(float time, std::vector<SkelPose>& poses) const {
    if (m_animations.empty() || m_animations[static_cast<size_t>(m_animationIndex)].Keys.empty()) {
        poses = CurrentPoses();
        return;
    }
    const SkelAnimation& animation = m_animations[static_cast<size_t>(m_animationIndex)];
    const auto& keys = animation.Keys;
    if (time <= keys.front().Time) {
        poses = keys.front().Poses;
        return;
    }
    if (time >= keys.back().Time) {
        poses = keys.back().Poses;
        return;
    }
    for (size_t i = 1; i < keys.size(); ++i) {
        if (time > keys[i].Time) continue;
        const float span = std::max(1e-5f, keys[i].Time - keys[i - 1].Time);
        const float t = std::clamp((time - keys[i - 1].Time) / span, 0.0f, 1.0f);
        poses.resize(m_bones.size());
        for (size_t b = 0; b < m_bones.size(); ++b) {
            if (b >= keys[i - 1].Poses.size() || b >= keys[i].Poses.size()) {
                poses[b] = m_bones[b].Pose;
                continue;
            }
            const SkelPose& a = keys[i - 1].Poses[b];
            const SkelPose& c = keys[i].Poses[b];
            poses[b].Translation = a.Translation + (c.Translation - a.Translation) * t;
            poses[b].Rotation = a.Rotation + (c.Rotation - a.Rotation) * t;
            poses[b].Scale = a.Scale + (c.Scale - a.Scale) * t;
        }
        return;
    }
    poses = keys.back().Poses;
}

void SkeletalEditor::ApplyCurrentAnimation() {
    std::vector<SkelPose> poses;
    SampleAnimation(m_time, poses);
    ApplyPoseToBones(poses);
}

Mat4 SkeletalEditor::BoneWorldMatrix(int index) const {
    if (index < 0 || index >= static_cast<int>(m_bones.size())) return Mat4::Identity();
    const SkelBone& bone = m_bones[static_cast<size_t>(index)];
    const Mat4 local = Mat4::FromTRS(bone.Pose.Translation, bone.Pose.Rotation, bone.Pose.Scale);
    return bone.Parent >= 0 ? BoneWorldMatrix(bone.Parent) * local : local;
}

Vec3 SkeletalEditor::BoneWorldPosition(int index) const {
    return BoneWorldMatrix(index).TransformPoint(Vec3{0, 0, 0});
}

std::vector<Vec3> SkeletalEditor::SkinnedPositions() const {
    std::vector<Mat4> worlds(m_bones.size());
    for (size_t i = 0; i < m_bones.size(); ++i) worlds[i] = BoneWorldMatrix(static_cast<int>(i));
    std::vector<Vec3> positions;
    positions.reserve(m_vertices.size());
    for (const SkelVertex& vertex : m_vertices) {
        const int b0 = std::clamp(vertex.Bone0, 0, std::max(0, static_cast<int>(m_bones.size()) - 1));
        const int b1 = std::clamp(vertex.Bone1, 0, std::max(0, static_cast<int>(m_bones.size()) - 1));
        const Vec3 p0 = worlds.empty() ? vertex.Position
                                       : (worlds[static_cast<size_t>(b0)] * m_bones[static_cast<size_t>(b0)].InverseBind)
                                             .TransformPoint(vertex.Position);
        const Vec3 p1 = worlds.empty() ? vertex.Position
                                       : (worlds[static_cast<size_t>(b1)] * m_bones[static_cast<size_t>(b1)].InverseBind)
                                             .TransformPoint(vertex.Position);
        positions.push_back(p0 * std::max(0.0f, vertex.Weight0) + p1 * std::max(0.0f, vertex.Weight1));
    }
    return positions;
}

Vec3 SkeletalEditor::BoundsCenter() const {
    if (m_vertices.empty()) return Vec3{0, 0, 0};
    Vec3 min = m_vertices[0].Position;
    Vec3 max = min;
    for (const SkelVertex& vertex : m_vertices) {
        min.x = std::min(min.x, vertex.Position.x);
        min.y = std::min(min.y, vertex.Position.y);
        min.z = std::min(min.z, vertex.Position.z);
        max.x = std::max(max.x, vertex.Position.x);
        max.y = std::max(max.y, vertex.Position.y);
        max.z = std::max(max.z, vertex.Position.z);
    }
    return (min + max) * 0.5f;
}

float SkeletalEditor::BoundsRadius() const {
    if (m_vertices.empty()) return 1.0f;
    const Vec3 center = BoundsCenter();
    float radius = 0.2f;
    for (const SkelVertex& vertex : m_vertices) radius = std::max(radius, Length(vertex.Position - center));
    return radius;
}

void SkeletalEditor::RecalculateNormals() {
    for (SkelVertex& vertex : m_vertices) vertex.Normal = {};
    for (size_t i = 0; i + 2 < m_indices.size(); i += 3) {
        const uint32_t a = m_indices[i], b = m_indices[i + 1], c = m_indices[i + 2];
        if (a >= m_vertices.size() || b >= m_vertices.size() || c >= m_vertices.size()) continue;
        const Vec3 normal = Normalize(Cross(m_vertices[b].Position - m_vertices[a].Position,
                                            m_vertices[c].Position - m_vertices[a].Position));
        m_vertices[a].Normal += normal;
        m_vertices[b].Normal += normal;
        m_vertices[c].Normal += normal;
    }
    for (SkelVertex& vertex : m_vertices) {
        if (Length(vertex.Normal) < 1e-5f) vertex.Normal = Vec3{0, 1, 0};
        else vertex.Normal = Normalize(vertex.Normal);
    }
}

int SkeletalEditor::AddBone(const std::string& name, int parent) {
    SkelBone bone;
    bone.Name = name.empty() ? "Bone" : name;
    bone.Parent = parent >= 0 && parent < static_cast<int>(m_bones.size()) ? parent : -1;
    bone.Pose.Translation = bone.Parent >= 0 ? Vec3{0, 0.25f, 0} : Vec3{0, 0, 0};
    m_bones.push_back(bone);
    for (SkelAnimation& animation : m_animations) {
        for (SkelKeyframe& key : animation.Keys) key.Poses.resize(m_bones.size(), SkelPose{});
    }
    return static_cast<int>(m_bones.size()) - 1;
}

void SkeletalEditor::DeleteBone(int index) {
    if (index < 0 || index >= static_cast<int>(m_bones.size()) || m_bones.size() <= 1) return;
    const int parent = m_bones[static_cast<size_t>(index)].Parent;
    for (SkelBone& bone : m_bones) {
        if (bone.Parent == index) bone.Parent = parent;
        if (bone.Parent > index) --bone.Parent;
    }
    for (SkelVertex& vertex : m_vertices) {
        if (vertex.Bone0 == index) vertex.Bone0 = std::max(0, parent);
        else if (vertex.Bone0 > index) --vertex.Bone0;
        if (vertex.Bone1 == index) vertex.Bone1 = std::max(0, parent);
        else if (vertex.Bone1 > index) --vertex.Bone1;
    }
    for (SkelAnimation& animation : m_animations) {
        for (SkelKeyframe& key : animation.Keys) {
            if (index < static_cast<int>(key.Poses.size())) key.Poses.erase(key.Poses.begin() + index);
        }
    }
    m_bones.erase(m_bones.begin() + index);
    m_selectedBone = std::clamp(m_selectedBone, 0, static_cast<int>(m_bones.size()) - 1);
}

void SkeletalEditor::ReparentBone(int index, int parent) {
    if (index < 0 || index >= static_cast<int>(m_bones.size())) return;
    if (parent == index) return;
    int p = parent;
    while (p >= 0 && p < static_cast<int>(m_bones.size())) {
        if (p == index) return;
        p = m_bones[static_cast<size_t>(p)].Parent;
    }
    m_bones[static_cast<size_t>(index)].Parent = parent;
}

void SkeletalEditor::BindSelectedTriangle(int bone) {
    if (m_selectedTriangle < 0 || m_selectedTriangle * 3 + 2 >= static_cast<int>(m_indices.size())) return;
    for (int i = 0; i < 3; ++i) {
        SkelVertex& vertex = m_vertices[m_indices[static_cast<size_t>(m_selectedTriangle * 3 + i)]];
        vertex.Bone0 = std::clamp(bone, 0, static_cast<int>(m_bones.size()) - 1);
        vertex.Weight0 = std::clamp(m_bindWeight, 0.0f, 1.0f);
        vertex.Bone1 = 0;
        vertex.Weight1 = 1.0f - vertex.Weight0;
    }
    SetStatus("已把选中三角面绑定到骨骼：" + (m_bones.empty() ? std::string() : m_bones[static_cast<size_t>(bone)].Name));
}

void SkeletalEditor::SplitSelectedTriangle() {
    if (m_selectedTriangle < 0) return;
    const size_t base = static_cast<size_t>(m_selectedTriangle * 3);
    if (base + 2 >= m_indices.size()) return;
    const uint32_t a = m_indices[base], b = m_indices[base + 1], c = m_indices[base + 2];
    SkelVertex center;
    center.Position = (m_vertices[a].Position + m_vertices[b].Position + m_vertices[c].Position) / 3.0f;
    center.Normal = Normalize(m_vertices[a].Normal + m_vertices[b].Normal + m_vertices[c].Normal);
    center.UV = Vec2{(m_vertices[a].UV.x + m_vertices[b].UV.x + m_vertices[c].UV.x) / 3.0f,
                     (m_vertices[a].UV.y + m_vertices[b].UV.y + m_vertices[c].UV.y) / 3.0f};
    center.Bone0 = m_vertices[a].Bone0;
    center.Bone1 = m_vertices[a].Bone1;
    center.Weight0 = m_vertices[a].Weight0;
    center.Weight1 = m_vertices[a].Weight1;
    const uint32_t centerIndex = static_cast<uint32_t>(m_vertices.size());
    m_vertices.push_back(center);
    m_indices[base] = a;
    m_indices[base + 1] = b;
    m_indices[base + 2] = centerIndex;
    m_indices.insert(m_indices.end(), {b, c, centerIndex, c, a, centerIndex});
    RecalculateNormals();
    SetStatus("已把选中三角面划分为 3 个三角面");
}

void SkeletalEditor::DeleteSelectedTriangle() {
    if (m_selectedTriangle < 0) return;
    const size_t base = static_cast<size_t>(m_selectedTriangle * 3);
    if (base + 2 >= m_indices.size()) return;
    m_indices.erase(m_indices.begin() + static_cast<long>(base), m_indices.begin() + static_cast<long>(base + 3));
    m_selectedTriangle = std::min(m_selectedTriangle, static_cast<int>(m_indices.size() / 3) - 1);
    RecalculateNormals();
}

void SkeletalEditor::FlipSelectedTriangle() {
    if (m_selectedTriangle < 0) return;
    const size_t base = static_cast<size_t>(m_selectedTriangle * 3);
    if (base + 2 >= m_indices.size()) return;
    std::swap(m_indices[base + 1], m_indices[base + 2]);
    RecalculateNormals();
}

void SkeletalEditor::AddKeyframe() {
    EnsureAnimation();
    SkelAnimation& animation = m_animations[static_cast<size_t>(m_animationIndex)];
    for (SkelKeyframe& key : animation.Keys) {
        if (std::abs(key.Time - m_time) < 0.001f) {
            key.Poses = CurrentPoses();
            SetStatus("已覆盖当前时间关键帧");
            return;
        }
    }
    SkelKeyframe key;
    key.Time = m_time;
    key.Poses = CurrentPoses();
    animation.Keys.push_back(key);
    std::sort(animation.Keys.begin(), animation.Keys.end(),
              [](const SkelKeyframe& a, const SkelKeyframe& b) { return a.Time < b.Time; });
    SetStatus("已添加关键帧");
}

void SkeletalEditor::DeleteKeyframeAt(float time) {
    if (m_animations.empty()) return;
    auto& keys = m_animations[static_cast<size_t>(m_animationIndex)].Keys;
    keys.erase(std::remove_if(keys.begin(), keys.end(),
                              [&](const SkelKeyframe& key) { return std::abs(key.Time - time) < 0.001f; }),
               keys.end());
    if (keys.empty()) {
        SkelKeyframe key;
        key.Time = 0.0f;
        key.Poses = CurrentPoses();
        keys.push_back(key);
    }
}

std::string SkeletalEditor::DefaultDocumentPath() const {
    const std::string dir = FileSystem::Join(FileSystem::ExecutableDir(), "SkeletalDocuments");
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(dir.data()), dir.size())), ec);
    return FileSystem::Join(dir, "Skeleton.hxskeledit");
}

void SkeletalEditor::ImportWithDialog(const char* filter, const char* title) {
    const std::string path = OpenDialog(filter, title);
    if (path.empty()) return;
    std::string error;
    if (!LoadBinaryModel(path, error)) SetStatus("导入失败：" + error);
    else SetStatus("已导入：" + path);
}

bool SkeletalEditor::LoadBinaryModel(const std::string& path, std::string& error) {
    error.clear();
    AssimpApi api;
    if (!api.Load()) {
        error = "找不到 Assimp64.dll，请确认 Tools/assimp/Assimp64.dll 存在";
        return false;
    }
    const unsigned flags = aiProcess_Triangulate | aiProcess_JoinIdenticalVertices | aiProcess_GenSmoothNormals;
    const aiScene* scene = api.Import(path.c_str(), flags);
    if (!scene) {
        error = api.Error ? api.Error() : "Assimp 无法读取该模型";
        return false;
    }
    struct ReleaseGuard {
        AssimpApi& Api;
        const aiScene* Scene;
        ~ReleaseGuard() { Api.Release(Scene); }
    } guard{api, scene};

    std::unordered_map<std::string, const aiNode*> nodes;
    std::unordered_map<std::string, std::string> parents;
    std::function<void(const aiNode*, const std::string&)> walk = [&](const aiNode* node, const std::string& parent) {
        if (!node) return;
        const std::string name = node->mName.C_Str();
        nodes[name] = node;
        parents[name] = parent;
        for (unsigned i = 0; i < node->mNumChildren; ++i) walk(node->mChildren[i], name);
    };
    walk(scene->mRootNode, "");

    m_bones.clear();
    m_vertices.clear();
    m_indices.clear();
    m_animations.clear();
    std::unordered_map<std::string, int> boneIndex;
    std::unordered_map<std::string, Mat4> inverseBind;
    std::function<int(const std::string&)> ensureBone = [&](const std::string& name) -> int {
        const auto found = boneIndex.find(name);
        if (found != boneIndex.end()) return found->second;
        const std::string parentName = parents.count(name) ? parents[name] : std::string();
        int parent = -1;
        if (!parentName.empty() && parentName != name && nodes.count(parentName)) parent = ensureBone(parentName);
        SkelBone bone;
        bone.Name = name.empty() ? "Bone" : name;
        bone.Parent = parent;
        const auto nodeIt = nodes.find(name);
        if (nodeIt != nodes.end()) bone.Pose = Decompose(nodeIt->second->mTransformation);
        m_bones.push_back(bone);
        const int index = static_cast<int>(m_bones.size()) - 1;
        boneIndex[name] = index;
        return index;
    };

    for (unsigned mi = 0; mi < scene->mNumMeshes; ++mi) {
        const aiMesh* mesh = scene->mMeshes[mi];
        for (unsigned bi = 0; bi < mesh->mNumBones; ++bi) {
            const aiBone* bone = mesh->mBones[bi];
            const std::string name = bone->mName.C_Str();
            ensureBone(name);
            inverseBind[name] = FromAi(bone->mOffsetMatrix);
        }
    }
    for (const auto& entry : inverseBind) {
        const auto it = boneIndex.find(entry.first);
        if (it != boneIndex.end()) m_bones[static_cast<size_t>(it->second)].InverseBind = entry.second;
    }
    if (m_bones.empty()) {
        SkelBone root;
        root.Name = "Root";
        m_bones.push_back(root);
        boneIndex["Root"] = 0;
    }

    bool hasNormals = true;
    for (unsigned mi = 0; mi < scene->mNumMeshes; ++mi) {
        const aiMesh* mesh = scene->mMeshes[mi];
        const uint32_t offset = static_cast<uint32_t>(m_vertices.size());
        for (unsigned vi = 0; vi < mesh->mNumVertices; ++vi) {
            SkelVertex vertex;
            vertex.Position = FromAi(mesh->mVertices[vi]);
            if (mesh->HasNormals()) vertex.Normal = FromAi(mesh->mNormals[vi]);
            else hasNormals = false;
            if (mesh->HasTextureCoords(0)) vertex.UV = Vec2{mesh->mTextureCoords[0][vi].x, mesh->mTextureCoords[0][vi].y};
            vertex.Bone0 = 0;
            vertex.Bone1 = 0;
            vertex.Weight0 = 1.0f;
            vertex.Weight1 = 0.0f;
            m_vertices.push_back(vertex);
        }
        for (unsigned bi = 0; bi < mesh->mNumBones; ++bi) {
            const aiBone* bone = mesh->mBones[bi];
            const auto found = boneIndex.find(bone->mName.C_Str());
            if (found == boneIndex.end()) continue;
            for (unsigned wi = 0; wi < bone->mNumWeights; ++wi) {
                const aiVertexWeight& weight = bone->mWeights[wi];
                if (weight.mVertexId >= mesh->mNumVertices) continue;
                SkelVertex& vertex = m_vertices[offset + weight.mVertexId];
                if (weight.mWeight > vertex.Weight0) {
                    vertex.Bone1 = vertex.Bone0;
                    vertex.Weight1 = vertex.Weight0;
                    vertex.Bone0 = found->second;
                    vertex.Weight0 = weight.mWeight;
                } else if (weight.mWeight > vertex.Weight1) {
                    vertex.Bone1 = found->second;
                    vertex.Weight1 = weight.mWeight;
                }
            }
        }
        for (unsigned fi = 0; fi < mesh->mNumFaces; ++fi) {
            const aiFace& face = mesh->mFaces[fi];
            if (face.mNumIndices < 3) continue;
            for (unsigned k = 1; k + 1 < face.mNumIndices; ++k) {
                m_indices.push_back(offset + face.mIndices[0]);
                m_indices.push_back(offset + face.mIndices[k]);
                m_indices.push_back(offset + face.mIndices[k + 1]);
            }
        }
    }
    if (m_vertices.empty() || m_indices.empty()) {
        error = "模型没有可编辑的三角网格";
        return false;
    }
    if (!hasNormals) RecalculateNormals();

    for (unsigned ai = 0; ai < scene->mNumAnimations; ++ai) {
        const aiAnimation* source = scene->mAnimations[ai];
        std::unordered_map<std::string, const aiNodeAnim*> channels;
        std::vector<float> times;
        for (unsigned ci = 0; ci < source->mNumChannels; ++ci) {
            const aiNodeAnim* channel = source->mChannels[ci];
            channels[channel->mNodeName.C_Str()] = channel;
            for (unsigned k = 0; k < channel->mNumPositionKeys; ++k)
                times.push_back(static_cast<float>(channel->mPositionKeys[k].mTime));
            for (unsigned k = 0; k < channel->mNumRotationKeys; ++k)
                times.push_back(static_cast<float>(channel->mRotationKeys[k].mTime));
            for (unsigned k = 0; k < channel->mNumScalingKeys; ++k)
                times.push_back(static_cast<float>(channel->mScalingKeys[k].mTime));
        }
        if (times.empty()) continue;
        std::sort(times.begin(), times.end());
        times.erase(std::unique(times.begin(), times.end(),
                                [](float a, float b) { return std::abs(a - b) < 1e-4f; }),
                    times.end());
        if (times.size() > 512) {
            std::vector<float> reduced;
            const float step = static_cast<float>(times.size()) / 512.0f;
            for (int i = 0; i < 512; ++i) reduced.push_back(times[static_cast<size_t>(i * step)]);
            times = std::move(reduced);
        }
        SkelAnimation animation;
        animation.Name = source->mName.C_Str()[0] ? source->mName.C_Str() : "Animation";
        animation.Duration = std::max(0.1f, static_cast<float>(source->mDuration));
        for (float time : times) {
            SkelKeyframe key;
            key.Time = time;
            key.Poses.resize(m_bones.size());
            for (size_t b = 0; b < m_bones.size(); ++b) {
                key.Poses[b] = m_bones[b].Pose;
                const auto found = channels.find(m_bones[b].Name);
                if (found == channels.end()) continue;
                key.Poses[b] = PoseFromAi(SamplePosition(found->second, time),
                                          SampleRotation(found->second, time),
                                          SampleScale(found->second, time));
            }
            animation.Keys.push_back(key);
        }
        m_animations.push_back(animation);
    }
    EnsureAnimation();
    for (size_t i = 0; i < m_vertices.size(); ++i) {
        if (m_vertices[i].Weight0 + m_vertices[i].Weight1 <= 0.0001f) {
            m_vertices[i].Bone0 = 0;
            m_vertices[i].Weight0 = 1.0f;
        }
    }
    m_selectedBone = 0;
    std::snprintf(m_boneName, sizeof(m_boneName), "%s", m_bones.empty() ? "" : m_bones[0].Name.c_str());
    m_selectedTriangle = 0;
    m_selectedVertex = 0;
    m_time = 0.0f;
    m_documentPath.clear();
    SetStatus("已导入骨骼模型：" + std::to_string(m_bones.size()) + " 骨骼 / " +
              std::to_string(m_vertices.size()) + " 顶点 / " + std::to_string(m_indices.size() / 3) + " 三角面");
    return true;
}

bool SkeletalEditor::SaveEditDocument(const std::string& path, std::string& error) {
    error.clear();
    std::ostringstream out;
    out << "HXSkeletalEditor 1\n";
    out << "Bones " << m_bones.size() << "\n";
    for (const SkelBone& bone : m_bones) {
        out << std::quoted(bone.Name) << ' ' << bone.Parent << ' ' << bone.Pose.Translation.x << ' '
            << bone.Pose.Translation.y << ' ' << bone.Pose.Translation.z << ' ' << bone.Pose.Rotation.x << ' '
            << bone.Pose.Rotation.y << ' ' << bone.Pose.Rotation.z << ' ' << bone.Pose.Scale.x << ' '
            << bone.Pose.Scale.y << ' ' << bone.Pose.Scale.z << '\n';
    }
    out << "Vertices " << m_vertices.size() << "\n";
    for (const SkelVertex& vertex : m_vertices) {
        out << vertex.Position.x << ' ' << vertex.Position.y << ' ' << vertex.Position.z << ' ' << vertex.Normal.x
            << ' ' << vertex.Normal.y << ' ' << vertex.Normal.z << ' ' << vertex.UV.x << ' ' << vertex.UV.y << ' '
            << vertex.Bone0 << ' ' << vertex.Bone1 << ' ' << vertex.Weight0 << ' ' << vertex.Weight1 << '\n';
    }
    out << "Indices " << m_indices.size() << "\n";
    for (size_t i = 0; i + 2 < m_indices.size(); i += 3) {
        out << m_indices[i] << ' ' << m_indices[i + 1] << ' ' << m_indices[i + 2] << '\n';
    }
    out << "Animations " << m_animations.size() << "\n";
    for (const SkelAnimation& animation : m_animations) {
        out << std::quoted(animation.Name) << ' ' << animation.Duration << ' ' << (animation.Loop ? 1 : 0) << ' '
            << animation.Keys.size() << '\n';
        for (const SkelKeyframe& key : animation.Keys) {
            out << key.Time << ' ' << key.Poses.size() << '\n';
            for (const SkelPose& pose : key.Poses) {
                out << pose.Translation.x << ' ' << pose.Translation.y << ' ' << pose.Translation.z << ' '
                    << pose.Rotation.x << ' ' << pose.Rotation.y << ' ' << pose.Rotation.z << ' ' << pose.Scale.x
                    << ' ' << pose.Scale.y << ' ' << pose.Scale.z << '\n';
            }
        }
    }
    if (!FileSystem::WriteText(path, out.str())) {
        error = "无法写入 " + path;
        return false;
    }
    m_documentPath = path;
    SetStatus("已保存骨骼编辑文档：" + path);
    return true;
}

bool SkeletalEditor::ExportRuntimeSkeletal(const std::string& path, std::string& error, float fps) {
    error.clear();
    if (m_vertices.empty() || m_indices.empty()) {
        error = "没有可导出的网格";
        return false;
    }
    EnsureAnimation();
    const SkelAnimation& animation = m_animations[static_cast<size_t>(m_animationIndex)];
    fps = std::clamp(fps, 1.0f, 120.0f);
    const int frameCount = std::clamp(static_cast<int>(std::ceil(std::max(0.0f, animation.Duration) * fps)) + 1, 1,
                                      100000);
    std::vector<uint8_t> bytes;
    const auto put = [&](const void* data, size_t size) {
        const auto* source = static_cast<const uint8_t*>(data);
        bytes.insert(bytes.end(), source, source + size);
    };
    const uint32_t magic = 0x4858534B;
    const uint32_t version = 2;
    const uint32_t frames = static_cast<uint32_t>(frameCount);
    const float outFps = fps;
    const uint32_t vertexCount = static_cast<uint32_t>(m_vertices.size());
    const uint32_t indexCount = static_cast<uint32_t>(m_indices.size());
    const uint32_t submeshCount = 1;
    SkeletalSubmesh submesh{0, indexCount};
    put(&magic, 4);
    put(&version, 4);
    put(&frames, 4);
    put(&outFps, 4);
    put(&vertexCount, 4);
    put(&indexCount, 4);
    put(&submeshCount, 4);
    put(m_indices.data(), m_indices.size() * sizeof(uint32_t));
    put(&submesh, sizeof(submesh));

    const std::vector<SkelPose> original = CurrentPoses();
    std::vector<SkelPose> poses;
    for (int frame = 0; frame < frameCount; ++frame) {
        const float time = animation.Keys.empty() ? 0.0f
                                                   : (animation.Duration * static_cast<float>(frame) /
                                                      static_cast<float>(std::max(1, frameCount - 1)));
        SampleAnimation(time, poses);
        ApplyPoseToBones(poses);
        const std::vector<Vec3> skinned = SkinnedPositions();
        std::vector<Mat4> worlds(m_bones.size());
        for (size_t b = 0; b < m_bones.size(); ++b) worlds[b] = BoneWorldMatrix(static_cast<int>(b));
        for (size_t i = 0; i < m_vertices.size(); ++i) {
            Vertex vertex;
            vertex.Position = i < skinned.size() ? skinned[i] : m_vertices[i].Position;
            const int b0 = std::clamp(m_vertices[i].Bone0, 0, std::max(0, static_cast<int>(m_bones.size()) - 1));
            const int b1 = std::clamp(m_vertices[i].Bone1, 0, std::max(0, static_cast<int>(m_bones.size()) - 1));
            const Vec3 n0 = worlds.empty()
                                ? m_vertices[i].Normal
                                : (worlds[b0] * m_bones[b0].InverseBind).TransformDirection(m_vertices[i].Normal);
            const Vec3 n1 = worlds.empty()
                                ? m_vertices[i].Normal
                                : (worlds[b1] * m_bones[b1].InverseBind).TransformDirection(m_vertices[i].Normal);
            vertex.Normal = Normalize(n0 * std::max(0.0f, m_vertices[i].Weight0) +
                                      n1 * std::max(0.0f, m_vertices[i].Weight1));
            if (Length(vertex.Normal) < 1e-5f) vertex.Normal = Vec3{0, 1, 0};
            vertex.UV = m_vertices[i].UV;
            put(&vertex, sizeof(Vertex));
        }
    }
    ApplyPoseToBones(original);
    if (!FileSystem::WriteBinary(path, bytes.data(), bytes.size())) {
        error = "无法写入 " + path;
        return false;
    }
    SetStatus("已导出运行时骨骼：" + path + "（" + std::to_string(frameCount) + " 帧 @ " +
              std::to_string(static_cast<int>(fps)) + " FPS）");
    return true;
}

bool SkeletalEditor::LoadEditDocument(const std::string& path, std::string& error) {
    error.clear();
    const std::string text = FileSystem::ReadText(path);
    if (text.empty()) {
        error = "无法读取文档";
        return false;
    }
    std::istringstream in(text);
    std::string magic;
    int version = 0;
    in >> magic >> version;
    if (magic != "HXSkeletalEditor" || version != 1) {
        error = "不是 HXEngine 骨骼编辑文档";
        return false;
    }
    m_bones.clear();
    m_vertices.clear();
    m_indices.clear();
    m_animations.clear();
    std::string section;
    size_t count = 0;
    in >> section >> count;
    if (section != "Bones") {
        error = "缺少 Bones 段";
        return false;
    }
    m_bones.resize(count);
    for (SkelBone& bone : m_bones) {
        in >> std::quoted(bone.Name) >> bone.Parent >> bone.Pose.Translation.x >> bone.Pose.Translation.y >>
            bone.Pose.Translation.z >> bone.Pose.Rotation.x >> bone.Pose.Rotation.y >> bone.Pose.Rotation.z >>
            bone.Pose.Scale.x >> bone.Pose.Scale.y >> bone.Pose.Scale.z;
    }
    in >> section >> count;
    if (section != "Vertices") {
        error = "缺少 Vertices 段";
        return false;
    }
    m_vertices.resize(count);
    for (SkelVertex& vertex : m_vertices) {
        in >> vertex.Position.x >> vertex.Position.y >> vertex.Position.z >> vertex.Normal.x >> vertex.Normal.y >>
            vertex.Normal.z >> vertex.UV.x >> vertex.UV.y >> vertex.Bone0 >> vertex.Bone1 >> vertex.Weight0 >>
            vertex.Weight1;
    }
    in >> section >> count;
    if (section != "Indices") {
        error = "缺少 Indices 段";
        return false;
    }
    m_indices.resize(count);
    for (size_t i = 0; i + 2 < count; i += 3) in >> m_indices[i] >> m_indices[i + 1] >> m_indices[i + 2];
    in >> section >> count;
    if (section != "Animations") {
        error = "缺少 Animations 段";
        return false;
    }
    m_animations.resize(count);
    for (SkelAnimation& animation : m_animations) {
        size_t keyCount = 0;
        int loop = 1;
        in >> std::quoted(animation.Name) >> animation.Duration >> loop >> keyCount;
        animation.Loop = loop != 0;
        animation.Keys.resize(keyCount);
        for (SkelKeyframe& key : animation.Keys) {
            size_t poseCount = 0;
            in >> key.Time >> poseCount;
            key.Poses.resize(poseCount);
            for (SkelPose& pose : key.Poses) {
                in >> pose.Translation.x >> pose.Translation.y >> pose.Translation.z >> pose.Rotation.x >>
                    pose.Rotation.y >> pose.Rotation.z >> pose.Scale.x >> pose.Scale.y >> pose.Scale.z;
            }
        }
    }
    if (!in || m_bones.empty() || m_vertices.empty() || m_indices.empty()) {
        error = "文档数据不完整";
        return false;
    }
    EnsureAnimation();
    m_documentPath = path;
    m_selectedBone = 0;
    std::snprintf(m_boneName, sizeof(m_boneName), "%s", m_bones.empty() ? "" : m_bones[0].Name.c_str());
    m_selectedTriangle = 0;
    m_selectedVertex = 0;
    SetStatus("已加载骨骼编辑文档：" + path);
    return true;
}

void SkeletalEditor::Draw() {
    if (!m_visible) return;
    ImGui::SetNextWindowSize(ImVec2(1180.0f, 820.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("骨骼动画编辑器", &m_visible)) {
        ImGui::End();
        return;
    }
    DrawToolbar();
    const bool forceAdvanced = m_requestedPage == 1;
    const bool forceSimple = m_requestedPage == 0;
    m_requestedPage = -1;
    if (ImGui::BeginTabBar("##skeleton_tabs")) {
        if (ImGui::BeginTabItem("简单动画", nullptr, forceSimple ? ImGuiTabItemFlags_SetSelected : 0)) {
            m_page = 0;
            DrawSimplePage();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("高级 / 骨骼绑定", nullptr, forceAdvanced ? ImGuiTabItemFlags_SetSelected : 0)) {
            m_page = 1;
            DrawAdvancedPage();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    DrawTimeline();
    DrawStatus();
    ImGui::End();

    if (m_meshEditorVisible) DrawMeshEditor();
}

void SkeletalEditor::DrawToolbar() {
    if (ImGui::Button("新建示例")) NewDemoDocument();
    ImGui::SameLine();
    if (ImGui::Button("打开编辑文档...")) {
        const std::string path = OpenDialog("HXEngine 骨骼文档 (*.hxskeledit)\0*.hxskeledit\0所有文件\0*.*\0",
                                            "打开骨骼编辑文档");
        if (!path.empty()) {
            std::string error;
            if (!LoadEditDocument(path, error)) SetStatus("打开失败：" + error);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("导入 FBX / MMD / glTF...")) {
        ImportWithDialog(
            "三维模型 (*.fbx;*.pmx;*.pmd;*.gltf;*.glb;*.dae;*.obj)\0*.fbx;*.pmx;*.pmd;*.gltf;*.glb;*.dae;*.obj\0所有文件\0*.*\0",
            "导入 FBX / MMD / glTF 模型");
    }
    ImGui::SameLine();
    if (ImGui::Button("保存")) {
        std::string path = m_documentPath.empty() ? DefaultDocumentPath() : m_documentPath;
        std::string error;
        if (!SaveEditDocument(path, error)) SetStatus("保存失败：" + error);
    }
    ImGui::SameLine();
    if (ImGui::Button("另存为...")) {
        const std::string path = SaveDialog("HXEngine 骨骼文档 (*.hxskeledit)\0*.hxskeledit\0所有文件\0*.*\0",
                                             "保存骨骼编辑文档", "hxskeledit");
        if (!path.empty()) {
            std::string error;
            if (!SaveEditDocument(path, error)) SetStatus("保存失败：" + error);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("导出运行时 .hxskel...")) {
        const std::string path = SaveDialog("HXEngine 运行时骨骼 (*.hxskel)\0*.hxskel\0所有文件\0*.*\0",
                                             "导出运行时骨骼", "hxskel");
        if (path.empty()) return;
        std::string error;
        if (!ExportRuntimeSkeletal(path, error, 30.0f)) {
            SetStatus("导出失败：" + error);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("三角面 / 建模")) m_meshEditorVisible = true;
    ImGui::SameLine();
    ImGui::Checkbox("显示骨架", &m_showSkeleton);
    ImGui::SameLine();
    ImGui::Checkbox("显示网格", &m_showMesh);
    ImGui::Separator();
}

void SkeletalEditor::DrawBoneList(float height) {
    ImGui::BeginChild("##bones", ImVec2(230.0f, height), true);
    ImGui::TextUnformatted("骨骼层级");
    ImGui::Separator();
    for (int i = 0; i < static_cast<int>(m_bones.size()); ++i) {
        int depth = 0;
        int p = m_bones[static_cast<size_t>(i)].Parent;
        while (p >= 0 && depth < 64) {
            ++depth;
            p = m_bones[static_cast<size_t>(p)].Parent;
        }
        ImGui::PushID(i);
        if (depth > 0) ImGui::Indent(static_cast<float>(depth) * 8.0f);
        const bool selected = i == m_selectedBone;
        if (ImGui::Selectable(m_bones[static_cast<size_t>(i)].Name.c_str(), selected)) {
            m_selectedBone = i;
            std::snprintf(m_boneName, sizeof(m_boneName), "%s", m_bones[static_cast<size_t>(i)].Name.c_str());
        }
        if (depth > 0) ImGui::Unindent(static_cast<float>(depth) * 8.0f);
        ImGui::PopID();
    }
    ImGui::EndChild();
}

void SkeletalEditor::DrawBoneProperties() {
    if (m_bones.empty()) return;
    m_selectedBone = std::clamp(m_selectedBone, 0, static_cast<int>(m_bones.size()) - 1);
    SkelBone& bone = m_bones[static_cast<size_t>(m_selectedBone)];
    if (m_boneName[0] == 0) std::snprintf(m_boneName, sizeof(m_boneName), "%s", bone.Name.c_str());
    ImGui::SeparatorText("变换（拉伸 / 移动 / 旋转）");
    if (ImGui::InputText("骨骼名称", m_boneName, sizeof(m_boneName))) bone.Name = m_boneName;
    bool poseEdited = false;
    poseEdited |= ImGui::DragFloat3("移动", &bone.Pose.Translation.x, 0.01f, -1000.0f, 1000.0f);
    poseEdited |= ImGui::DragFloat3("旋转（角度）", &bone.Pose.Rotation.x, 0.2f, -3600.0f, 3600.0f);
    poseEdited |= ImGui::DragFloat3("拉伸 / 缩放", &bone.Pose.Scale.x, 0.01f, 0.001f, 100.0f);
    if (ImGui::Button("重置本骨骼变换")) {
        bone.Pose = SkelPose{};
        poseEdited = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("记录关键帧 (K)")) AddKeyframe();
    ImGui::SameLine();
    ImGui::Checkbox("修改时自动关键帧", &m_autoKey);
    const Vec3 world = BoneWorldPosition(m_selectedBone);
    ImGui::TextDisabled("世界位置：%.3f, %.3f, %.3f", world.x, world.y, world.z);
    if (m_autoKey && poseEdited && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) AddKeyframe();
}

void SkeletalEditor::DrawSimplePage() {
    const float contentHeight = std::max(220.0f, ImGui::GetContentRegionAvail().y - 126.0f);
    DrawBoneList(contentHeight);
    ImGui::SameLine();
    ImGui::BeginChild("##simple_right", ImVec2(0.0f, contentHeight), true);
    if (!m_animations.empty()) {
        const char* current = m_animations[static_cast<size_t>(m_animationIndex)].Name.c_str();
        if (ImGui::BeginCombo("动画片段", current)) {
            for (int i = 0; i < static_cast<int>(m_animations.size()); ++i) {
                if (ImGui::Selectable(m_animations[static_cast<size_t>(i)].Name.c_str(), i == m_animationIndex)) {
                    m_animationIndex = i;
                    m_time = 0.0f;
                }
            }
            ImGui::EndCombo();
        }
    }
    DrawBoneProperties();
    ImGui::SeparatorText("实时预览");
    if (m_vertices.size() <= 60000) {
        DrawMeshCanvas(210.0f);
    } else {
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f),
                           "模型较大（%zu 顶点），简单页暂停实时预览；请打开“三角面 / 建模”查看。",
                           m_vertices.size());
    }
    ImGui::SeparatorText("关键帧列表");
    if (!m_animations.empty()) {
        SkelAnimation& animation = m_animations[static_cast<size_t>(m_animationIndex)];
        for (size_t i = 0; i < animation.Keys.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::SmallButton("K")) {
                m_time = animation.Keys[i].Time;
                ApplyCurrentAnimation();
            }
            ImGui::SameLine();
            ImGui::Text("%.3f s", animation.Keys[i].Time);
            ImGui::SameLine();
            if (ImGui::SmallButton("删除")) DeleteKeyframeAt(animation.Keys[i].Time);
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
}

void SkeletalEditor::DrawAdvancedPage() {
    const float contentHeight = std::max(220.0f, ImGui::GetContentRegionAvail().y - 126.0f);
    DrawBoneList(contentHeight);
    ImGui::SameLine();
    ImGui::BeginChild("##advanced_right", ImVec2(0.0f, contentHeight), true);
    ImGui::SeparatorText("骨骼编辑");
    if (ImGui::Button("新增骨骼")) {
        m_selectedBone = AddBone(m_newBoneName, m_selectedBone);
        std::snprintf(m_boneName, sizeof(m_boneName), "%s", m_bones[static_cast<size_t>(m_selectedBone)].Name.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("删除选中骨骼")) DeleteBone(m_selectedBone);
    ImGui::SameLine();
    if (ImGui::Button("重新计算法线")) RecalculateNormals();
    ImGui::SetNextItemWidth(180.0f);
    ImGui::InputText("新骨骼名", m_newBoneName, sizeof(m_newBoneName));
    if (!m_bones.empty()) {
        m_selectedBone = std::clamp(m_selectedBone, 0, static_cast<int>(m_bones.size()) - 1);
        ImGui::SeparatorText("父子关系");
        m_reparentTarget = m_bones[static_cast<size_t>(m_selectedBone)].Parent;
        const char* parentName = m_reparentTarget >= 0
                                     ? m_bones[static_cast<size_t>(m_reparentTarget)].Name.c_str()
                                     : "（无父骨骼）";
        if (ImGui::BeginCombo("父骨骼", parentName)) {
            if (ImGui::Selectable("（无父骨骼）", m_reparentTarget < 0)) ReparentBone(m_selectedBone, -1);
            for (int i = 0; i < static_cast<int>(m_bones.size()); ++i) {
                if (i == m_selectedBone) continue;
                if (ImGui::Selectable(m_bones[static_cast<size_t>(i)].Name.c_str(), i == m_reparentTarget)) {
                    ReparentBone(m_selectedBone, i);
                }
            }
            ImGui::EndCombo();
        }
    }
    DrawBoneProperties();

    ImGui::SeparatorText("绑定 / 权重");
    m_bindBone = std::clamp(m_bindBone, 0, std::max(0, static_cast<int>(m_bones.size()) - 1));
    const char* bindName = m_bones.empty() ? "（无骨骼）" : m_bones[static_cast<size_t>(m_bindBone)].Name.c_str();
    if (ImGui::BeginCombo("绑定骨骼", bindName)) {
        for (int i = 0; i < static_cast<int>(m_bones.size()); ++i) {
            if (ImGui::Selectable(m_bones[static_cast<size_t>(i)].Name.c_str(), i == m_bindBone)) m_bindBone = i;
        }
        ImGui::EndCombo();
    }
    ImGui::SliderFloat("权重", &m_bindWeight, 0.0f, 1.0f);
    if (ImGui::Button("把选中三角面绑定到骨骼")) BindSelectedTriangle(m_bindBone);
    ImGui::SameLine();
    if (ImGui::Button("三角面 / 建模窗口")) m_meshEditorVisible = true;
    ImGui::TextDisabled("选中三角面：%d，选中顶点：%d", m_selectedTriangle, m_selectedVertex);
    ImGui::EndChild();
}

void SkeletalEditor::DrawTimeline() {
    ImGui::Separator();
    if (m_animations.empty()) return;
    SkelAnimation& animation = m_animations[static_cast<size_t>(m_animationIndex)];
    if (m_playing) {
        const float dt = std::max(0.0f, ImGui::GetIO().DeltaTime);
        m_time += dt * m_speed;
        if (m_time > animation.Duration) {
            m_time = animation.Loop ? std::fmod(m_time, std::max(0.01f, animation.Duration)) : animation.Duration;
            if (!animation.Loop) m_playing = false;
        }
        ApplyCurrentAnimation();
    }
    ImGui::TextUnformatted("时间轴");
    ImGui::SameLine();
    if (ImGui::Button(m_playing ? "暂停" : "播放")) m_playing = !m_playing;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90.0f);
    ImGui::DragFloat("速度", &m_speed, 0.01f, 0.0f, 8.0f);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100.0f);
    if (ImGui::DragFloat("时长", &animation.Duration, 0.01f, 0.1f, 120.0f)) {
    }
    ImGui::SameLine();
    ImGui::Checkbox("循环", &animation.Loop);
    ImGui::SameLine();
    if (ImGui::Button("K 关键帧")) AddKeyframe();
    ImGui::SameLine();
    if (ImGui::Button("删除当前帧")) DeleteKeyframeAt(m_time);
    if (ImGui::SliderFloat("##timeline", &m_time, 0.0f, std::max(0.01f, animation.Duration), "%.3f s")) {
        ApplyCurrentAnimation();
    }
    // Key markers on the timeline.
    const ImVec2 start = ImGui::GetItemRectMin();
    const ImVec2 end = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for (const SkelKeyframe& key : animation.Keys) {
        const float t = std::clamp(key.Time / std::max(0.01f, animation.Duration), 0.0f, 1.0f);
        const float x = start.x + (end.x - start.x) * t;
        draw->AddLine(ImVec2(x, start.y - 3.0f), ImVec2(x, end.y + 3.0f), IM_COL32(255, 196, 64, 230), 2.0f);
    }
    ImGui::TextDisabled("时间 %.3f / %.3f s，关键帧 %zu", m_time, animation.Duration, animation.Keys.size());
}

void SkeletalEditor::DrawStatus() {
    ImGui::Separator();
    ImGui::TextWrapped("%s", m_status.c_str());
    if (!m_documentPath.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("| %s", m_documentPath.c_str());
    }
}

void SkeletalEditor::DrawMeshCanvas(float height) {
    const ImVec2 size(ImGui::GetContentRegionAvail().x, height);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##mesh_canvas", size, ImGuiButtonFlags_MouseButtonLeft);
    const bool hovered = ImGui::IsItemHovered();
    if (hovered && ImGui::GetIO().MouseWheel != 0.0f) {
        m_meshDistance = std::clamp(m_meshDistance - ImGui::GetIO().MouseWheel * 0.2f, 0.5f, 50.0f);
    }
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), IM_COL32(24, 27, 34, 255));
    draw->AddRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), IM_COL32(80, 86, 100, 255));

    const Vec3 center = BoundsCenter();
    const float radius = std::max(0.3f, BoundsRadius());
    const float yaw = Radians(m_meshYaw);
    const float pitch = Radians(m_meshPitch);
    const Vec3 eye = center + Vec3{std::sin(yaw) * std::cos(pitch), -std::sin(pitch),
                                   std::cos(yaw) * std::cos(pitch)} *
                                  (radius * m_meshDistance);
    const Mat4 view = Mat4::LookAt(eye, center, Vec3{0, 1, 0});
    const Mat4 projection = Mat4::Perspective(45.0f, size.x / std::max(1.0f, size.y), 0.01f, 1000.0f);
    const std::vector<Vec3> positions = SkinnedPositions();
    auto project = [&](const Vec3& p, ImVec2& out) -> bool {
        const Vec4 clip = projection * view * Vec4(p, 1.0f);
        if (clip.w <= 0.001f) return false;
        const float nx = clip.x / clip.w;
        const float ny = clip.y / clip.w;
        out.x = origin.x + (nx * 0.5f + 0.5f) * size.x;
        out.y = origin.y + (ny * 0.5f + 0.5f) * size.y;
        return true;
    };

    struct DrawTri {
        uint32_t A, B, C;
        ImVec2 PA, PB, PC;
        float Depth;
    };
    std::vector<DrawTri> triangles;
    const size_t triCount = m_indices.size() / 3;
    const size_t renderStride = std::max<size_t>(1, triCount / 24000);
    for (size_t t = 0; t < triCount; ++t) {
        if (t % renderStride != 0 && static_cast<int>(t) != m_selectedTriangle) continue;
        const uint32_t a = m_indices[t * 3], b = m_indices[t * 3 + 1], c = m_indices[t * 3 + 2];
        if (a >= positions.size() || b >= positions.size() || c >= positions.size()) continue;
        DrawTri tri{a, b, c, {}, {}, {}, 0.0f};
        if (!project(positions[a], tri.PA) || !project(positions[b], tri.PB) || !project(positions[c], tri.PC)) continue;
        const Vec3 viewCenter = view.TransformPoint((positions[a] + positions[b] + positions[c]) / 3.0f);
        tri.Depth = viewCenter.z;
        triangles.push_back(tri);
    }
    std::sort(triangles.begin(), triangles.end(), [](const DrawTri& a, const DrawTri& b) { return a.Depth < b.Depth; });
    if (m_showMesh) {
        for (const DrawTri& tri : triangles) {
            const bool selected = m_selectedTriangle >= 0 &&
                                  static_cast<size_t>(m_selectedTriangle) < triCount &&
                                  m_indices[static_cast<size_t>(m_selectedTriangle) * 3] == tri.A;
            const ImU32 fill = selected ? IM_COL32(230, 82, 82, 110) : IM_COL32(150, 176, 235, 28);
            const ImU32 line = selected ? IM_COL32(255, 118, 118, 255) : IM_COL32(130, 156, 210, 180);
            draw->AddTriangleFilled(tri.PA, tri.PB, tri.PC, fill);
            draw->AddTriangle(tri.PA, tri.PB, tri.PC, line, selected ? 2.0f : 1.0f);
        }
    }
    if (m_showWireframe) {
        // Edges are already drawn by AddTriangle; this toggle remains for a
        // future x-ray/wire-only mode.
    }
    if (m_showSkeleton) {
        for (size_t i = 0; i < m_bones.size(); ++i) {
            ImVec2 p;
            if (!project(BoneWorldPosition(static_cast<int>(i)), p)) continue;
            const ImU32 color = static_cast<int>(i) == m_selectedBone ? IM_COL32(255, 200, 70, 255)
                                                                      : IM_COL32(90, 230, 170, 230);
            if (m_bones[i].Parent >= 0) {
                ImVec2 pp;
                if (project(BoneWorldPosition(m_bones[i].Parent), pp)) draw->AddLine(pp, p, color, 2.0f);
            }
            draw->AddCircleFilled(p, 4.0f, color);
        }
    }
    if (m_showMesh && hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !triangles.empty()) {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        int picked = -1;
        for (auto it = triangles.rbegin(); it != triangles.rend(); ++it) {
            if (PointInTriangle(mouse.x, mouse.y, it->PA, it->PB, it->PC)) {
                // Locate the original triangle index by matching the first index.
                for (size_t t = 0; t < triCount; ++t) {
                    if (m_indices[t * 3] == it->A && m_indices[t * 3 + 1] == it->B && m_indices[t * 3 + 2] == it->C) {
                        picked = static_cast<int>(t);
                        break;
                    }
                }
                if (picked >= 0) break;
            }
        }
        if (picked >= 0) {
            m_selectedTriangle = picked;
            m_selectedVertex = 0;
        }
    }
    if (positions.empty()) {
        draw->AddText(ImVec2(origin.x + 20.0f, origin.y + 20.0f), IM_COL32(220, 220, 220, 255),
                      "没有可编辑网格");
    }
    ImGui::TextDisabled("左键选择三角面，滚轮缩放；拖拽下方 Yaw/Pitch/Distance 调整视角。");
    if (renderStride > 1) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "大网格预览 LOD：每 %zu 个面绘制 1 个", renderStride);
    }
}

void SkeletalEditor::DrawMeshEditor() {
    ImGui::SetNextWindowPos(ImVec2(160.0f, 60.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(1060.0f, 760.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("三角面选择 / 直接建模", &m_meshEditorVisible)) {
        ImGui::End();
        return;
    }
    ImGui::TextWrapped("这里是底层建模界面：点击三角面选择，修改共享顶点坐标，或把三角面拆成 3 个子面。");
    ImGui::SetNextItemWidth(160.0f);
    ImGui::DragFloat("Yaw", &m_meshYaw, 1.0f, -180.0f, 180.0f);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(160.0f);
    ImGui::DragFloat("Pitch", &m_meshPitch, 1.0f, -89.0f, 89.0f);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(160.0f);
    ImGui::DragFloat("Distance", &m_meshDistance, 0.02f, 0.5f, 50.0f);
    ImGui::SameLine();
    ImGui::Checkbox("显示骨架", &m_showSkeleton);
    DrawMeshCanvas(320.0f);
    ImGui::Separator();
    ImGui::BeginChild("##triangles", ImVec2(420.0f, 0.0f), true);
    ImGui::TextUnformatted("三角面列表");
    const int count = static_cast<int>(m_indices.size() / 3);
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##filter", "过滤索引/顶点号...", m_triangleFilter, sizeof(m_triangleFilter));
    ImGui::BeginChild("##trilist", ImVec2(0.0f, 220.0f), false);
    for (int t = 0; t < count; ++t) {
        if (m_triangleFilter[0] != 0) {
            const std::string label = std::to_string(t) + ":" + std::to_string(m_indices[t * 3]) + "," +
                                      std::to_string(m_indices[t * 3 + 1]) + "," + std::to_string(m_indices[t * 3 + 2]);
            if (label.find(m_triangleFilter) == std::string::npos) continue;
        }
        ImGui::PushID(t);
        char label[96];
        std::snprintf(label, sizeof(label), "三角面 %d  (%u, %u, %u)", t, m_indices[t * 3], m_indices[t * 3 + 1],
                      m_indices[t * 3 + 2]);
        if (ImGui::Selectable(label, t == m_selectedTriangle)) {
            m_selectedTriangle = t;
            m_selectedVertex = 0;
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##tri_edit", ImVec2(0.0f, 0.0f), true);
    if (m_selectedTriangle >= 0 && m_selectedTriangle < count) {
        const uint32_t* tri = &m_indices[static_cast<size_t>(m_selectedTriangle) * 3];
        ImGui::Text("选中三角面 %d", m_selectedTriangle);
        for (int i = 0; i < 3; ++i) {
            ImGui::PushID(i);
            ImGui::Text("顶点 %u", tri[i]);
            if (tri[i] < m_vertices.size()) {
                if (ImGui::DragFloat3("坐标", &m_vertices[tri[i]].Position.x, 0.01f, -1000.0f, 1000.0f)) {
                    RecalculateNormals();
                }
            }
            ImGui::PopID();
        }
        if (ImGui::Button("拆分为 3 个三角面")) SplitSelectedTriangle();
        ImGui::SameLine();
        if (ImGui::Button("删除三角面")) DeleteSelectedTriangle();
        ImGui::SameLine();
        if (ImGui::Button("翻转法线")) FlipSelectedTriangle();
        ImGui::SeparatorText("绑定");
        m_bindBone = std::clamp(m_bindBone, 0, std::max(0, static_cast<int>(m_bones.size()) - 1));
        const char* bindName = m_bones.empty() ? "（无骨骼）" : m_bones[static_cast<size_t>(m_bindBone)].Name.c_str();
        if (ImGui::BeginCombo("目标骨骼", bindName)) {
            for (int i = 0; i < static_cast<int>(m_bones.size()); ++i) {
                if (ImGui::Selectable(m_bones[static_cast<size_t>(i)].Name.c_str(), i == m_bindBone)) m_bindBone = i;
            }
            ImGui::EndCombo();
        }
        ImGui::SliderFloat("权重", &m_bindWeight, 0.0f, 1.0f);
        if (ImGui::Button("绑定选中三角面")) BindSelectedTriangle(m_bindBone);
        ImGui::SeparatorText("统计");
        ImGui::Text("骨骼 %zu / 顶点 %zu / 三角面 %d", m_bones.size(), m_vertices.size(), count);
    } else {
        ImGui::TextDisabled("在预览中点击一个三角面，或从左侧列表选择。");
    }
    ImGui::EndChild();
    ImGui::End();
}

} // namespace hx



