// MuseNX2 — SPDX-License-Identifier: MIT
#include "model/gltf.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <tuple>

#include "core/json.h"
#include "core/zip.h"
#include "meshoptimizer.h"

namespace mnx::model {
namespace {
const cJSON* get(const cJSON* o, const char* k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
int whole(const cJSON* o, const char* k, int usual = -1) {
    const cJSON* v = get(o, k);
    return cJSON_IsNumber(v) && v->valuedouble >= 0 && v->valuedouble < 1e9 ? int(v->valuedouble) : usual;
}
void floats(const cJSON* list, float* out, int n) {
    if (!cJSON_IsArray(list) || cJSON_GetArraySize(list) != n) return;
    int i = 0;
    const cJSON* e;
    cJSON_ArrayForEach(e, list) {
        if (cJSON_IsNumber(e) && std::isfinite(e->valuedouble)) out[i] = float(e->valuedouble);
        i++;
    }
}

// The file's JSON and its binary part. Everything that is read from it goes through take(), which looks at every limit.
struct File {
    const cJSON* root = nullptr;
    const uint8_t* bin = nullptr;
    size_t size = 0;

    const uint8_t* view(int index, size_t& length, size_t& stride) const {
        const cJSON* v = cJSON_GetArrayItem(get(root, "bufferViews"), index);
        if (index < 0 || !v || whole(v, "buffer", 0) != 0) return nullptr;
        const size_t from = size_t(whole(v, "byteOffset", 0));
        length = size_t(whole(v, "byteLength", 0)), stride = size_t(whole(v, "byteStride", 0));
        return from <= size && length <= size - from && stride <= 252 ? bin + from : nullptr;
    }
    // An accessor as floats, `each` for one element. Integers that are "normalized" become 0 to 1.
    bool take(int index, int each, std::vector<float>& out, size_t most) const {
        out.clear();
        const cJSON* a = cJSON_GetArrayItem(get(root, "accessors"), index);
        if (index < 0 || !a || get(a, "sparse")) return false;
        const char* type = cJSON_GetStringValue(get(a, "type"));
        static const struct { const char* name; int n; } types[] = {{"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"MAT4", 16}};
        int n = 0;
        for (const auto& t : types)
            if (type && !std::strcmp(type, t.name)) n = t.n;
        const int kind = whole(a, "componentType", 0);
        const size_t count = size_t(whole(a, "count", 0)), one = kind == 5120 || kind == 5121 ? 1 : kind == 5122 || kind == 5123 ? 2 : kind == 5125 || kind == 5126 ? 4 : 0;
        if (n != each || !one || !count || count > most) return false;
        size_t length = 0, stride = 0;
        const uint8_t* d = view(whole(a, "bufferView"), length, stride);
        const size_t from = size_t(whole(a, "byteOffset", 0)), item = one * size_t(n);
        if (!stride) stride = item;
        if (!d || from > length || item > length - from || (count - 1) > (length - from - item) / stride) return false;
        const bool normal = cJSON_IsTrue(get(a, "normalized"));
        out.resize(count * size_t(n));
        for (size_t i = 0; i < count; i++)
            for (int c = 0; c < n; c++) {
                const uint8_t* p = d + from + i * stride + size_t(c) * one;
                float v = 0;
                if (kind == 5126) std::memcpy(&v, p, 4);
                else if (kind == 5121) v = float(*p) * (normal ? 1 / 255.f : 1);
                else if (kind == 5120) v = float(int8_t(*p)) * (normal ? 1 / 127.f : 1);
                else if (kind == 5123) v = float(p[0] | p[1] << 8) * (normal ? 1 / 65535.f : 1);
                else if (kind == 5122) v = float(int16_t(p[0] | p[1] << 8)) * (normal ? 1 / 32767.f : 1);
                else v = float(uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24);
                if (!std::isfinite(v)) return false;
                out[i * size_t(n) + size_t(c)] = v;
            }
        return true;
    }
    bool vectors(int index, std::vector<Vec3>& out, size_t count) const {
        std::vector<float> f;
        if (!take(index, 3, f, kMostVertices) || f.size() != count * 3) return false;
        out.resize(count);
        for (size_t i = 0; i < count; i++) out[i] = {f[i * 3], f[i * 3 + 1], f[i * 3 + 2]};
        return true;
    }
};

const char* part(const File& f, const cJSON* p, Model& m, Part& out) {
    if (whole(p, "mode", 4) != 4) return "a mesh is not of triangles";
    if (get(get(p, "extensions"), "KHR_draco_mesh_compression")) return "Draco is not supported: export with no compression";
    const cJSON* a = get(p, "attributes");
    std::vector<float> v;
    if (!f.take(whole(a, "POSITION"), 3, v, kMostVertices)) return "a mesh has no positions that can be read";
    const size_t n = v.size() / 3;
    m.vertices += n;
    if (m.vertices > kMostVertices) return "too many vertices";
    out.vertices.resize(n);
    for (size_t i = 0; i < n; i++) out.vertices[i].at = {v[i * 3], v[i * 3 + 1], v[i * 3 + 2]};
    if (f.take(whole(a, "TEXCOORD_0"), 2, v, kMostVertices) && v.size() == n * 2)
        for (size_t i = 0; i < n; i++) out.vertices[i].u = v[i * 2], out.vertices[i].v = v[i * 2 + 1];
    if (get(p, "indices")) {
        if (!f.take(whole(p, "indices"), 1, v, kMostVertices * 6) || v.size() % 3) return "a mesh's triangles cannot be read";
        for (float x : v) {
            if (x < 0 || size_t(x) >= n) return "a triangle goes out of its mesh";
            out.indices.push_back(uint32_t(x));
        }
    } else
        for (size_t i = 0; i + 2 < n; i += 3) out.indices.insert(out.indices.end(), {uint32_t(i), uint32_t(i + 1), uint32_t(i + 2)});
    m.triangles += out.indices.size() / 3;
    meshopt_optimizeVertexCache(out.indices.data(), out.indices.data(), out.indices.size(), n);  // in the order in which the card works the least
    std::vector<Vec3> normals;
    if (f.vectors(whole(a, "NORMAL"), normals, n)) {
        for (size_t i = 0; i < n; i++) out.vertices[i].normal = normals[i];
    } else {
        for (size_t i = 0; i + 2 < out.indices.size(); i += 3) {
            Vertex &p0 = out.vertices[out.indices[i]], &p1 = out.vertices[out.indices[i + 1]], &p2 = out.vertices[out.indices[i + 2]];
            const Vec3 c = cross(p1.at - p0.at, p2.at - p0.at);
            for (Vertex* q : {&p0, &p1, &p2}) q->normal = q->normal + c;
        }
        for (Vertex& q : out.vertices) q.normal = unit(q.normal);
    }
    std::vector<float> j, w;
    if (f.take(whole(a, "JOINTS_0"), 4, j, kMostVertices) && f.take(whole(a, "WEIGHTS_0"), 4, w, kMostVertices) && j.size() == n * 4 && w.size() == n * 4) {
        for (size_t i = 0; i < n; i++) {
            float sum = 0;
            for (size_t c = 0; c < 4; c++) sum += std::max(0.f, w[i * 4 + c]);
            for (size_t c = 0; c < 4; c++) {
                if (j[i * 4 + c] > 255) return "too many joints";
                out.joints.push_back(uint8_t(j[i * 4 + c]));
                out.weights.push_back(sum > 1e-6f ? std::max(0.f, w[i * 4 + c]) / sum : c == 0);
            }
        }
    }
    if (f.take(whole(a, "TEXCOORD_1"), 2, v, kMostVertices) && v.size() == n * 2) out.light = v;
    if (f.take(whole(a, "COLOR_0"), 4, v, kMostVertices) && v.size() == n * 4)
        for (size_t i = 0; i < n; i++) out.shade.push_back(uint8_t(std::clamp(v[i * 4] > 1 ? v[i * 4] : v[i * 4] * 255, 0.f, 255.f)));
    const cJSON* t;
    cJSON_ArrayForEach(t, get(p, "targets")) {
        if (out.shapes.size() >= 96 || out.shapes.size() * n > 1500000) return "too many shapes";
        Part::Shape s;
        if (!f.vectors(whole(t, "POSITION"), s.at, n)) s.at.assign(n, {});
        if (!f.vectors(whole(t, "NORMAL"), s.normal, n)) s.normal.clear();
        out.shapes.push_back(std::move(s));
    }
    out.material = whole(p, "material");
    return nullptr;
}
}  // namespace

int Model::node(const std::string& name) const {
    for (size_t i = 0; i < nodes.size(); i++)
        if (nodes[i].name == name) return int(i);
    return -1;
}
int Model::clip(const std::string& name) const {
    for (size_t i = 0; i < clips.size(); i++)
        if (clips[i].name == name) return int(i);
    return -1;
}

namespace {
// A node that comes as a matrix, taken apart.
void apart(const float* m, Node& n) {
    Vec3 x{m[0], m[1], m[2]}, y{m[4], m[5], m[6]}, z{m[8], m[9], m[10]};
    n.move = {m[12], m[13], m[14]}, n.scale = {std::sqrt(dot(x, x)), std::sqrt(dot(y, y)), std::sqrt(dot(z, z))};
    if (dot(cross(x, y), z) < 0) n.scale.x = -n.scale.x;
    x = x * (1 / (std::fabs(n.scale.x) > 1e-9f ? n.scale.x : 1)), y = y * (1 / (n.scale.y > 1e-9f ? n.scale.y : 1)), z = z * (1 / (n.scale.z > 1e-9f ? n.scale.z : 1));
    n.turn = quatOf(x, y, z);
}
// What a VRM says of itself: which bone is which, and what its face does with its shapes.
void vrm(const cJSON* root, Model& m) {
    const cJSON *all = get(root, "extensions"), *one = get(all, "VRMC_vrm"), *old = get(all, "VRM"), *moves = get(all, "VRMC_vrm_animation"), *e, *b;
    auto bone = [&](const char* name, const cJSON* at) {
        const int n = whole(at, "node");
        if (name && n >= 0 && n < int(m.nodes.size()) && m.human.size() < 80) m.human[std::string(name).substr(0, 40)] = n;
    };
    auto bind = [&](Expression& x, int mesh, int shape, float w) {
        if (mesh >= 0 && mesh < int(m.meshes.size()) && shape >= 0 && size_t(shape) < m.meshes[size_t(mesh)].shapeWeights.size() && x.binds.size() < 64) x.binds.push_back({mesh, shape, std::clamp(w, 0.f, 1.f)});
    };
    if (one || moves) {
        m.kind = one ? "VRM 1" : "VRM Animation";
        cJSON_ArrayForEach(e, get(get(one ? one : moves, "humanoid"), "humanBones")) bone(e->string, e);
        for (const char* set : {"preset", "custom"}) cJSON_ArrayForEach(e, get(get(one, "expressions"), set)) {
                Expression x;
                x.name = e->string ? std::string(e->string).substr(0, 60) : "";
                cJSON_ArrayForEach(b, get(e, "morphTargetBinds")) {
                    const int n = whole(b, "node");
                    const cJSON* w = get(b, "weight");
                    if (n >= 0 && n < int(m.nodes.size())) bind(x, m.nodes[size_t(n)].mesh, whole(b, "index"), cJSON_IsNumber(w) ? float(w->valuedouble) : 1);
                }
                if (!x.binds.empty() && m.expressions.size() < 64) m.expressions.push_back(std::move(x));
            }
    } else if (old) {
        m.kind = "VRM 0";
        cJSON_ArrayForEach(e, get(get(old, "humanoid"), "humanBones")) bone(cJSON_GetStringValue(get(e, "bone")), e);
        // Its thumb was called otherwise.
        for (const char* s : {"left", "right"}) {
            const std::string p = std::string(s) + "ThumbProximal", i = std::string(s) + "ThumbIntermediate", c = std::string(s) + "ThumbMetacarpal";
            if (m.human.count(i)) m.human[c] = m.human.count(p) ? m.human[p] : m.human[i], m.human[p] = m.human[i], m.human.erase(i);
        }
        static const std::map<std::string, const char*> now{{"a", "aa"}, {"i", "ih"}, {"u", "ou"}, {"e", "ee"}, {"o", "oh"}, {"joy", "happy"}, {"sorrow", "sad"}, {"fun", "relaxed"}, {"blink", "blink"}, {"angry", "angry"}, {"blink_l", "blinkLeft"}, {"blink_r", "blinkRight"}};
        cJSON_ArrayForEach(e, get(get(old, "blendShapeMaster"), "blendShapeGroups")) {
            const char *preset = cJSON_GetStringValue(get(e, "presetName")), *name = cJSON_GetStringValue(get(e, "name"));
            const auto k = now.find(preset ? preset : "");
            Expression x;
            x.name = k != now.end() ? k->second : name ? std::string(name).substr(0, 60) : "";
            cJSON_ArrayForEach(b, get(e, "binds")) {
                const cJSON* w = get(b, "weight");
                bind(x, whole(b, "mesh"), whole(b, "index"), cJSON_IsNumber(w) ? float(w->valuedouble) / 100 : 1);
            }
            if (!x.binds.empty() && !x.name.empty() && m.expressions.size() < 64) m.expressions.push_back(std::move(x));
        }
    }
}
}  // namespace

bool parseGlb(const uint8_t* d, size_t size, Model& m, std::string& error, bool motions) {
    static std::atomic<unsigned long long> made{0};
    m = Model();
    m.serial = ++made;
    auto no = [&](const std::string& why) { return error = why, m = Model(), false; };
    auto u32 = [&](size_t at) { return uint32_t(d[at]) | uint32_t(d[at + 1]) << 8 | uint32_t(d[at + 2]) << 16 | uint32_t(d[at + 3]) << 24; };
    if (size < 28 || std::memcmp(d, "glTF", 4) || u32(4) != 2) return no("not a glTF 2.0 file in one piece (.glb)");
    const size_t text = u32(12);
    if (u32(16) != 0x4E4F534A || text > size - 20) return no("the file is cut");
    Json j = parseJson(std::string(reinterpret_cast<const char*>(d + 20), text));
    if (!j) return no("its description cannot be read");
    File f;
    f.root = j.get();
    if (const size_t at = 20 + text; at + 8 <= size && u32(at + 4) == 0x004E4942 && u32(at) <= size - at - 8) f.bin = d + at + 8, f.size = u32(at);
    const cJSON* e;
    cJSON_ArrayForEach(e, get(f.root, "extensionsRequired")) {
        const char* n = cJSON_GetStringValue(e);
        if (n && std::strcmp(n, "KHR_materials_unlit") && std::strcmp(n, "KHR_materials_emissive_strength")) return no(std::string("it needs ") + std::string(n).substr(0, 60));
    }
    // Pictures: the first one that each material names.
    std::map<int, int> pictures;
    auto picture = [&](const cJSON* slot) {
        const cJSON* t = cJSON_GetArrayItem(get(f.root, "textures"), whole(slot, "index", 1 << 28));
        const int source = whole(t, "source");
        if (source < 0) return -1;
        if (auto i = pictures.find(source); i != pictures.end()) return i->second;
        size_t length = 0, stride = 0;
        const uint8_t* p = f.view(whole(cJSON_GetArrayItem(get(f.root, "images"), source), "bufferView"), length, stride);
        media::Picture pic;
        std::string why;
        int at = -1;
        if (p && m.pictures.size() < 32 && media::readPicture(p, length, pic, why)) at = int(m.pictures.size()), m.pictures.push_back(std::move(pic));
        return pictures[source] = at;
    };
    cJSON_ArrayForEach(e, get(f.root, "materials")) {
        Material k;
        const cJSON* pbr = get(e, "pbrMetallicRoughness");
        float c[4] = {1, 1, 1, 1}, g[3] = {0, 0, 0};
        floats(get(pbr, "baseColorFactor"), c, 4), floats(get(e, "emissiveFactor"), g, 3);
        k.r = c[0], k.g = c[1], k.b = c[2], k.a = c[3];
        const cJSON *metal = get(pbr, "metallicFactor"), *rough = get(pbr, "roughnessFactor"), *power = get(get(get(e, "extensions"), "KHR_materials_emissive_strength"), "emissiveStrength");
        k.metal = cJSON_IsNumber(metal) ? std::clamp(float(metal->valuedouble), 0.f, 1.f) : 1, k.rough = cJSON_IsNumber(rough) ? std::clamp(float(rough->valuedouble), .04f, 1.f) : 1;
        const float strong = cJSON_IsNumber(power) ? std::clamp(float(power->valuedouble), 0.f, 20.f) : 1;
        k.glowR = g[0] * strong, k.glowG = g[1] * strong, k.glowB = g[2] * strong;
        k.picture = picture(get(pbr, "baseColorTexture"));
        k.normal = picture(get(e, "normalTexture")), k.surface = picture(get(pbr, "metallicRoughnessTexture"));
        const cJSON* mirror = get(get(e, "extras"), "mirror");
        k.mirror = cJSON_IsNumber(mirror) ? std::clamp(float(mirror->valuedouble), 0.f, 1.f) : 0;
        if (const char* called = cJSON_GetStringValue(get(e, "name"))) k.name = std::string(called).substr(0, 60);
        k.bothSides = cJSON_IsTrue(get(e, "doubleSided"));
        const char* mode = cJSON_GetStringValue(get(e, "alphaMode"));
        k.blend = mode && std::strcmp(mode, "OPAQUE");
        m.materials.push_back(k);
        if (m.materials.size() > 64) return no("too many materials");
    }
    cJSON_ArrayForEach(e, get(f.root, "meshes")) {
        Mesh mesh;
        const cJSON *p, *n;
        cJSON_ArrayForEach(p, get(e, "primitives")) {
            Part one;
            if (const char* why = part(f, p, m, one)) return no(why);
            if (one.material >= int(m.materials.size())) one.material = -1;
            mesh.parts.push_back(std::move(one));
        }
        size_t shapes = 0;
        for (const Part& one : mesh.parts) shapes = std::max(shapes, one.shapes.size());
        mesh.shapeWeights.assign(shapes, 0);
        cJSON_ArrayForEach(n, get(get(e, "extras"), "targetNames")) mesh.shapeNames.push_back(cJSON_IsString(n) ? n->valuestring : "");
        mesh.shapeNames.resize(shapes);
        size_t i = 0;
        cJSON_ArrayForEach(n, get(e, "weights")) if (i < shapes && cJSON_IsNumber(n)) mesh.shapeWeights[i++] = float(n->valuedouble);
        m.meshes.push_back(std::move(mesh));
    }
    cJSON_ArrayForEach(e, get(f.root, "nodes")) {
        Node n;
        if (const char* name = cJSON_GetStringValue(get(e, "name"))) n.name = std::string(name).substr(0, 80);
        n.mesh = whole(e, "mesh"), n.skin = whole(e, "skin");
        float t[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
        floats(get(e, "translation"), t, 3), floats(get(e, "rotation"), q, 4), floats(get(e, "scale"), s, 3);
        n.move = {t[0], t[1], t[2]}, n.scale = {s[0], s[1], s[2]}, n.turn = unit(Quat{q[0], q[1], q[2], q[3]});
        if (float w[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; get(e, "matrix")) floats(get(e, "matrix"), w, 16), apart(w, n);
        for (float x : {n.move.x, n.move.y, n.move.z, n.scale.x, n.scale.y, n.scale.z, n.turn.x, n.turn.w})
            if (!std::isfinite(x)) return no("a node is nowhere");
        const cJSON* c;
        cJSON_ArrayForEach(c, get(e, "children")) if (cJSON_IsNumber(c)) n.children.push_back(int(c->valuedouble));
        if (n.mesh >= int(m.meshes.size())) return no("a node names a mesh that is not there");
        m.nodes.push_back(std::move(n));
        if (m.nodes.size() > 1024) return no("too many nodes");
    }
    for (size_t i = 0; i < m.nodes.size(); i++)
        for (int c : m.nodes[i].children) {
            if (c < 0 || c >= int(m.nodes.size()) || m.nodes[size_t(c)].parent >= 0 || c == int(i)) return no("its nodes are not a tree");
            m.nodes[size_t(c)].parent = int(i);
        }
    for (size_t i = 0; i < m.nodes.size(); i++)
        if (m.nodes[i].parent < 0) m.order.push_back(int(i));
    for (size_t k = 0; k < m.order.size(); k++)
        for (int c : m.nodes[size_t(m.order[k])].children) m.order.push_back(c);
    if (m.order.size() != m.nodes.size()) return no("its nodes are not a tree");
    cJSON_ArrayForEach(e, get(f.root, "skins")) {
        Skin s;
        const cJSON* k;
        cJSON_ArrayForEach(k, get(e, "joints")) {
            if (!cJSON_IsNumber(k) || k->valuedouble < 0 || k->valuedouble >= double(m.nodes.size())) return no("a skin names a joint that is not there");
            s.joints.push_back(int(k->valuedouble));
        }
        if (s.joints.empty() || s.joints.size() > kMostJoints) return no("too many joints");
        std::vector<float> v;
        s.inverse.resize(s.joints.size());
        if (get(e, "inverseBindMatrices")) {
            if (!f.take(whole(e, "inverseBindMatrices"), 16, v, kMostJoints) || v.size() != s.joints.size() * 16) return no("a skin cannot be read");
            for (size_t i = 0; i < s.joints.size(); i++) std::memcpy(s.inverse[i].m, &v[i * 16], 64);
        }
        m.skins.push_back(std::move(s));
    }
    for (const Node& n : m.nodes) {
        if (n.skin >= int(m.skins.size())) return no("a node names a skin that is not there");
        if (n.skin >= 0 && n.mesh >= 0)
            for (const Part& p : m.meshes[size_t(n.mesh)].parts)
                for (uint8_t x : p.joints)
                    if (x >= m.skins[size_t(n.skin)].joints.size()) return no("a vertex names a joint that is not there");
    }
    cJSON_ArrayForEach(e, get(f.root, "animations")) {
        Clip c;
        if (const char* name = cJSON_GetStringValue(get(e, "name"))) c.name = std::string(name).substr(0, 80);
        const cJSON* k;
        cJSON_ArrayForEach(k, get(e, "channels")) {
            const cJSON *target = get(k, "target"), *s = cJSON_GetArrayItem(get(e, "samplers"), whole(k, "sampler", 1 << 28));
            const char *path = cJSON_GetStringValue(get(target, "path")), *how = cJSON_GetStringValue(get(s, "interpolation"));
            Channel h;
            h.node = whole(target, "node");
            if (!path || !s || h.node < 0 || h.node >= int(m.nodes.size())) continue;
            h.how = how && !std::strcmp(how, "STEP") ? Channel::How::Step : how && !std::strcmp(how, "CUBICSPLINE") ? Channel::How::Cubic : Channel::How::Linear;
            if (!f.take(whole(s, "input"), 1, h.times, 20000) || !std::is_sorted(h.times.begin(), h.times.end())) return no("an animation's times cannot be read");
            const bool shapes = !std::strcmp(path, "weights"), turns = !std::strcmp(path, "rotation");
            h.what = shapes ? Channel::What::Shapes : turns ? Channel::What::Turn : !std::strcmp(path, "scale") ? Channel::What::Scale : Channel::What::Move;
            const int mesh = m.nodes[size_t(h.node)].mesh;
            h.each = shapes ? mesh >= 0 ? int(m.meshes[size_t(mesh)].shapeWeights.size()) : 0 : turns ? 4 : 3;
            if (!h.each) continue;
            const size_t want = h.times.size() * size_t(h.each) * (h.how == Channel::How::Cubic ? 3 : 1);
            if (!f.take(whole(s, "output"), shapes ? 1 : h.each, h.values, 2000000) || h.values.size() != want) return no("an animation cannot be read");
            c.seconds = std::max(c.seconds, h.times.back());
            c.channels.push_back(std::move(h));
        }
        const cJSON *more = get(e, "extras"), *far = get(more, "stride");
        c.loop = !cJSON_IsFalse(get(more, "loop")), c.added = cJSON_IsTrue(get(more, "added")), c.stride = cJSON_IsNumber(far) ? std::clamp(float(far->valuedouble), 0.f, 20.f) : 0;
        m.clips.push_back(std::move(c));
        if (m.clips.size() > 200) return no("too many animations");
    }
    vrm(f.root, m);
    if (motions) return m.clips.empty() ? no("there is no movement in it") : true;
    // Its size, as it stands in the file.
    Pose pose(m);
    pose.settle();
    std::vector<Vertex> v;
    m.low = {1e9f, 1e9f, 1e9f}, m.high = {-1e9f, -1e9f, -1e9f};
    for (size_t i = 0; i < m.nodes.size(); i++)
        if (m.nodes[i].mesh >= 0)
            for (const Part& p : m.meshes[size_t(m.nodes[i].mesh)].parts) {
                pose.bend(int(i), p, v);
                for (const Vertex& q : v) {
                    m.low = {std::min(m.low.x, q.at.x), std::min(m.low.y, q.at.y), std::min(m.low.z, q.at.z)};
                    m.high = {std::max(m.high.x, q.at.x), std::max(m.high.y, q.at.y), std::max(m.high.z, q.at.z)};
                }
            }
    if (!m.triangles || !(m.high.y > m.low.y) || !(m.high.y - m.low.y < 1e6f)) return no("there is nothing to see in it");
    return true;
}

void simplify(Part& p, float cell) {
    p.few.clear();
    if (cell <= 0 || p.indices.size() < 600) return;
    // meshoptimizer takes away the triangles whose lack is seen the least, up to a third of them or to where it would be seen.
    std::vector<uint32_t> out(p.indices.size());
    const size_t n = meshopt_simplify(out.data(), p.indices.data(), p.indices.size(), &p.vertices[0].at.x, p.vertices.size(), sizeof(Vertex), p.indices.size() / 9 * 3, cell, meshopt_SimplifyErrorAbsolute, nullptr);
    if (!n || n * 10 > p.indices.size() * 8) return;  // it is not worth it
    out.resize(n);
    meshopt_optimizeVertexCache(out.data(), out.data(), n, p.vertices.size());
    p.few = std::move(out);
}

bool attach(Model& to, const Model& what, int node, Vec3 move, Quat turn, Vec3 scale) {
    if (node >= int(to.nodes.size()) || to.vertices + what.vertices > kMostVertices || to.nodes.size() + what.nodes.size() > 1024 || to.materials.size() + what.materials.size() > 96) return false;
    const int nodes = int(to.nodes.size()), meshes = int(to.meshes.size()), materials = int(to.materials.size()), pictures = int(to.pictures.size());
    Node hook;
    hook.name = "wear", hook.parent = node, hook.move = move, hook.turn = turn, hook.scale = scale;
    to.nodes.push_back(hook), to.order.push_back(nodes);
    if (node >= 0) to.nodes[size_t(node)].children.push_back(nodes);
    for (Node n : what.nodes) {
        n.parent = n.parent < 0 ? nodes : n.parent + nodes + 1;
        if (n.mesh >= 0) n.mesh += meshes;
        n.skin = -1, n.name = "wear:" + n.name;  // what is worn is stiff, and its names are not the character's
        for (int& c : n.children) c += nodes + 1;
        to.nodes.push_back(n);
    }
    for (int o : what.order) to.order.push_back(o + nodes + 1);
    for (Mesh m : what.meshes) {
        m.shapeNames.clear(), m.shapeWeights.clear();
        for (Part& p : m.parts) {
            p.shapes.clear(), p.joints.clear(), p.weights.clear();
            if (p.material >= 0) p.material += materials;
        }
        to.meshes.push_back(std::move(m));
    }
    for (Material m : what.materials) {
        for (int* k : {&m.picture, &m.normal, &m.surface})
            if (*k >= 0) *k += pictures;
        to.materials.push_back(m);
    }
    to.pictures.insert(to.pictures.end(), what.pictures.begin(), what.pictures.end());
    to.triangles += what.triangles, to.vertices += what.vertices;
    return true;
}

namespace {
bool fromBase64(const char* s, std::vector<uint8_t>& out) {
    uint32_t v = 0;
    int n = 0;
    for (; *s && *s != '='; s++) {
        const char c = *s;
        const int k = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (k < 0) return false;
        v = v << 6 | uint32_t(k), n += 6;
        if (n >= 8) n -= 8, out.push_back(uint8_t(v >> n));
        if (out.size() > kMostFile) return false;
    }
    return true;
}
}  // namespace

bool packGltf(const std::string& path, std::vector<uint8_t>& glb, std::string& error) {
    const size_t slash = path.find_last_of('/');
    const std::string folder = slash == std::string::npos ? "." : path.substr(0, slash);
    std::vector<uint8_t> raw, bin;
    if (!readFile(path, raw, 16u << 20)) return error = "it cannot be read", false;
    Json j = parseJson(std::string(raw.begin(), raw.end()));
    if (!j) return error = "its description cannot be read", false;
    auto piece = [&](const cJSON* o, std::vector<uint8_t>& out) {
        const char* uri = cJSON_GetStringValue(get(o, "uri"));
        if (!uri) return error = "a file of it is not named", false;
        if (!std::strncmp(uri, "data:", 5)) {
            const char* comma = std::strstr(uri, ";base64,");
            return comma && fromBase64(comma + 8, out) ? true : (error = "what it has inside cannot be read", false);
        }
        std::string name;
        for (const char* c = uri; *c; c++) {
            unsigned v;
            if (*c == '%' && std::sscanf(c + 1, "%2x", &v) == 1) name += char(v), c += 2;
            else name += *c;
        }
        if (name.find("..") != std::string::npos || name[0] == '/' || name.find('\\') != std::string::npos || name.find(':') != std::string::npos) return error = "it names a file out of its folder", false;
        if (!readFile(folder + "/" + name, out, kMostFile)) return error = name + " is not beside it", false;
        return true;
    };
    std::vector<size_t> begins;
    cJSON* e;
    cJSON_ArrayForEach(e, get(j.get(), "buffers")) {
        std::vector<uint8_t> d;
        if (!piece(e, d)) return false;
        while (bin.size() % 4) bin.push_back(0);
        begins.push_back(bin.size());
        bin.insert(bin.end(), d.begin(), d.end());
        if (bin.size() > kMostFile) return error = "it is too big", false;
    }
    cJSON* views = cJSON_GetObjectItemCaseSensitive(j.get(), "bufferViews");
    if (!views) views = cJSON_AddArrayToObject(j.get(), "bufferViews");
    cJSON_ArrayForEach(e, views) {
        const int b = whole(e, "buffer"), at = whole(e, "byteOffset", 0);
        if (b < 0 || size_t(b) >= begins.size()) return error = "a piece of it is not there", false;
        cJSON_DeleteItemFromObjectCaseSensitive(e, "buffer"), cJSON_DeleteItemFromObjectCaseSensitive(e, "byteOffset");
        cJSON_AddNumberToObject(e, "buffer", 0), cJSON_AddNumberToObject(e, "byteOffset", double(begins[size_t(b)]) + at);
    }
    cJSON_ArrayForEach(e, get(j.get(), "images")) {
        if (get(e, "bufferView")) continue;
        std::vector<uint8_t> d;
        if (!piece(e, d)) return false;
        while (bin.size() % 4) bin.push_back(0);
        cJSON* v = cJSON_CreateObject();
        cJSON_AddNumberToObject(v, "buffer", 0), cJSON_AddNumberToObject(v, "byteOffset", double(bin.size())), cJSON_AddNumberToObject(v, "byteLength", double(d.size()));
        cJSON_AddItemToArray(views, v);
        cJSON_DeleteItemFromObjectCaseSensitive(e, "uri"), cJSON_AddNumberToObject(e, "bufferView", cJSON_GetArraySize(views) - 1);
        bin.insert(bin.end(), d.begin(), d.end());
        if (bin.size() > kMostFile) return error = "it is too big", false;
    }
    while (bin.size() % 4) bin.push_back(0);
    cJSON_DeleteItemFromObjectCaseSensitive(j.get(), "buffers");
    cJSON* one = cJSON_CreateObject();
    cJSON_AddNumberToObject(one, "byteLength", double(bin.size())), cJSON_AddItemToArray(cJSON_AddArrayToObject(j.get(), "buffers"), one);
    std::string t = text(j.get());
    while (t.size() % 4) t += ' ';
    glb.clear();
    auto word = [&](size_t v) { for (int i = 0; i < 4; i++) glb.push_back(uint8_t(v >> (8 * i))); };
    word(0x46546C67), word(2), word(28 + t.size() + bin.size()), word(t.size()), word(0x4E4F534A);
    glb.insert(glb.end(), t.begin(), t.end()), word(bin.size()), word(0x004E4942), glb.insert(glb.end(), bin.begin(), bin.end());
    return true;
}

bool loadGlb(const std::string& path, Model& out, std::string& error, bool motions) {
    std::vector<uint8_t> d;
    if (!readFile(path, d, kMostFile)) return error = "it cannot be read", false;
    return parseGlb(d.data(), d.size(), out, error, motions);
}

Pose::Pose(const Model& model) : model_(model), local_(model.nodes.size()), world_(model.nodes.size()) { rest(), settle(); }

void Pose::rest() {
    for (size_t i = 0; i < local_.size(); i++) local_[i] = {model_.nodes[i].move, model_.nodes[i].scale, model_.nodes[i].turn};
    shapes_.clear();
    for (const Mesh& m : model_.meshes) shapes_.push_back(m.shapeWeights);
}

void Pose::play(int clip, double at, float weight, bool loop) {
    if (clip < 0 || clip >= int(model_.clips.size()) || weight <= 0) return;
    const Clip& c = model_.clips[size_t(clip)];
    const float t = c.seconds <= 0 ? 0 : loop ? float(std::fmod(std::max(0., at), double(c.seconds))) : std::min(float(std::max(0., at)), c.seconds);
    for (const Channel& h : c.channels) {
        const size_t n = h.times.size(), next = size_t(std::upper_bound(h.times.begin(), h.times.end(), t) - h.times.begin()), b = std::min(next, n - 1), a = next ? next - 1 : 0, each = size_t(h.each);
        const float span = h.times[b] - h.times[a];
        float k = b == a || span <= 0 ? 0 : (t - h.times[a]) / span;
        if (h.how == Channel::How::Step) k = 0;
        const bool cubic = h.how == Channel::How::Cubic;
        const size_t row = each * (cubic ? 3 : 1), skip = cubic ? each : 0;
        float v[24];
        if (each > 24) continue;
        for (size_t i = 0; i < each; i++) {
            const float p = h.values[a * row + skip + i], q = h.values[b * row + skip + i];
            if (!cubic) v[i] = h.what == Channel::What::Turn ? 0 : p + (q - p) * k;
            else {
                const float out = h.values[a * row + 2 * each + i] * span, in = h.values[b * row + i] * span, k2 = k * k, k3 = k2 * k;
                v[i] = (2 * k3 - 3 * k2 + 1) * p + (k3 - 2 * k2 + k) * out + (-2 * k3 + 3 * k2) * q + (k3 - k2) * in;
            }
        }
        Local& l = local_[size_t(h.node)];
        if (h.what == Channel::What::Turn) {
            const float *p = &h.values[a * row], *q = &h.values[b * row];
            const Quat to = cubic ? unit(Quat{v[0], v[1], v[2], v[3]}) : slerp({p[0], p[1], p[2], p[3]}, {q[0], q[1], q[2], q[3]}, k);
            l.turn = weight >= 1 ? to : slerp(l.turn, to, weight);
        } else if (h.what == Channel::What::Shapes) {
            std::vector<float>& s = shapes_[size_t(model_.nodes[size_t(h.node)].mesh)];
            for (size_t i = 0; i < std::min(each, s.size()); i++) s[i] += (v[i] - s[i]) * std::min(1.f, weight);
        } else {
            Vec3& to = h.what == Channel::What::Move ? l.move : l.scale;
            to = to + (Vec3{v[0], v[1], v[2]} - to) * std::min(1.f, weight);
        }
    }
}

void Pose::add(int node, Quat t) {
    if (node >= 0 && node < int(local_.size())) local_[size_t(node)].turn = unit(local_[size_t(node)].turn * t);
}
void Pose::move(int node, Vec3 by) {
    if (node >= 0 && node < int(local_.size())) local_[size_t(node)].move = local_[size_t(node)].move + by;
}
void Pose::shape(const std::string& name, float weight) {
    for (const Expression& e : model_.expressions)
        if (e.name == name) {  // several at once, over what others have asked of them
            for (const Expression::Bind& b : e.binds) {
                float& s = shapes_[size_t(b.mesh)][size_t(b.shape)];
                s = std::min(1.f, s + b.weight * weight);
            }
            return;
        }
    for (size_t m = 0; m < model_.meshes.size(); m++)
        for (size_t i = 0; i < model_.meshes[m].shapeNames.size(); i++)
            if (model_.meshes[m].shapeNames[i] == name) shapes_[m][i] = weight;
}
bool Pose::hasShape(const std::string& name) const {
    for (const Expression& e : model_.expressions)
        if (e.name == name) return true;
    for (const Mesh& m : model_.meshes)
        if (std::find(m.shapeNames.begin(), m.shapeNames.end(), name) != m.shapeNames.end()) return true;
    return false;
}

void Pose::rows(const Skin& k, std::vector<float>& out) const {
    out.resize(k.joints.size() * 12);
    for (size_t i = 0; i < k.joints.size(); i++) {
        const Mat4 b = world_[size_t(k.joints[i])] * k.inverse[i];
        for (size_t r = 0; r < 3; r++)
            for (size_t c = 0; c < 4; c++) out[i * 12 + r * 4 + c] = b.m[c * 4 + r];
    }
}

void Pose::settle() {
    for (int i : model_.order) {
        const Local& l = local_[size_t(i)];
        const Mat4 own = compose(l.move, l.turn, l.scale);
        const int p = model_.nodes[size_t(i)].parent;
        world_[size_t(i)] = p < 0 ? own : world_[size_t(p)] * own;
    }
}

void Pose::bend(int node, const Part& part, std::vector<Vertex>& out) const {
    out = part.vertices;
    const Node& n = model_.nodes[size_t(node)];
    const std::vector<float>& s = shapes_[size_t(n.mesh)];
    for (size_t k = 0; k < std::min(part.shapes.size(), s.size()); k++) {
        if (std::fabs(s[k]) < .002f) continue;
        const Part::Shape& h = part.shapes[k];
        for (size_t i = 0; i < out.size(); i++) out[i].at = out[i].at + h.at[i] * s[k];
        if (!h.normal.empty())
            for (size_t i = 0; i < out.size(); i++) out[i].normal = out[i].normal + h.normal[i] * s[k];
    }
    if (n.skin >= 0 && !part.joints.empty()) {  // a skin says where it is by itself: the node that holds it does not count
        const Skin& k = model_.skins[size_t(n.skin)];
        Mat4 bones[kMostJoints];
        for (size_t i = 0; i < k.joints.size(); i++) bones[i] = world_[size_t(k.joints[i])] * k.inverse[i];
        for (size_t i = 0; i < out.size(); i++) {
            Vec3 at, normal;
            for (size_t c = 0; c < 4; c++)
                if (const float w = part.weights[i * 4 + c]; w > 0) {
                    const Mat4& b = bones[part.joints[i * 4 + c]];
                    at = at + b.point(out[i].at) * w, normal = normal + b.way(out[i].normal) * w;
                }
            out[i].at = at, out[i].normal = unit(normal);
        }
        return;
    }
    const Mat4& w = world_[size_t(node)];
    for (Vertex& v : out) v.at = w.point(v.at), v.normal = unit(w.way(v.normal));
}
}  // namespace mnx::model
