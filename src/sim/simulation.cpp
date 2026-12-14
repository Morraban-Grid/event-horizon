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

namespace eh {

namespace {

/// Writes the diagnostics rows.
class DiagnosticsFile {
public:
    explicit DiagnosticsFile(const std::filesystem::path& path) : out_(path), path_(path) {
        if (!out_) throw IoError("cannot open for writing: " + path.string());
        out_.imbue(std::locale::classic());
        out_.precision(17);
        out_ << "step,time,kinetic,potential,total,energy_drift,px,py,pz,lx,ly,lz,lost_energy,"
                "bodies\n";
    }

    void write(std::uint64_t step, double time, const Diagnostics& d, double drift,
               double lost_energy, std::size_t bodies) {
        out_ << step << ',' << time << ',' << d.kinetic_energy << ',' << d.potential_energy
             << ',' << d.total_energy << ',' << drift << ',' << d.momentum.x << ','
             << d.momentum.y << ',' << d.momentum.z << ',' << d.angular_momentum.x << ','
             << d.angular_momentum.y << ',' << d.angular_momentum.z << ',' << lost_energy << ','
             << bodies << '\n';
        if (!out_) throw IoError("write failed: " + path_.string());
    }

    void flush() {
        out_.flush();
        if (!out_) throw IoError("flush failed: " + path_.string());
    }

private:
    std::ofstream out_;
    std::filesystem::path path_;
};

/// Everything the fixed and adaptive loops share: output files, diagnostics
/// bookkeeping and the collision stage.
template <class Force>
class Run {
public:
    Run(Scenario& s, const RunOptions& options, const Force& force)
        : s_(s),
          bodies_(s.bodies),
          gravity_(s.gravity),
          force_(force),
          diagnostics_((std::filesystem::create_directories(options.output_dir),
                        options.output_dir / "diagnostics.csv")),
          collisions_(s.force == ForceKind::Direct ? CollisionMethod::Direct : CollisionMethod::Tree,
                      s.gravity) {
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
        result_.initial = compute_diagnostics(bodies_, gravity_);
    }

    RunResult& result() { return result_; }

    void snapshot(std::uint64_t step, double time) {
        if (csv_) csv_->write(step, time, bodies_);
        if (binary_) binary_->write(step, time, bodies_);
        ++result_.snapshots_written;
    }

    /// Diagnostics row, with the drift computed on E + lost_energy.
    void diagnose(std::uint64_t step, double time) {
        const Diagnostics d = compute_diagnostics(bodies_, gravity_);
        const double drift = relative_energy_drift(result_.initial.total_energy,
                                                   d.total_energy + collisions_.lost_energy());
        result_.max_energy_drift = std::max(result_.max_energy_drift, drift);
        diagnostics_.write(step, time, d, drift, collisions_.lost_energy(), bodies_.size());
        last_diagnosed_ = step;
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
        result_.final_state = compute_diagnostics(bodies_, gravity_);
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
    Bodies& bodies_;
    GravityParams gravity_;
    const Force& force_;
    DiagnosticsFile diagnostics_;
    CollisionSystem collisions_;
    std::unique_ptr<AsyncSnapshotWriter> csv_;
    std::unique_ptr<AsyncSnapshotWriter> binary_;
    RunResult result_;
    std::optional<std::uint64_t> last_diagnosed_;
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
        }
        if (!run.diagnosed(steps)) run.diagnose(steps, target);
        run.snapshot(steps, target);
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
            throw Error("integrator 'pn_verlet' is not implemented yet (spec 003, milestone 3)");
    }
    throw ValidationError("unknown integrator");
}

}  // namespace eh
