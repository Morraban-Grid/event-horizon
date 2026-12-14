#include "core/bodies.hpp"

#include <cmath>
#include <limits>
#include <string>

#include "core/error.hpp"

namespace eh {

namespace {

void check_body(std::size_t index, double mass, const Vec3& p, const Vec3& v, double radius,
                std::uint8_t kind) {
    const std::string who = "body " + std::to_string(index);
    if (!std::isfinite(mass)) throw ValidationError(who + ": mass is not finite");
    if (mass < 0.0) throw ValidationError(who + ": mass must not be negative");
    if (!is_finite(p)) throw ValidationError(who + ": position is not finite");
    if (!is_finite(v)) throw ValidationError(who + ": velocity is not finite");
    if (!std::isfinite(radius)) throw ValidationError(who + ": radius is not finite");
    if (radius < 0.0) throw ValidationError(who + ": radius must not be negative");
    if (kind > static_cast<std::uint8_t>(BodyKind::BlackHole)) {
        throw ValidationError(who + ": unknown body kind");
    }
    if (kind == static_cast<std::uint8_t>(BodyKind::BlackHole) && !(mass > 0.0)) {
        throw ValidationError(who + ": a black hole needs a positive mass");
    }
}

}  // namespace

void Bodies::add(double mass, const Vec3& position, const Vec3& velocity, double radius,
                 BodyKind kind) {
    check_body(size(), mass, position, velocity, radius, static_cast<std::uint8_t>(kind));
    if (next_id_ == std::numeric_limits<std::uint32_t>::max()) {
        throw ValidationError("too many bodies: the id space is exhausted");
    }
    mass_.push_back(mass);
    radius_.push_back(radius);
    id_.push_back(next_id_++);
    kind_.push_back(static_cast<std::uint8_t>(kind));
    px_.push_back(position.x);
    py_.push_back(position.y);
    pz_.push_back(position.z);
    vx_.push_back(velocity.x);
    vy_.push_back(velocity.y);
    vz_.push_back(velocity.z);
}

void Bodies::add_with_id(std::uint32_t id, double mass, const Vec3& position,
                         const Vec3& velocity, double radius, BodyKind kind) {
    if (id < next_id_) {
        throw ValidationError("body ids must be strictly increasing (got " + std::to_string(id) +
                              " after " + std::to_string(next_id_ - 1) + ")");
    }
    if (id == std::numeric_limits<std::uint32_t>::max()) {
        throw ValidationError("too many bodies: the id space is exhausted");
    }
    const std::uint32_t previous = next_id_;
    next_id_ = id;
    try {
        add(mass, position, velocity, radius, kind);
    } catch (...) {
        next_id_ = previous;  // a rejected body must not consume the id
        throw;
    }
}

void Bodies::reserve(std::size_t n) {
    mass_.reserve(n);
    radius_.reserve(n);
    id_.reserve(n);
    kind_.reserve(n);
    px_.reserve(n);
    py_.reserve(n);
    pz_.reserve(n);
    vx_.reserve(n);
    vy_.reserve(n);
    vz_.reserve(n);
}

std::size_t Bodies::remove_flagged(const std::vector<std::uint8_t>& remove) {
    if (remove.size() != size()) {
        throw ValidationError("remove flags must have one entry per body");
    }
    const std::size_t n = size();
    std::size_t kept = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (remove[i]) continue;
        if (kept != i) {
            mass_[kept] = mass_[i];
            radius_[kept] = radius_[i];
            id_[kept] = id_[i];
            kind_[kept] = kind_[i];
            px_[kept] = px_[i];
            py_[kept] = py_[i];
            pz_[kept] = pz_[i];
            vx_[kept] = vx_[i];
            vy_[kept] = vy_[i];
            vz_[kept] = vz_[i];
        }
        ++kept;
    }
    mass_.resize(kept);
    radius_.resize(kept);
    id_.resize(kept);
    kind_.resize(kept);
    px_.resize(kept);
    py_.resize(kept);
    pz_.resize(kept);
    vx_.resize(kept);
    vy_.resize(kept);
    vz_.resize(kept);
    return n - kept;
}

void Bodies::validate() const {
    if (empty()) throw ValidationError("simulation needs at least one body");
    for (std::size_t i = 0; i < size(); ++i) {
        check_body(i, mass_[i], position(i), velocity(i), radius_[i], kind_[i]);
    }
}

}  // namespace eh
