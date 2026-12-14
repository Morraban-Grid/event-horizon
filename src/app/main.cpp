#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include <CLI/CLI.hpp>

#include "core/error.hpp"
#include "core/parallel.hpp"
#include "io/cluster.hpp"
#include "io/scenario.hpp"
#include "sim/simulation.hpp"

#ifndef EH_VERSION
#define EH_VERSION "unknown"
#endif

namespace {

struct RunArgs {
    std::string scenario;
    int threads = -1;  // -1: keep the value from the scenario file
    long long diagnostics_interval = 0;  // 0: keep the value from the scenario file
    std::filesystem::path out = "output";
    std::string format = "both";
};

int run_command(const RunArgs& args) {
    eh::Scenario scenario = eh::load_scenario(args.scenario);
    if (args.threads >= 0) scenario.gravity.threads = args.threads;
    if (args.diagnostics_interval > 0) {
        scenario.diagnostics_interval = static_cast<std::size_t>(args.diagnostics_interval);
    }

    const int threads = eh::effective_threads(scenario.gravity.threads, scenario.bodies.size());
    const bool adaptive = scenario.time_step == eh::TimeStepMode::Adaptive;
    std::cout << "scenario:   " << (scenario.name.empty() ? args.scenario : scenario.name) << '\n'
              << "bodies:     " << scenario.bodies.size() << '\n'
              << "integrator: " << eh::to_string(scenario.integrator) << ", force "
              << eh::to_string(scenario.force);
    if (scenario.force == eh::ForceKind::BarnesHut) std::cout << " (theta = " << scenario.theta << ')';
    std::cout << '\n';
    if (adaptive) {
        std::cout << "time:       adaptive to t = " << scenario.end_time << " (eta = " << scenario.eta
                  << ", max dt = " << scenario.dt << ")\n";
    } else {
        std::cout << "steps:      " << scenario.steps << " (dt = " << scenario.dt << ")\n";
    }
    std::cout << "collisions: " << (scenario.collisions ? "on" : "off") << '\n'
              << "threads:    " << threads << (eh::openmp_enabled() ? "" : " (built without OpenMP)")
              << '\n'
              << "output:     " << args.out.string() << std::endl;

    // Diagnostics use the exact O(N^2) potential, so on a big system they can cost
    // more than the simulation itself (spec 002 R18).
    const std::string warning = eh::diagnostics_cost_warning(scenario);
    if (!warning.empty()) std::cerr << "warning: " << warning << '\n';

    const bool scenario_collisions = scenario.collisions;
    eh::RunOptions options;
    options.output_dir = args.out;
    options.write_csv = args.format == "csv" || args.format == "both";
    options.write_binary = args.format == "binary" || args.format == "both";

    std::size_t next_report = 10;
    options.on_time = [&](double time, double end_time) {
        const auto percent = static_cast<std::size_t>(100.0 * time / end_time);
        if (percent >= next_report) {
            std::cout << "  " << percent << "%" << std::endl;
            next_report = percent + 10;
        }
    };

    const auto start = std::chrono::steady_clock::now();
    const eh::RunResult result = eh::run_simulation(std::move(scenario), options);
    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;

    const std::string validity = eh::post_newtonian_validity_warning(result);
    if (!validity.empty()) std::cerr << "warning: " << validity << '\n';

    std::cout.precision(6);
    std::cout << "done in " << elapsed.count() << " s\n"
              << "steps:      " << result.steps_taken << '\n'
              << "snapshots:  " << result.snapshots_written << '\n';
    if (scenario_collisions) {
        std::cout << "merges:     " << result.merges << " (" << result.final_bodies.size()
                  << " bodies left)\n";
    }
    std::cout
              << "energy:     " << result.initial.total_energy << " -> "
              << result.final_state.total_energy << '\n'
              << "max relative energy drift: " << std::scientific << result.max_energy_drift
              << '\n';
    return 0;
}

struct ClusterArgs {
    eh::ClusterOptions options;
    std::string out;  // empty: standard output
};

int cluster_command(const ClusterArgs& args) {
    const std::string toml = eh::to_toml(eh::make_random_cluster(args.options));
    if (args.out.empty()) {
        std::cout << toml;
        return 0;
    }
    std::ofstream file(args.out);
    file << toml;
    file.flush();
    if (!file) throw eh::IoError("cannot write: " + args.out);
    std::cout << "wrote " << args.out << '\n';
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    CLI::App app{"Event Horizon: orbit, planet, star and black hole simulator"};
    app.set_version_flag("--version", EH_VERSION);
    app.require_subcommand(1);

    RunArgs run_args;
    CLI::App* run = app.add_subcommand("run", "Run a scenario file");
    run->add_option("scenario", run_args.scenario, "Path to a scenario TOML file")
        ->required()
        ->check(CLI::ExistingFile);
    run->add_option("--threads", run_args.threads, "Number of threads (0 = OpenMP default)")
        ->check(CLI::NonNegativeNumber);
    run->add_option("--diagnostics-interval", run_args.diagnostics_interval,
                    "Compute diagnostics every N steps (overrides the scenario)")
        ->check(CLI::PositiveNumber);
    run->add_option("--out", run_args.out, "Output directory")->capture_default_str();
    run->add_option("--format", run_args.format, "Snapshot format")
        ->check(CLI::IsMember({"csv", "binary", "both"}))
        ->capture_default_str();

    ClusterArgs cluster_args;
    CLI::App* cluster =
        app.add_subcommand("generate-cluster", "Generate a seeded random star cluster scenario");
    cluster->add_option("--bodies", cluster_args.options.bodies, "Number of bodies")
        ->check(CLI::Range(2, 10000000))
        ->capture_default_str();
    cluster->add_option("--seed", cluster_args.options.seed, "Random seed")->capture_default_str();
    std::string model = "uniform";
    std::string integrator = "velocity_verlet";
    std::string force = "direct";
    cluster->add_option("--model", model, "Cluster shape")
        ->check(CLI::IsMember({"uniform", "cold", "plummer"}))
        ->capture_default_str();
    cluster->add_option("--integrator", integrator, "Integrator written to the scenario")
        ->check(CLI::IsMember({"leapfrog", "velocity_verlet", "yoshida4", "hermite4"}))
        ->capture_default_str();
    cluster->add_option("--force", force, "Force model written to the scenario")
        ->check(CLI::IsMember({"direct", "barnes_hut"}))
        ->capture_default_str();
    cluster->add_option("--theta", cluster_args.options.theta, "Barnes-Hut opening angle")
        ->capture_default_str();
    cluster->add_option("--radius", cluster_args.options.radius,
                        "Collision radius of every body (0 = point masses)")
        ->capture_default_str();
    cluster->add_flag("--collisions", cluster_args.options.collisions, "Enable collisions");
    cluster->add_option("--diagnostics-interval", cluster_args.options.diagnostics_interval,
                        "Steps between diagnostics rows")
        ->capture_default_str();
    cluster->add_option("--dt", cluster_args.options.dt, "Time step")->capture_default_str();
    cluster->add_option("--steps", cluster_args.options.steps, "Number of steps")
        ->capture_default_str();
    cluster->add_option("--softening", cluster_args.options.softening, "Softening length")
        ->capture_default_str();
    cluster->add_option("--out", cluster_args.out, "Output file (default: standard output)");

    try {
        app.parse(argc, argv);
        if (cluster->parsed()) {
            cluster_args.options.model = model == "cold"      ? eh::ClusterModel::Cold
                                         : model == "plummer" ? eh::ClusterModel::Plummer
                                                              : eh::ClusterModel::Uniform;
            cluster_args.options.integrator =
                integrator == "leapfrog"     ? eh::IntegratorKind::Leapfrog
                : integrator == "yoshida4"   ? eh::IntegratorKind::Yoshida4
                : integrator == "hermite4"   ? eh::IntegratorKind::Hermite4
                                             : eh::IntegratorKind::VelocityVerlet;
            cluster_args.options.force =
                force == "barnes_hut" ? eh::ForceKind::BarnesHut : eh::ForceKind::Direct;
        }
    } catch (const CLI::ParseError& e) {
        return app.exit(e);
    }

    try {
        if (run->parsed()) return run_command(run_args);
        return cluster_command(cluster_args);
    } catch (const eh::Error& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 1;
    }
}
