#!/bin/bash
# Phase 2 runner: realistic life-like Wi-Fi scenarios (docs/experiment_design.md).
# Designed for 5-person parallel execution: each teammate runs one scenario slice
# (s1, s2a, s2b, s3, or s4) and writes independent per-run JSON/CSV files under
# out/wifi-sweet-spot/realistic/<scenario>/.
#
# Usage (inside the ns-3 container, from the ns-3 root):
#   bash scratch/wifi-sweet-spot/sh/exp_realistic.sh s1
#   PILOT=1 SEEDS="1" bash scratch/wifi-sweet-spot/sh/exp_realistic.sh s1 s2a s2b s3 s4
#   ALGOS="noagg always m1 m2" SEEDS="1 2 3 4 5" JOBS=4 \
#     bash scratch/wifi-sweet-spot/sh/exp_realistic.sh s3
#
# Environment variables (optional):
#   ALGOS       space-separated algorithms (default: "noagg always m1 m2")
#   SEEDS       RngRun values              (default: "1 2 3 4 5")
#   JOBS        parallel workers           (default: 4)
#   PILOT       if 1, only run noagg & always (default: 0)
#   SIM_TIME    override simulation time [s] (default: 0 = scenario default)
#   EXTRA_ARGS  extra CLI flags passed to wifi-realistic-scenarios
set -euo pipefail

SCRIPT=$(realpath "$0")
cd "$(dirname "$SCRIPT")/../../.." || exit 1

JOBS=${JOBS:-4}
PILOT=${PILOT:-0}
SEEDS=${SEEDS:-"1 2 3 4 5"}
SIM_TIME=${SIM_TIME:-0}
EXTRA_ARGS=${EXTRA_ARGS:-""}

if [ "$PILOT" = "1" ]; then
  ALGOS=${ALGOS:-"noagg always"}
else
  ALGOS=${ALGOS:-"noagg always m1 m2"}
fi

if [ $# -eq 0 ]; then
  sed -n '2,20p' "$SCRIPT" | sed 's/^# \{0,1\}//'
  exit 1
fi

SCENARIOS=()
for arg in "$@"; do
  case "$arg" in
    all) SCENARIOS+=(s1 s2a s2b s3 s4) ;;
    s1|s2a|s2b|s3|s4) SCENARIOS+=("$arg") ;;
    *) echo "Unknown scenario: $arg (expected s1, s2a, s2b, s3, s4, or all)" >&2; exit 1 ;;
  esac
done

OUT_ROOT=$(pwd)/out/wifi-sweet-spot/realistic
GIT_COMMIT=$(git -C scratch/wifi-sweet-spot rev-parse --short HEAD 2>/dev/null || echo unknown)

./ns3 build scratch/wifi-sweet-spot/cc/wifi-realistic-scenarios.cc

RUN_LIST=$(mktemp /tmp/realistic_runs.XXXXXX)
trap 'rm -f "$RUN_LIST"' EXIT

for sc in "${SCENARIOS[@]}"; do
  mkdir -p "$OUT_ROOT/$sc/logs"
  for algo in $ALGOS; do
    for seed in $SEEDS; do
      # Primary run
      echo "$sc $algo 1 1 $seed" >> "$RUN_LIST"
      # Scenario 1 ablation: AP-only control (controlStas=0) for dynamic algorithms
      if [ "$sc" = "s1" ] && [ "$PILOT" != "1" ] && [ "$algo" != "noagg" ] && [ "$algo" != "always" ]; then
        echo "$sc $algo 0 1 $seed" >> "$RUN_LIST"
      fi
      # Scenario 3 ablation: no Reset() on handoff (only meaningful for stateful algorithms like ours)
      if [ "$sc" = "s3" ] && [ "$PILOT" != "1" ] && [ "$algo" != "noagg" ] && [ "$algo" != "always" ] && [ "$algo" != "m1" ] && [ "$algo" != "m2" ]; then
        echo "$sc $algo 1 0 $seed" >> "$RUN_LIST"
      fi
    done
  done
done

TOTAL=$(wc -l < "$RUN_LIST" | tr -d ' ')
echo "[exp_realistic] $TOTAL runs, $JOBS in parallel, started $(date +%T)"

run_one() {
  local sc=$1 algo=$2 ctrl_sta=$3 reset_ho=$4 seed=$5
  local tag="${sc}_algo-${algo}_ctrlsta-${ctrl_sta}_resetho-${reset_ho}_seed-${seed}"
  local out_dir="$OUT_ROOT/$sc"
  local prefix="$out_dir/$tag"
  local log_file="$out_dir/logs/${tag}.log"

  local cmd="wifi-realistic-scenarios --scenario=$sc --algo=$algo --controlStas=$ctrl_sta --resetOnHandoff=$reset_ho --simTime=$SIM_TIME --gitCommit=$GIT_COMMIT --outputPrefix=$prefix $EXTRA_ARGS"
  local t0
  t0=$(date +%s)
  if NS_GLOBAL_VALUE="RngRun=$seed" ./ns3 run --no-build "$cmd" > "$log_file" 2>&1; then
    local dt=$(( $(date +%s) - t0 ))
    echo "$(date +%T) done   $tag (${dt}s)"
  else
    echo "$(date +%T) FAILED $tag (see $log_file)" >&2
    return 1
  fi
}
export -f run_one
export OUT_ROOT SIM_TIME EXTRA_ARGS GIT_COMMIT

xargs -P "$JOBS" -L 1 bash -c 'run_one "$@"' _ < "$RUN_LIST"
echo "[exp_realistic] finished $(date +%T)"
