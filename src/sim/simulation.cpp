#include "sim/simulation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <locale>
#include <memory>
#include <optional>

#include "core/error.hpp"
#include "io/async_writer.hpp"
#include "io/binary_snapshot.hpp"
#include "io/csv_writer.hpp"
#include "physics/barnes_hut.hpp"
#include "physics/collisions.hpp"
#include "physics/force_model.hpp"
#include "physics/hermite.hpp"
#include "physics/integrators.hpp"
#include "physics/pn_integrator.hpp"
#include "physics/post_newtonian.hpp"

namespace eh {

namespace {

/// Writes the diagnostics rows.
class DiagnosticsFile {
public:
    DiagnosticsFile(const std::filesystem::path& path, bool post_newtonian)
        : out_(path), path_(path), post_newtonian_(post_newtonian) {
        if (!out_) throw IoError("cannot open for writing: " + path.string());
        out_.imbue(std::locale::classic());
        out_.precision(17);
        out_ << "step,time,kinetic,potential,total,energy_drift,px,py,pz,lx,ly,lz,lost_energy,"
                "bodies";
        if (post_newtonian_) out_ << ",pn_energy,pn_px,pn_py,pn_pz,d_over_rs,v_over_c";
        out_ << '\n';
    }

    void write(std::uint64_t step, double time, const Diagnostics& d, double drift,
               double lost_energy, std::size_t bodies) {
        out_ << step << ',' << time << ',' << d.kinetic_energy << ',' << d.potential_energy
             << ',' << d.total_energy << ',' << drift << ',' << d.momentum.x << ','
             << d.momentum.y << ',' << d.momentum.z << ',' << d.angular_momentum.x << ','
             << d.angular_momentum.y << ',' << d.angular_momentum.z << ',' << lost_energy << ','
             << bodies;
        if (post_newtonian_) {
            out_ << ',' << d.pn_energy << ',' << d.pn_momentum.x << ',' << d.pn_momentum.y << ','
                 << d.pn_momentum.z << ',' << d.min_d_over_rs << ',' << d.max_v_over_c;
        }
        out_ << '\n';
        if (!out_) throw IoError("write failed: " + path_.string());
    }

    void flush() {
        out_.flush();
        if (!out_) throw IoError("flush failed: " + path_.string());
    }

private:
    std::ofstream out_;
    std::filesystem::path path_;
    bool post_newtonian_;
};

}  // namespace

std::string post_newtonian_validity_warning(const RunResult& r) {
    std::string out;
    if (r.min_d_over_rs < kMinDistanceOverHorizon) {
        out += "a body came within " + std::to_string(r.min_d_over_rs) +
               " horizon radii of a black hole (1PN needs d / r_s >= " +
               std::to_string(static_cast<int>(kMinDistanceOverHorizon)) + ")";
    }
    if (r.max_v_over_c > kMaxSpeedOverC) {
        if (!out.empty()) out += "; ";
        out += "a body reached v / c = " + std::to_string(r.max_v_over_c) + " (1PN needs v / c <= " +
               std::to_string(kMaxSpeedOverC).substr(0, 3) + ")";
    }
    if (!out.empty()) out += "; the post-Newtonian results are not trustworthy";
    return out;
}

namespace {

/// Everything the fixed and adaptive loops share: output files, diagnostics
/// bookkeeping and the collision stage.
template <class Force>
class Run {
public:
    Run(Scenario& s, const RunOptions& options, const Force& force)
        : s_(s),
          options_(options),
          bodies_(s.bodies),
          gravity_(s.gravity),
          force_(force),
          diagnostics_((std::filesystem::create_directories(options.output_dir),
                        options.output_dir / "diagnostics.csv"),
                       s.speed_of_light.has_value()),
          collisions_(s.force == ForceKind::Direct ? CollisionMethod::Direct : CollisionMethod::Tree,
                      s.gravity, s.speed_of_light) {
        if (bodies_.size() > std::numeric_limits<std::uint32_t>::max()) {
            throw ValidationError("too many bodies for the snapshot format");
        }
        const std::size_t count = bodies_.size();  // bodies only disappear: capacity stays enough
        if (options.write_csv) {
            csv_ = std::make_unique<AsyncSnapshotWriter>(
                std::make_unique<CsvSnapshotWriter>(options.output_dir / "snapshots.csv"), count,
                options.queue_slots);
        }
        if (options.write_binary) {
            binary_ = std::make_unique<AsyncSnapshotWriter>(
                std::make_unique<BinarySnapshotWriter>(options.output_dir / "snapshots.ehs"),
                count, options.queue_slots);
        }
        result_.initial = measure();
        track_validity(result_.initial);
    }

    RunResult& result() { return result_; }

    /// Diagnostics of the current state; post-Newtonian runs include the 1PN quantities.
    Diagnostics measure() const {
        return s_.speed_of_light ? compute_post_newtonian_diagnostics(bodies_, gravity_, *s_.speed_of_light)
                                 : compute_diagnostics(bodies_, gravity_);
    }
    static double energy_of(const Diagnostics& d) {
        return d.post_newtonian ? d.pn_energy : d.total_energy;
    }

    void snapshot(std::uint64_t step, double time) {
        if (csv_) csv_->write(step, time, bodies_);
        if (binary_) binary_->write(step, time, bodies_);
        ++result_.snapshots_written;
        last_snapshot_ = step;
    }

    /// Shows the current state to the observer. Returns false if it asked to stop; the
    /// state has then been diagnosed and written, and the run finished.
    bool observe(std::uint64_t step, double time) {
        if (!options_.on_state) return true;
        if (options_.on_state(step, time, bodies_, last_diagnostics_, last_drift_)) return true;
        if (!diagnosed(step)) diagnose(step, time);
        if (!last_snapshot_ || *last_snapshot_ != step) snapshot(step, time);
        finish(step, time);
        result_.stopped = true;
        return false;
    }

    /// Diagnostics row, with the drift computed on E + lost_energy.
    void diagnose(std::uint64_t step, double time) {
        const Diagnostics d = measure();
        const double drift = relative_energy_drift(energy_of(result_.initial),
                                                   energy_of(d) + collisions_.lost_energy());
        result_.max_energy_drift = std::max(result_.max_energy_drift, drift);
        track_validity(d);
        last_diagnostics_ = d;
        last_drift_ = drift;
        diagnostics_.write(step, time, d, drift, collisions_.lost_energy(), bodies_.size());
        last_diagnosed_ = step;
    }

    void track_validity(const Diagnostics& d) {
        if (!d.post_newtonian) return;
        result_.min_d_over_rs = std::min(result_.min_d_over_rs, d.min_d_over_rs);
        result_.max_v_over_c = std::max(result_.max_v_over_c, d.max_v_over_c);
    }

    bool diagnosed(std::uint64_t step) const { return last_diagnosed_ && *last_diagnosed_ == step; }

    /// Detects and merges after a step. Returns true when bodies were removed, in
    /// which case the caller must recompute the derivatives and reset its caches.
    bool resolve_collisions() {
        if (!s_.collisions) return false;
        return collisions_.resolve(bodies_).merges > 0;
    }

    void finish(std::uint64_t steps, double time) {
        if (csv_) csv_->close();
        if (binary_) binary_->close();
        diagnostics_.flush();
        result_.final_state = measure();
        result_.final_bodies = bodies_;
        result_.steps_taken = steps;
        result_.final_time = time;
        result_.merges = collisions_.total_merges();
        result_.lost_energy = collisions_.lost_energy();
    }

    Scenario& scenario() { return s_; }
    Bodies& bodies() { return bodies_; }
    const Force& force() const { return force_; }
    const GravityParams& gravity() const { return gravity_; }
    double lost_energy() const { return collisions_.lost_energy(); }

private:
    Scenario& s_;
    const RunOptions& options_;
    Bodies& bodies_;
    GravityParams gravity_;
    const Force& force_;
    DiagnosticsFile diagnostics_;
    CollisionSystem collisions_;
    std::unique_ptr<AsyncSnapshotWriter> csv_;
    std::unique_ptr<AsyncSnapshotWriter> binary_;
    RunResult result_;
    std::optional<std::uint64_t> last_diagnosed_;
    std::optional<std::uint64_t> last_snapshot_;
    Diagnostics last_diagnostics_;
    double last_drift_ = 0.0;
};

/// Fixed-step run with any integrator that works with force model F.
template <class I, class Force>
RunResult run_fixed(Scenario& s, const RunOptions& options, const Force& force) {
    Run<Force> run(s, options, force);
    Bodies& bodies = run.bodies();

    Accelerations acc;
    force.compute(bodies, acc);
    I integrator;

    run.diagnose(0, 0.0);
    run.snapshot(0, 0.0);
    if (!run.observe(0, 0.0)) return std::move(run.result());

    for (std::size_t step = 1; step <= s.steps; ++step) {
        integrator.step(bodies, acc, force, s.dt);
        if (run.resolve_collisions()) {
            force.compute(bodies, acc);  // the bodies changed: derivatives are stale
            if constexpr (requires { integrator.reset(); }) integrator.reset();
        }

        const double time = static_cast<double>(step) * s.dt;
        const bool last = step == s.steps;
        const bool snap = step % s.output_interval == 0 || last;
        if (step % s.diagnostics_interval == 0 || snap) run.diagnose(step, time);
        if (snap) run.snapshot(step, time);
        if (options.on_step) options.on_step(step, s.steps);
        if (options.on_time) options.on_time(time, static_cast<double>(s.steps) * s.dt);
        if (!run.observe(step, time)) return std::move(run.result());
    }

    run.finish(s.steps, static_cast<double>(s.steps) * s.dt);
    return std::move(run.result());
}

/// Hermite4 with a fixed step (needs jerks, so only the direct force).
RunResult run_hermite_fixed(Scenario& s, const RunOptions& options, const DirectForce& force) {
    Run<DirectForce> run(s, options, force);
    Bodies& bodies = run.bodies();

    Accelerations acc;
    Jerks jerk;
    force.compute(bodies, acc, jerk);
    Hermite4 integrator;

    run.diagnose(0, 0.0);
    run.snapshot(0, 0.0);
    if (!run.observe(0, 0.0)) return std::move(run.result());

    for (std::size_t step = 1; step <= s.steps; ++step) {
        integrator.step(bodies, acc, jerk, force, s.dt);
        if (run.resolve_collisions()) {
            force.compute(bodies, acc, jerk);
            integrator.reset();
        }

        const double time = static_cast<double>(step) * s.dt;
        const bool snap = step % s.output_interval == 0 || step == s.steps;
        if (step % s.diagnostics_interval == 0 || snap) run.diagnose(step, time);
        if (snap) run.snapshot(step, time);
        if (options.on_step) options.on_step(step, s.steps);
        if (options.on_time) options.on_time(time, static_cast<double>(s.steps) * s.dt);
        if (!run.observe(step, time)) return std::move(run.result());
    }

    run.finish(s.steps, static_cast<double>(s.steps) * s.dt);
    return std::move(run.result());
}

/// Post-Newtonian run with the implicit-velocity integrator (fixed step, direct force).
RunResult run_post_newtonian(Scenario& s, const RunOptions& options) {
    const PostNewtonianForce force(s.gravity, *s.speed_of_light);
    Run<PostNewtonianForce> run(s, options, force);
    Bodies& bodies = run.bodies();
    PnVerlet integrator;

    run.diagnose(0, 0.0);
    run.snapshot(0, 0.0);
    if (!run.observe(0, 0.0)) return std::move(run.result());

    for (std::size_t step = 1; step <= s.steps; ++step) {
        integrator.step(bodies, force, s.dt);
        run.resolve_collisions();  // nothing is cached between steps, so merges need no reset

        const double time = static_cast<double>(step) * s.dt;
        const bool snap = step % s.output_interval == 0 || step == s.steps;
        if (step % s.diagnostics_interval == 0 || snap) run.diagnose(step, time);
        if (snap) run.snapshot(step, time);
        if (options.on_step) options.on_step(step, s.steps);
        if (options.on_time) options.on_time(time, static_cast<double>(s.steps) * s.dt);
        if (!run.observe(step, time)) return std::move(run.result());
    }

    run.finish(s.steps, static_cast<double>(s.steps) * s.dt);
    return std::move(run.result());
}

/// Adaptive Hermite4 run to `end_time`.
RunResult run_adaptive(Scenario& s, const RunOptions& options, const DirectForce& force) {
    Run<DirectForce> run(s, options, force);
    Bodies& bodies = run.bodies();

    Accelerations acc;
    Jerks jerk;
    AdaptiveHermite4 stepper(s.eta, s.dt);
    stepper.start(bodies, acc, jerk, force);

    run.diagnose(0, 0.0);
    run.snapshot(0, 0.0);
    if (!run.observe(0, 0.0)) return std::move(run.result());

    const int threads = s.gravity.threads;
    auto limit = [&](const Bodies& b) {
        return s.collisions ? collision_step_limit(b, threads)
                            : std::numeric_limits<double>::infinity();
    };

    std::uint64_t steps = 0;
    for (std::uint64_t k = 1;; ++k) {
        // Output times are k * interval, computed from k so rounding does not accumulate.
        const double target =
            std::min(static_cast<double>(k) * s.output_time_interval, s.end_time);
        const bool last = target >= s.end_time;
        while (stepper.time() < target) {
            stepper.step_toward(target, bodies, acc, jerk, force, limit);
            ++steps;
            if (run.resolve_collisions()) stepper.restart(bodies, acc, jerk, force);
            if (steps % s.diagnostics_interval == 0 && stepper.time() < target) {
                run.diagnose(steps, stepper.time());
            }
            if (options.on_time) options.on_time(stepper.time(), s.end_time);
            // The step that reaches the output time is observed after its snapshot.
            if (stepper.time() < target && !run.observe(steps, stepper.time())) {
                return std::move(run.result());
            }
        }
        if (!run.diagnosed(steps)) run.diagnose(steps, target);
        run.snapshot(steps, target);
        if (!run.observe(steps, target)) return std::move(run.result());
        if (last) break;
    }

    run.finish(steps, s.end_time);
    return std::move(run.result());
}

template <class I>
RunResult dispatch_force(Scenario& s, const RunOptions& options) {
    if (s.force == ForceKind::BarnesHut) {
        return run_fixed<I>(s, options, BarnesHutForce(s.gravity, s.theta));
    }
    return run_fixed<I>(s, options, DirectForce(s.gravity));
}

}  // namespace

std::string diagnostics_cost_warning(const Scenario& scenario) {
    if (scenario.diagnostics_interval != 1 || scenario.bodies.size() <= kLargeDiagnosticsBodies) {
        return {};
    }
    return "diagnostics are computed every step with an O(N^2) potential and this scenario has " +
           std::to_string(scenario.bodies.size()) +
           " bodies; set diagnostics_interval (or --diagnostics-interval) to a larger value to "
           "speed the run up";
}

RunResult run_simulation(Scenario scenario, const RunOptions& options) {
    scenario.bodies.validate();
    Scenario& s = scenario;

    if (s.integrator == IntegratorKind::PnVerlet) {
        if (!s.speed_of_light) {
            throw ValidationError("integrator 'pn_verlet' needs a speed of light");
        }
        if (s.force != ForceKind::Direct || s.time_step != TimeStepMode::Fixed) {
            throw ValidationError("integrator 'pn_verlet' needs force 'direct' and a fixed time step");
        }
        return run_post_newtonian(s, options);
    }
    if (s.speed_of_light) {
        throw ValidationError("a speed of light needs integrator 'pn_verlet', not '" +
                              std::string(to_string(s.integrator)) + "'");
    }

    if (s.integrator == IntegratorKind::Hermite4) {
        // parse_scenario already rejects this; the library API can be called directly.
        if (s.force == ForceKind::BarnesHut) {
            throw ValidationError(
                "integrator 'hermite4' cannot be used with force 'barnes_hut': it needs jerks, "
                "which only the direct force provides");
        }
        const DirectForce force(s.gravity);
        if (s.time_step == TimeStepMode::Adaptive) return run_adaptive(s, options, force);
        return run_hermite_fixed(s, options, force);
    }
    if (s.time_step == TimeStepMode::Adaptive) {
        throw ValidationError("time_step 'adaptive' requires integrator 'hermite4'");
    }

    switch (s.integrator) {
        case IntegratorKind::Leapfrog:
            return dispatch_force<Leapfrog>(s, options);
        case IntegratorKind::VelocityVerlet:
            return dispatch_force<VelocityVerlet>(s, options);
        case IntegratorKind::Yoshida4:
            return dispatch_force<Yoshida4>(s, options);
        case IntegratorKind::Hermite4:
            break;  // handled above
        case IntegratorKind::PnVerlet:
            break;  // handled above
    }
    throw ValidationError("unknown integrator");
}

}  // namespace eh
