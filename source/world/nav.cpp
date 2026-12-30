// MuseNX2 — SPDX-License-Identifier: MIT
#include "world/nav.h"

#include <algorithm>
#include <cmath>
#include <queue>

namespace mnx::world {
void Floor::set(const float f[4], const std::vector<Block>& blocks, float body) {
    x0_ = f[0], z0_ = f[1];
    across_ = std::clamp(int((f[2] - f[0]) / kCell), 1, 240), down_ = std::clamp(int((f[3] - f[1]) / kCell), 1, 240);
    free_.assign(size_t(across_ * down_), true);
    for (int c = 0; c < across_ * down_; c++) {
        const Point p = middle(c);
        for (const Block& b : blocks) {
            const float s = std::sin(b.turn), k = std::cos(b.turn), dx = p.x - b.x, dz = p.z - b.z;
            // The turn is that of whoever sees it from above, with z towards them.
            const float u = std::fabs(dx * k - dz * s) - b.w / 2, v = std::fabs(dx * s + dz * k) - b.d / 2;
            if (std::hypot(std::max(u, 0.f), std::max(v, 0.f)) < body && std::max(u, v) < body) {
                free_[size_t(c)] = false;
                break;
            }
        }
    }
}
int Floor::cell(float x, float z) const {
    const int i = int(std::floor((x - x0_) / kCell)), j = int(std::floor((z - z0_) / kCell));
    return i < 0 || j < 0 || i >= across_ || j >= down_ ? -1 : j * across_ + i;
}
bool Floor::free(float x, float z) const {
    const int c = cell(x, z);
    return c >= 0 && free_[size_t(c)];
}
Point Floor::nearest(float x, float z) const {
    if (free(x, z)) return {x, z};
    Point best{x, z};
    float least = 1e9f;
    for (int c = 0; c < across_ * down_; c++) {
        if (!free_[size_t(c)]) continue;
        const Point p = middle(c);
        const float d = std::hypot(p.x - x, p.z - z);
        if (d < least) least = d, best = p;
    }
    return best;
}
bool Floor::straight(Point a, Point b) const {
    const float far = std::hypot(b.x - a.x, b.z - a.z);
    const int n = std::max(1, int(far / (kCell * .4f)));
    for (int i = 0; i <= n; i++)
        if (const float t = float(i) / float(n); !free(a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t)) return false;
    return true;
}
std::vector<Point> Floor::way(Point from, Point to) const {
    from = nearest(from.x, from.z), to = nearest(to.x, to.z);
    const int a = cell(from.x, from.z), b = cell(to.x, to.z);
    if (a < 0 || b < 0) return {};
    if (straight(from, to)) return {to};
    // A*, in eight directions.
    std::vector<float> cost(free_.size(), 1e9f);
    std::vector<int> before(free_.size(), -1);
    auto left = [&](int c) { return std::hypot(float(c % across_ - b % across_), float(c / across_ - b / across_)); };
    std::priority_queue<std::pair<float, int>, std::vector<std::pair<float, int>>, std::greater<>> open;
    cost[size_t(a)] = 0, open.push({left(a), a});
    while (!open.empty()) {
        const auto [f, c] = open.top();
        open.pop();
        if (c == b) break;
        if (f > cost[size_t(c)] + left(c) + .001f) continue;
        for (int j = -1; j <= 1; j++)
            for (int i = -1; i <= 1; i++) {
                const int x = c % across_ + i, z = c / across_ + j, n = z * across_ + x;
                if ((!i && !j) || x < 0 || z < 0 || x >= across_ || z >= down_ || !free_[size_t(n)]) continue;
                if (i && j && (!free_[size_t(c + i)] || !free_[size_t(c + j * across_)])) continue;  // not through a corner
                const float t = cost[size_t(c)] + (i && j ? 1.4142f : 1);
                if (t < cost[size_t(n)] - .001f) cost[size_t(n)] = t, before[size_t(n)] = c, open.push({t + left(n), n});
            }
    }
    if (before[size_t(b)] < 0) return {};
    std::vector<Point> all{to};
    for (int c = before[size_t(b)]; c >= 0 && c != a; c = before[size_t(c)]) all.push_back(middle(c));
    all.push_back(from);
    std::reverse(all.begin(), all.end());
    std::vector<Point> out;
    for (size_t i = 0; i + 1 < all.size();) {  // from each one, to the furthest that is seen
        size_t j = all.size() - 1;
        while (j > i + 1 && !straight(all[i], all[j])) j--;
        out.push_back(all[j]), i = j;
    }
    return out;
}
}  // namespace mnx::world
