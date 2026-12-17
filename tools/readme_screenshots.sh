#!/usr/bin/env bash
# Regenerates the images of the README into docs/images/ (spec 004 T28).
# Runs the simulations and renders them with the software renderer: no GPU or display needed.
# Usage, from the repository root after building the default preset: tools/readme_screenshots.sh
set -euo pipefail

sim=build/default/src/event-horizon
view=build/default/src/event-horizon-view
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
out=docs/images
mkdir -p "$out"

run() {  # name, scenario file
    "$sim" run "$2" --out "$work/$1" --format binary > /dev/null 2>&1
}
shot() {  # name, image, options...
    local name=$1 image=$2
    shift 2
    "$view" screenshot "$work/$name/snapshots.ehs" --size 960x540 -o "$out/$image" "$@"
}

run planets scenarios/solar-system.toml
shot planets solar-system.png --frame 400 --target massive --zoom 7 --pitch 1.0 --trails 75

run stars scenarios/plummer-10k.toml
shot stars star-cluster.png --frame 0 --zoom 1.3

run s2 scenarios/s2-sgr-a.toml
shot s2 s2-sgr-a.png --frame 1960 --target massive --zoom 1.0 --pitch 1.5707 --yaw -0.95 --trails 1900

# The shipped scenario stores 21 frames; smooth trails need many more.
sed -e 's/^output_interval = .*/output_interval = 10/' -e 's/^steps = .*/steps = 2600/' \
    scenarios/black-hole-accretion.toml > "$work/accretion.toml"
run hole "$work/accretion.toml"
shot hole black-hole.png --frame 250 --target massive --zoom 3.2 --pitch 0.6 --trails 90
