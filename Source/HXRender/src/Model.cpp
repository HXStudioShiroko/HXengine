#include "HXRender/Model.h"

#include "HXCore/FileSystem.h"

#include <algorithm>
#include <cfloat>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace hx {
namespace {

struct ObjIndex {
    int Position = 0;
    int UV = 0;
    int Normal = 0;
};

ObjIndex ParseIndex(const std::string& token) {
    ObjIndex index;
    int values[3] = {0, 0, 0};
    int slot = 0;
    size_t start = 0;
    while (slot < 3 && start <= token.size()) {
        const size_t slash = token.find('/', start);
        const std::string part = token.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        if (!part.empty()) values[slot] = std::atoi(part.c_str());
        ++slot;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    index.Position = values[0];
    index.UV = values[1];
    index.Normal = values[2];
    return index;
}

int ResolveIndex(int value, size_t count) {
    if (value > 0) return value - 1;
    if (value < 0) return static_cast<int>(count) + value;
    return -1;
}

} // namespace

bool SaveHxMesh(const std::string& path, const ModelData& data, std::string& error) {
    error.clear();
    if (data.Vertices.empty() || data.Indices.empty()) {
        error = "网格为空";
        return false;
    }
    std::vector<uint8_t> bytes;
    const auto put = [&](const void* value, size_t size) {
        const auto* source = static_cast<const uint8_t*>(value);
        bytes.insert(bytes.end(), source, source + size);
    };
    const uint32_t magic = 0x454D5848; // HXME
    const uint32_t version = 1;
    const uint32_t vertexCount = static_cast<uint32_t>(data.Vertices.size());
    const uint32_t indexCount = static_cast<uint32_t>(data.Indices.size());
    const uint32_t flags = data.HasUV ? 1u : 0u;
    put(&magic, 4);
    put(&version, 4);
    put(&vertexCount, 4);
    put(&indexCount, 4);
    put(&flags, 4);
    put(&data.Min, sizeof(Vec3));
    put(&data.Max, sizeof(Vec3));
    put(data.Vertices.data(), data.Vertices.size() * sizeof(ModelVertex));
    put(data.Indices.data(), data.Indices.size() * sizeof(uint32_t));
    if (!FileSystem::WriteBinary(path, bytes.data(), bytes.size())) {
        error = "写入 .hxmesh 失败";
        return false;
    }
    return true;
}

bool LoadHxMesh(const std::string& path, ModelData& out, std::string& error) {
    out = {};
    error.clear();
    const std::vector<uint8_t> bytes = FileSystem::ReadBinary(path);
    size_t offset = 0;
    const auto read = [&](void* value, size_t size) {
        if (offset + size > bytes.size()) return false;
        std::memcpy(value, bytes.data() + offset, size);
        offset += size;
        return true;
    };
    uint32_t magic = 0;
    uint32_t version = 0;
    uint32_t vertexCount = 0;
    uint32_t indexCount = 0;
    uint32_t flags = 0;
    if (!read(&magic, 4) || !read(&version, 4) || magic != 0x454D5848 || version != 1 ||
        !read(&vertexCount, 4) || !read(&indexCount, 4) || !read(&flags, 4) ||
        vertexCount > 10000000 || indexCount > 30000000 || !read(&out.Min, sizeof(Vec3)) ||
        !read(&out.Max, sizeof(Vec3))) {
        error = "无效的 .hxmesh 文件";
        return false;
    }
    out.HasUV = (flags & 1u) != 0;
    if (bytes.size() - offset < static_cast<size_t>(vertexCount) * sizeof(ModelVertex) +
                                    static_cast<size_t>(indexCount) * sizeof(uint32_t)) {
        error = ".hxmesh 数据不完整";
        return false;
    }
    out.Vertices.resize(vertexCount);
    std::memcpy(out.Vertices.data(), bytes.data() + offset, static_cast<size_t>(vertexCount) * sizeof(ModelVertex));
    offset += static_cast<size_t>(vertexCount) * sizeof(ModelVertex);
    out.Indices.resize(indexCount);
    std::memcpy(out.Indices.data(), bytes.data() + offset, static_cast<size_t>(indexCount) * sizeof(uint32_t));
    return true;
}

bool LoadObj(const std::string& path, ModelData& out, std::string& error) {
    out = {};
    error.clear();
    const std::string text = FileSystem::ReadText(path);
    if (text.empty()) {
        error = "无法读取 OBJ 文件";
        return false;
    }

    std::vector<Vec3> positions;
    std::vector<Vec2> uvs;
    std::vector<Vec3> normals;
    std::istringstream stream(text);
    std::string line;
    size_t lineNumber = 0;

    auto pushVertex = [&](const ObjIndex& index) {
        const int p = ResolveIndex(index.Position, positions.size());
        if (p < 0 || p >= static_cast<int>(positions.size())) return;
        ModelVertex vertex;
        vertex.Position = positions[static_cast<size_t>(p)];
        const int t = ResolveIndex(index.UV, uvs.size());
        if (t >= 0 && t < static_cast<int>(uvs.size())) {
            vertex.UV = uvs[static_cast<size_t>(t)];
            out.HasUV = true;
        }
        const int n = ResolveIndex(index.Normal, normals.size());
        if (n >= 0 && n < static_cast<int>(normals.size())) vertex.Normal = normals[static_cast<size_t>(n)];
        out.Vertices.push_back(vertex);
    };

    while (std::getline(stream, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::istringstream lineStream(line);
        std::string keyword;
        lineStream >> keyword;
        if (keyword == "v") {
            Vec3 value;
            lineStream >> value.x >> value.y >> value.z;
            positions.push_back(value);
        } else if (keyword == "vt") {
            Vec2 value;
            lineStream >> value.x >> value.y;
            uvs.push_back(value);
        } else if (keyword == "vn") {
            Vec3 value;
            lineStream >> value.x >> value.y >> value.z;
            normals.push_back(value);
        } else if (keyword == "f") {
            std::vector<ObjIndex> face;
            std::string token;
            while (lineStream >> token) face.push_back(ParseIndex(token));
            if (face.size() < 3) continue;
            const size_t base = out.Vertices.size();
            for (const ObjIndex& index : face) pushVertex(index);
            if (out.Vertices.size() - base < 3) continue;
            for (size_t i = 1; i + 1 < face.size(); ++i) {
                out.Indices.push_back(static_cast<uint32_t>(base));
                out.Indices.push_back(static_cast<uint32_t>(base + i));
                out.Indices.push_back(static_cast<uint32_t>(base + i + 1));
            }
        }
    }

    if (out.Vertices.empty() || out.Indices.empty()) {
        error = "OBJ 中没有三角面";
        return false;
    }

    Vec3 minimum{FLT_MAX, FLT_MAX, FLT_MAX};
    Vec3 maximum{-FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (ModelVertex& vertex : out.Vertices) {
        minimum.x = std::min(minimum.x, vertex.Position.x);
        minimum.y = std::min(minimum.y, vertex.Position.y);
        minimum.z = std::min(minimum.z, vertex.Position.z);
        maximum.x = std::max(maximum.x, vertex.Position.x);
        maximum.y = std::max(maximum.y, vertex.Position.y);
        maximum.z = std::max(maximum.z, vertex.Position.z);
        if (Length(vertex.Normal) < 1e-5f) vertex.Normal = Vec3{0.0f, 1.0f, 0.0f};
        else vertex.Normal = Normalize(vertex.Normal);
    }
    out.Min = minimum;
    out.Max = maximum;
    return true;
}

} // namespace hx
