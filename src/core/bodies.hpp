#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/vec3.hpp"

namespace eh {

/// What a body is. A black hole's collision radius is its Schwarzschild radius
/// (spec 003); everything else is an ordinary body.
enum class BodyKind : std::uint8_t { Ordinary = 0, BlackHole = 1 };

/// Collection of point bodies stored as a Structure of Arrays (SoA).
///
/// Each physical component lives in its own contiguous array, which keeps
/// the force kernels cache friendly and SIMD friendly. All arrays always
/// have the same length.
class Bodies {
public:
    /// Appends a body and gives it the next stable id (0, 1, 2, ... in the order
    /// of insertion). `radius` is the collision radius; 0 means a point mass.
    ///
    /// Throws ValidationError if the mass or radius is negative, any value is
    /// not finite, or the id space is exhausted. Zero mass is allowed (test
    /// particle).
    /// A black hole must have a positive mass.
    void add(double mass, const Vec3& position, const Vec3& velocity, double radius = 0.0,
             BodyKind kind = BodyKind::Ordinary);

    /// Like add(), but with an explicit id, for restoring saved states. Ids must be
    /// strictly increasing, which keeps them unique; the next automatic id is
    /// one above the largest. Throws ValidationError otherwise.
    void add_with_id(std::uint32_t id, double mass, const Vec3& position, const Vec3& velocity,
                     double radius = 0.0, BodyKind kind = BodyKind::Ordinary);

    /// Reserves capacity for `n` bodies in every array.
    void reserve(std::size_t n);

    /// Removes every body whose flag is non-zero, keeping the order and the ids of
    /// the others (spec 002 R14). Works in place and never allocates. Ids are not
    /// reused: bodies added later get fresh ids. Returns the number removed.
    /// Throws ValidationError if `remove.size() != size()`.
    std::size_t remove_flagged(const std::vector<std::uint8_t>& remove);

    /// Throws ValidationError if there are no bodies or any stored value is
    /// invalid. Call it before starting a simulation.
    void validate() const;

    std::size_t size() const { return mass_.size(); }
    bool empty() const { return mass_.empty(); }

    Vec3 position(std::size_t i) const { return {px_[i], py_[i], pz_[i]}; }
    Vec3 velocity(std::size_t i) const { return {vx_[i], vy_[i], vz_[i]}; }
    double mass(std::size_t i) const { return mass_[i]; }
    double radius(std::size_t i) const { return radius_[i]; }
    /// Stable identifier of body `i`; it never changes while the body exists.
    std::uint32_t id(std::size_t i) const { return id_[i]; }
    BodyKind kind(std::size_t i) const { return static_cast<BodyKind>(kind_[i]); }
    bool is_black_hole(std::size_t i) const { return kind_[i] == static_cast<std::uint8_t>(BodyKind::BlackHole); }
    void set_kind(std::size_t i, BodyKind k) { kind_[i] = static_cast<std::uint8_t>(k); }

    void set_position(std::size_t i, const Vec3& p) {
        px_[i] = p.x;
        py_[i] = p.y;
        pz_[i] = p.z;
    }
    void set_velocity(std::size_t i, const Vec3& v) {
        vx_[i] = v.x;
        vy_[i] = v.y;
        vz_[i] = v.z;
    }

    // Raw component arrays for hot loops.
    std::vector<double>& masses() { return mass_; }
    const std::vector<double>& masses() const { return mass_; }
    std::vector<double>& radii() { return radius_; }
    const std::vector<double>& radii() const { return radius_; }
    const std::vector<std::uint32_t>& ids() const { return id_; }
    /// One byte per body, a BodyKind value.
    const std::vector<std::uint8_t>& kinds() const { return kind_; }
    std::vector<double>& px() { return px_; }
    std::vector<double>& py() { return py_; }
    std::vector<double>& pz() { return pz_; }
    std::vector<double>& vx() { return vx_; }
    std::vector<double>& vy() { return vy_; }
    std::vector<double>& vz() { return vz_; }
    const std::vector<double>& px() const { return px_; }
    const std::vector<double>& py() const { return py_; }
    const std::vector<double>& pz() const { return pz_; }
    const std::vector<double>& vx() const { return vx_; }
    const std::vector<double>& vy() const { return vy_; }
    const std::vector<double>& vz() const { return vz_; }

private:
    std::vector<double> mass_;
    std::vector<double> radius_;
    std::vector<std::uint32_t> id_;
    std::vector<std::uint8_t> kind_;
    std::uint32_t next_id_ = 0;
    std::vector<double> px_, py_, pz_;
    std::vector<double> vx_, vy_, vz_;
};

}  // namespace eh
