#include "sim/simulation.hpp"

#include <cstdint>
#include <fstream>
#include <limits>
#include <locale>
#include <memory>

#include "core/error.hpp"
#include "io/async_writer.hpp"
#include "io/binary_snapshot.hpp"
#include "io/csv_writer.hpp"
#include "physics/force_model.hpp"
#include "physics/integrators.hpp"

namespace eh {

namespace {

/// Writes one row of diagnostics per step.
class DiagnosticsFile {
public:
    explicit DiagnosticsFile(const std::filesystem::path& path) : out_(path), path_(path) {
        if (!out_) throw IoError("cannot open for writing: " + path.string());
        out_.imbue(std::locale::classic());
        out_.precision(17);
        out_ << "step,time,kinetic,potential,total,energy_drift,px,py,pz,lx,ly,lz\n";
    }

    void write(std::uint64_t step, double time, const Diagnostics& d, double drift) {
        out_ << step << ',' << time << ',' << d.kinetic_energy << ',' << d.potential_energy
             << ',' << d.total_energy << ',' << drift << ',' << d.momentum.x << ','
             << d.momentum.y << ',' << d.momentum.z << ',' << d.angular_momentum.x << ','
             << d.angular_momentum.y << ',' << d.angular_momentum.z << '\n';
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

template <Integrator I>
RunResult run_loop(Scenario& s, const RunOptions& options) {
    Bodies& bodies = s.bodies;
    const GravityParams& gravity = s.gravity;

    if (bodies.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw ValidationError("too many bodies for the snapshot format");
    }
    const auto count = static_cast<std::uint32_t>(bodies.size());

    std::filesystem::create_directories(options.output_dir);
    DiagnosticsFile diagnostics(options.output_dir / "diagnostics.csv");

    std::unique_ptr<AsyncSnapshotWriter> csv;
    std::unique_ptr<AsyncSnapshotWriter> binary;
    if (options.write_csv) {
        csv = std::make_unique<AsyncSnapshotWriter>(
            std::make_unique<CsvSnapshotWriter>(options.output_dir / "snapshots.csv"), count,
            options.queue_slots);
    }
    if (options.write_binary) {
        binary = std::make_unique<AsyncSnapshotWriter>(
            std::make_unique<BinarySnapshotWriter>(options.output_dir / "snapshots.ehs", count),
            count, options.queue_slots);
    }

    RunResult result;
    auto snapshot = [&](std::uint64_t step) {
        const double time = static_cast<double>(step) * s.dt;
        if (csv) csv->write(step, time, bodies);
        if (binary) binary->write(step, time, bodies);
        ++result.snapshots_written;
    };

    Accelerations acc;
    const DirectForce force(gravity);
    force.compute(bodies, acc);
    I integrator;

    result.initial = compute_diagnostics(bodies, gravity);
    diagnostics.write(0, 0.0, result.initial, 0.0);
    snapshot(0);

    for (std::size_t step = 1; step <= s.steps; ++step) {
        integrator.step(bodies, acc, force, s.dt);

        const Diagnostics d = compute_diagnostics(bodies, gravity);
        const double drift = relative_energy_drift(result.initial.total_energy, d.total_energy);
        if (drift > result.max_energy_drift) result.max_energy_drift = drift;
        diagnostics.write(step, static_cast<double>(step) * s.dt, d, drift);

        if (step % s.output_interval == 0 || step == s.steps) snapshot(step);
        if (options.on_step) options.on_step(step, s.steps);
    }

    if (csv) csv->close();
    if (binary) binary->close();
    diagnostics.flush();

    result.final_state = compute_diagnostics(bodies, gravity);
    result.final_bodies = bodies;
    return result;
}

}  // namespace

RunResult run_simulation(Scenario scenario, const RunOptions& options) {
    scenario.bodies.validate();
    switch (scenario.integrator) {
        case IntegratorKind::Leapfrog:
            return run_loop<Leapfrog>(scenario, options);
        case IntegratorKind::VelocityVerlet:
            return run_loop<VelocityVerlet>(scenario, options);
    }
    throw ValidationError("unknown integrator");
}

}  // namespace eh
