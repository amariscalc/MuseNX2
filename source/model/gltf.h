// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "media/picture.h"
#include "model/math.h"

namespace mnx::model {
// A 3D character: glTF 2.0, in one file (.glb). It takes meshes of triangles with their skins, morph targets, materials
// (colour, metal, roughness, light of their own, and one picture) and animations. What it does not: Draco, sparse accessors,
// cameras, and files outside. https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html
struct Vertex {
    Vec3 at, normal;
    float u = 0, v = 0;
};
struct Material {
    float r = 1, g = 1, b = 1, a = 1, metal = 0, rough = .8f, glowR = 0, glowG = 0, glowB = 0;
    int picture = -1, normal = -1, surface = -1;  // surface: its green is the roughness, its blue the metal
    float mirror = 0;                             // how much of the room a floor gives back
    std::string name;
    bool bothSides = false, blend = false;
};
struct Part {  // a primitive: one material
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<uint8_t> joints;   // four for each vertex; empty: it has no skin
    std::vector<float> weights;
    std::vector<float> light;      // two for each vertex: where it is in a picture of baked light (TEXCOORD_1)
    std::vector<uint8_t> shade;    // one for each: how much light reaches its corners (COLOR_0)
    std::vector<uint32_t> few;     // the triangles for when it is seen small; empty: always the whole of it
    struct Shape {
        std::vector<Vec3> at, normal;
    };
    std::vector<Shape> shapes;     // morph targets
    int material = -1;
};
struct Mesh {
    std::vector<Part> parts;
    std::vector<std::string> shapeNames;
    std::vector<float> shapeWeights;
};
struct Node {
    std::string name;
    int parent = -1, mesh = -1, skin = -1;
    Vec3 move, scale{1, 1, 1};
    Quat turn;
    std::vector<int> children;
};
struct Skin {
    std::vector<int> joints;
    std::vector<Mat4> inverse;
};
struct Channel {
    enum class What { Move, Turn, Scale, Shapes } what = What::Move;
    enum class How { Linear, Step, Cubic } how = How::Linear;
    int node = 0, each = 3;
    std::vector<float> times, values;
};
struct Clip {
    std::string name;
    float seconds = 0;
    std::vector<Channel> channels;
    bool loop = true, added = false;  // added: what it says goes over what there is
    float stride = 0;                 // how far one turn of it goes, in legs
};
struct Expression {                   // of a VRM: several shapes at once
    std::string name;
    struct Bind { int mesh = 0, shape = 0; float weight = 1; };
    std::vector<Bind> binds;
};
struct Model {
    std::vector<Node> nodes;
    std::vector<int> order;  // parents first
    std::vector<Mesh> meshes;
    std::vector<Skin> skins;
    std::vector<Material> materials;
    std::vector<media::Picture> pictures;
    std::vector<Clip> clips;
    std::map<std::string, int> human;     // the bones that the file itself names, as VRM calls them
    std::vector<Expression> expressions;
    std::string kind;                     // VRM 0, VRM 1, VRM Animation, or empty
    unsigned long long serial = 0;        // no two are the same, though one takes the place of another in memory
    Vec3 low, high;          // as it stands
    size_t triangles = 0, vertices = 0;
    int node(const std::string& name) const;
    int clip(const std::string& name) const;
};
constexpr size_t kMostFile = 48u << 20, kMostVertices = 200000, kMostJoints = 256;
// `motions`: only its skeleton and its clips are wanted, and it may have nothing to see.
bool parseGlb(const uint8_t* data, size_t size, Model& out, std::string& error, bool motions = false);
// Fewer triangles for a part, on the vertices that it has: those that fall in the same cell become one.
void simplify(Part& part, float cell);
// Hangs a model from a node of another, as one more part of it. False: together they are too much.
bool attach(Model& to, const Model& what, int node, Vec3 move, Quat turn, Vec3 scale);
// A .gltf with its files beside it (or inside, as data:), made into one .glb. Only files of its own folder.
bool packGltf(const std::string& path, std::vector<uint8_t>& glb, std::string& error);
bool loadGlb(const std::string& path, Model& out, std::string& error, bool motions = false);

// How a model stands at a moment: mixes of its clips, turns that the program adds to some nodes, and the weights of its shapes.
class Pose {
public:
    explicit Pose(const Model& model);
    void rest();                                             // as in the file
    void play(int clip, double at, float weight, bool loop); // over what there is; weight 1 replaces it
    void add(int node, Quat turn);
    void move(int node, Vec3 by);
    void shape(const std::string& name, float weight);       // in every mesh that has it
    bool hasShape(const std::string& name) const;
    // Each node against its parent: what an animator works out (model/animator.h) goes in by here.
    struct Local {
        Vec3 move, scale;
        Quat turn;
    };
    Local& local(int node) { return local_[size_t(node)]; }
    const Local& local(int node) const { return local_[size_t(node)]; }
    // The matrices of a skin, three rows for each joint, as the card takes them.
    void rows(const Skin& skin, std::vector<float>& out) const;
    void settle();                                           // the matrices, once all has been said
    const Mat4& world(int node) const { return world_[size_t(node)]; }
    // The vertices of a part where they are now.
    void bend(int node, const Part& part, std::vector<Vertex>& out) const;

private:
    const Model& model_;
    std::vector<Local> local_;
    std::vector<Mat4> world_;
    std::vector<std::vector<float>> shapes_;  // by mesh
};
}  // namespace mnx::model
