#include "core/bodies.hpp"

#include <cmath>
#include <string>

#include "core/error.hpp"

namespace eh {

namespace {

void check_body(std::size_t index, double mass, const Vec3& p, const Vec3& v) {
    const std::string who = "body " + std::to_string(index);
    if (!std::isfinite(mass)) throw ValidationError(who + ": mass is not finite");
    if (mass < 0.0) throw ValidationError(who + ": mass must not be negative");
    if (!is_finite(p)) throw ValidationError(who + ": position is not finite");
    if (!is_finite(v)) throw ValidationError(who + ": velocity is not finite");
}

}  // namespace

void Bodies::add(double mass, const Vec3& position, const Vec3& velocity) {
    check_body(size(), mass, position, velocity);
    mass_.push_back(mass);
    px_.push_back(position.x);
    py_.push_back(position.y);
    pz_.push_back(position.z);
    vx_.push_back(velocity.x);
    vy_.push_back(velocity.y);
    vz_.push_back(velocity.z);
}

void Bodies::reserve(std::size_t n) {
    mass_.reserve(n);
    px_.reserve(n);
    py_.reserve(n);
    pz_.reserve(n);
    vx_.reserve(n);
    vy_.reserve(n);
    vz_.reserve(n);
}

void Bodies::validate() const {
    if (empty()) throw ValidationError("simulation needs at least one body");
    for (std::size_t i = 0; i < size(); ++i) {
        check_body(i, mass_[i], position(i), velocity(i));
    }
}

}  // namespace eh
