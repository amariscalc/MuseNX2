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
    int picture = -1;
    bool bothSides = false, blend = false;
};
struct Part {  // a primitive: one material
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<uint8_t> joints;   // four for each vertex; empty: it has no skin
    std::vector<float> weights;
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
};
struct Model {
    std::vector<Node> nodes;
    std::vector<int> order;  // parents first
    std::vector<Mesh> meshes;
    std::vector<Skin> skins;
    std::vector<Material> materials;
    std::vector<media::Picture> pictures;
    std::vector<Clip> clips;
    Vec3 low, high;          // as it stands
    size_t triangles = 0, vertices = 0;
    int node(const std::string& name) const;
    int clip(const std::string& name) const;
};
constexpr size_t kMostFile = 48u << 20, kMostVertices = 200000, kMostJoints = 256;
bool parseGlb(const uint8_t* data, size_t size, Model& out, std::string& error);
bool loadGlb(const std::string& path, Model& out, std::string& error);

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
    void settle();                                           // the matrices, once all has been said
    const Mat4& world(int node) const { return world_[size_t(node)]; }
    // The vertices of a part where they are now.
    void bend(int node, const Part& part, std::vector<Vertex>& out) const;

private:
    struct Local {
        Vec3 move, scale;
        Quat turn;
    };
    const Model& model_;
    std::vector<Local> local_;
    std::vector<Mat4> world_;
    std::vector<std::vector<float>> shapes_;  // by mesh
};
}  // namespace mnx::model
