#pragma once

#include "HXCore/Math.h"

#include <string>
#include <vector>

namespace hx {

struct SkelPose {
    Vec3 Translation{0.0f, 0.0f, 0.0f};
    Vec3 Rotation{0.0f, 0.0f, 0.0f};
    Vec3 Scale{1.0f, 1.0f, 1.0f};
    bool operator==(const SkelPose& o) const {
        return Translation == o.Translation && Rotation == o.Rotation && Scale == o.Scale;
    }
};

struct SkelBone {
    std::string Name = "Bone";
    int Parent = -1;
    SkelPose Pose;
    Mat4 InverseBind = Mat4::Identity();
};

struct SkelVertex {
    Vec3 Position;
    Vec3 Normal;
    Vec2 UV;
    int Bone0 = 0;
    int Bone1 = 0;
    float Weight0 = 1.0f;
    float Weight1 = 0.0f;
};

struct SkelKeyframe {
    float Time = 0.0f;
    std::vector<SkelPose> Poses;
};

struct SkelAnimation {
    std::string Name = "Animation";
    float Duration = 1.0f;
    bool Loop = true;
    std::vector<SkelKeyframe> Keys;
};

// Editor-side skeletal document. The runtime intentionally keeps the baked
// per-frame format; this document carries the editable skeleton, skin weights,
// triangle mesh and keyframes.
class SkeletalEditor {
public:
    SkeletalEditor();

    bool Visible() const { return m_visible; }
    void Open();
    void OpenMeshEditor();
    void OpenAdvancedPage();
    void Close() { m_visible = false; m_meshEditorVisible = false; }
    void Toggle();

    bool LoadBinaryModel(const std::string& path, std::string& error);
    bool LoadEditDocument(const std::string& path, std::string& error);
    bool SaveEditDocument(const std::string& path, std::string& error);
    bool ExportRuntimeSkeletal(const std::string& path, std::string& error, float fps = 30.0f);
    void NewDemoDocument();

    void Draw();

private:
    void DrawToolbar();
    void DrawSimplePage();
    void DrawAdvancedPage();
    void DrawTimeline();
    void DrawMeshEditor();
    void DrawBoneList(float height);
    void DrawBoneProperties();
    void DrawMeshCanvas(float height);
    void DrawStatus();

    void ApplyCurrentAnimation();
    void SampleAnimation(float time, std::vector<SkelPose>& poses) const;
    void ApplyPoseToBones(const std::vector<SkelPose>& poses);
    std::vector<SkelPose> CurrentPoses() const;
    std::vector<Vec3> SkinnedPositions() const;
    void RecalculateNormals();
    void AddKeyframe();
    void DeleteKeyframeAt(float time);
    int AddBone(const std::string& name, int parent);
    void DeleteBone(int index);
    void ReparentBone(int index, int parent);
    void BindSelectedTriangle(int bone);
    void SplitSelectedTriangle();
    void DeleteSelectedTriangle();
    void FlipSelectedTriangle();
    Vec3 BoneWorldPosition(int index) const;
    Mat4 BoneWorldMatrix(int index) const;
    Vec3 BoundsCenter() const;
    float BoundsRadius() const;
    void EnsureAnimation();
    void SetStatus(const std::string& text);
    std::string DefaultDocumentPath() const;

    void ImportWithDialog(const char* filter, const char* title);

    bool m_visible = false;
    bool m_meshEditorVisible = false;
    bool m_showBindPanel = true;
    int m_page = 0;
    int m_requestedPage = -1;
    int m_selectedBone = 0;
    int m_selectedTriangle = -1;
    int m_selectedVertex = -1;
    int m_animationIndex = 0;
    bool m_playing = false;
    bool m_autoKey = false;
    bool m_loop = true;
    float m_time = 0.0f;
    float m_speed = 1.0f;
    float m_meshYaw = 32.0f;
    float m_meshPitch = -18.0f;
    float m_meshDistance = 4.0f;
    bool m_showSkeleton = true;
    bool m_showMesh = true;
    bool m_showWireframe = true;
    std::string m_documentPath;
    std::string m_status = "新建示例骨架；可从 FBX / MMD(PMX/PMD) / glTF 导入。";
    std::vector<SkelBone> m_bones;
    std::vector<SkelVertex> m_vertices;
    std::vector<uint32_t> m_indices;
    std::vector<SkelAnimation> m_animations;
    char m_boneName[128] = {};
    char m_newBoneName[128] = "NewBone";
    int m_reparentTarget = -1;
    int m_bindBone = 0;
    float m_bindWeight = 1.0f;
    int m_triangleSearchFrom = 0;
    char m_triangleFilter[64] = {};
};

} // namespace hx
