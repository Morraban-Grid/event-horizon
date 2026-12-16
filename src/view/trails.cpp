#include "view/trails.hpp"

#include <algorithm>
#include <cmath>

namespace eh::view {

namespace {
// A black hole's own colour is black; its trail is drawn warm so it can be seen. No
// ordinary body has this colour: it is not on the mass ramp.
constexpr std::uint32_t kBlackHoleTrailColor = pack_rgba(255, 214, 150);
}  // namespace

TrailStore::TrailStore(std::size_t length) : length_(length) {}

void TrailStore::clear() {
    map_.clear();
    pos_.clear();
    head_.clear();
    count_.clear();
    slot_id_.clear();
    color_.clear();
    seen_.clear();
    free_.clear();
}

void TrailStore::update(const Bodies& bodies) {
    if (length_ == 0) return;
    std::fill(seen_.begin(), seen_.end(), 0);
    body_colors(bodies, colors_scratch_);
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        std::uint32_t slot;
        const auto it = map_.find(bodies.id(i));
        if (it != map_.end()) {
            slot = it->second;
        } else {
            if (!free_.empty()) {
                slot = free_.back();
                free_.pop_back();
                head_[slot] = 0;
                count_[slot] = 0;
            } else {
                slot = static_cast<std::uint32_t>(head_.size());
                head_.push_back(0);
                count_.push_back(0);
                slot_id_.push_back(0);
                color_.push_back(0);
                seen_.push_back(0);
                pos_.resize(pos_.size() + length_ * 3);
            }
            map_.emplace(bodies.id(i), slot);
            slot_id_[slot] = bodies.id(i);
        }
        seen_[slot] = 1;
        // A black hole's own colour is black; its trail is drawn warm so it can be seen.
        color_[slot] = bodies.is_black_hole(i) ? kBlackHoleTrailColor : colors_scratch_[i];
        float* p = pos_.data() + (static_cast<std::size_t>(slot) * length_ + head_[slot]) * 3;
        const Vec3 x = bodies.position(i);
        p[0] = static_cast<float>(x.x);
        p[1] = static_cast<float>(x.y);
        p[2] = static_cast<float>(x.z);
        head_[slot] = static_cast<std::uint32_t>((head_[slot] + 1) % length_);
        if (count_[slot] < length_) ++count_[slot];
    }
    // Drop the trails of bodies that are gone (merged away).
    for (std::uint32_t slot = 0; slot < seen_.size(); ++slot) {
        if (seen_[slot] || count_[slot] == 0) continue;
        map_.erase(slot_id_[slot]);
        count_[slot] = 0;
        free_.push_back(slot);
    }
}

std::size_t TrailStore::points(std::uint32_t id) const {
    const auto it = map_.find(id);
    return it == map_.end() ? 0 : count_[it->second];
}

Vec3 TrailStore::point(std::uint32_t id, std::size_t k) const {
    const std::uint32_t slot = map_.at(id);
    const std::size_t count = count_[slot];
    const std::size_t oldest = (head_[slot] + length_ - count) % length_;
    const float* p = pos_.data() + (static_cast<std::size_t>(slot) * length_ + (oldest + k) % length_) * 3;
    return {p[0], p[1], p[2]};
}

void build_trails(const TrailStore& store, const Camera& camera, const SceneOptions& options, Scene& scene) {
    scene.seg_x0.clear();
    scene.seg_y0.clear();
    scene.seg_x1.clear();
    scene.seg_y1.clear();
    scene.seg_alpha.clear();
    scene.seg_color.clear();
    if (store.length_ == 0 || scene.points) return;
    const ProjectionView view = make_view(camera, options.width, options.height);
    const std::size_t length = store.length_;
    for (std::uint32_t slot = 0; slot < store.count_.size(); ++slot) {
        const std::size_t count = store.count_[slot];
        if (count < 2) continue;
        const std::size_t oldest = (store.head_[slot] + length - count) % length;
        const float* base = store.pos_.data() + static_cast<std::size_t>(slot) * length * 3;
        const bool lensed = store.color_[slot] != kBlackHoleTrailColor;
        Projected prev;
        for (std::size_t k = 0; k < count; ++k) {
            const float* p = base + ((oldest + k) % length) * 3;
            Projected cur = project(view, {p[0], p[1], p[2]});
            if (lensed && cur.in_front) lens_point(scene, cur.depth, cur.x, cur.y);
            if (k > 0 && prev.in_front && cur.in_front) {
                scene.seg_x0.push_back(prev.x);
                scene.seg_y0.push_back(prev.y);
                scene.seg_x1.push_back(cur.x);
                scene.seg_y1.push_back(cur.y);
                // Segment k joins point k-1 to k: alpha grows from the tail to the head.
                scene.seg_alpha.push_back(kTrailMaxAlpha * static_cast<double>(k) / static_cast<double>(count - 1));
                scene.seg_color.push_back(store.color_[slot]);
            }
            prev = cur;
        }
    }
}

}  // namespace eh::view
