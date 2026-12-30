// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <vector>

#include "world/world.h"

namespace mnx::world {
struct Point {
    float x = 0, z = 0;
};
// Where one can walk: the floor in squares of 10 centimetres, without what stands on it.
class Floor {
public:
    static constexpr float kCell = .10f;
    void set(const float floor[4], const std::vector<Block>& blocks, float body);  // body: half as wide as who walks
    bool free(float x, float z) const;
    Point nearest(float x, float z) const;          // the nearest one that is free
    // The way, straight where nothing is in between. Empty: there is none.
    std::vector<Point> way(Point from, Point to) const;
    bool straight(Point a, Point b) const;

private:
    int cell(float x, float z) const;
    Point middle(int cell) const { return {x0_ + (float(cell % across_) + .5f) * kCell, z0_ + (float(cell / across_) + .5f) * kCell}; }
    float x0_ = 0, z0_ = 0;
    int across_ = 0, down_ = 0;
    std::vector<bool> free_;
};
}  // namespace mnx::world
