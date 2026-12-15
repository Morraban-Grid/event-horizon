#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "core/bodies.hpp"
#include "view/camera.hpp"
#include "view/scene.hpp"

namespace eh::view {

/// Per-body trails: the last `length` positions of every body, in one ring buffer per
/// body inside a single contiguous array (spec 004 R7). Bodies are tracked by their stable
/// id, so merges of other bodies do not disturb a trail; the trail of a body that is no
/// longer in the frame is dropped at the next update. Positions are stored as floats
/// (display only). With a fixed set of bodies, update() does not allocate.
class TrailStore {
public:
    /// `length` 0 disables trails (update does nothing).
    explicit TrailStore(std::size_t length);

    std::size_t length() const { return length_; }
    /// Number of bodies with a trail.
    std::size_t tracked() const { return map_.size(); }

    /// Appends the current position of every body to its trail.
    void update(const Bodies& bodies);
    void clear();

    /// Number of points of the trail of `id` (0 if unknown) and the k-th one, oldest first.
    std::size_t points(std::uint32_t id) const;
    Vec3 point(std::uint32_t id, std::size_t k) const;

private:
    friend void build_trails(const TrailStore&, const Camera&, const SceneOptions&, Scene&);

    std::size_t length_;
    std::unordered_map<std::uint32_t, std::uint32_t> map_;  // id -> slot
    std::vector<float> pos_;             // slot * length * 3
    std::vector<std::uint32_t> head_;    // next write index of each slot
    std::vector<std::uint32_t> count_;   // valid points of each slot
    std::vector<std::uint32_t> slot_id_;
    std::vector<std::uint32_t> color_;
    std::vector<std::uint8_t> seen_;
    std::vector<std::uint32_t> free_;
    std::vector<std::uint32_t> colors_scratch_;
};

/// Brightest alpha of a trail segment (the newest one); the alpha falls linearly to
/// `max / count` at the tail.
inline constexpr double kTrailMaxAlpha = 0.6;

/// Fills the trail segments of `scene` from the store, projected with `camera`:
/// consecutive points of a trail become segments whose alpha grows from the tail to the
/// head. Segments with an endpoint behind the camera are skipped. Replaces the previous
/// trail segments of the scene.
void build_trails(const TrailStore& store, const Camera& camera, const SceneOptions& options, Scene& scene);

}  // namespace eh::view
