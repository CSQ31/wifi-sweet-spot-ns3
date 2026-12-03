#!/bin/bash
# Experiment A: the runs behind Fig. 2 (legacy/sh/test451/452/453, 1 user):
#   1 AP, 1 TCP download user + 1 VoIP upload user, 180 s, RngRun = seed
#   fig2a: no aggregation        (test451)
#   fig2b: aggregation always on (test452)
#   fig2c: dynamic algorithm, Method #1 (--algo=m1), as stated in the paper
#          text. Note: legacy/sh/test453.sh uses Method #2 (--algo=m2).
# The paper shows seed 2: with it, plot_fig2.py draws scratch/wifi-sweet-spot/fig2.png.
# With several seeds, summarize_fig2.py prints the mean over the seeds of each
# setting (the trajectory of the user changes with the seed).
#
# Run inside the container, from the ns-3 root:
#   bash scratch/wifi-sweet-spot/sh/exp1.sh                          # seed 2
#   SEEDS="$(seq 1 30)" JOBS=8 bash scratch/wifi-sweet-spot/sh/exp1.sh
# Environment variables (optional):
#   SEEDS  RngRun values    (default: 2)
#   JOBS   runs in parallel (default: 4)
# Outputs, in out/wifi-sweet-spot/exp1/ under the ns-3 root (deleted first):
# fig2{a,b,c}_seed-<S>_*.txt, fig2{a,b,c}_average.txt, and the console output of
# each run in logs/.
# See docs/PAPER_TESTS.md for the other tests of the paper.
cd "$(dirname "$0")/../../.." || exit 1
SEEDS=${SEEDS:-2}
JOBS=${JOBS:-4}

COMMON="--simulationTime=180
  --numberVoIPupload=1 --numberTCPdownload=1
  --nodeMobility=2 --constantSpeed=1
  --number_of_APs=1 --number_of_APs_per_row=1 --distance_between_APs=50
  --arpAliveTimeout=1.0
  --rateModel=Ideal --writeMobility=1
  --numChannels=16 --verboseLevel=0 --printSeconds=30
  --channelWidth=20 --propagationLossModel=2 --powerLevel=-3
  --prioritiesEnabled=0 --RtsCtsThreshold=0
  --timeMonitorKPIs=0.25 --latencyBudget=0.004 --stepAdjustAmpdu=3000"
COMMON=$(echo $COMMON) # one line

OUT=$(pwd)/out/wifi-sweet-spot/exp1
# outputs are appended to, so start clean
rm -rf "$OUT"
mkdir -p "$OUT/logs"
./ns3 build scratch/wifi-sweet-spot/cc/sweet-spot-paper.cc || exit 1

run_one() { # <name> <seed> <algorithm options>
  local name=$1 seed=$2; shift 2
  if NS_GLOBAL_VALUE="RngRun=$seed" ./ns3 run --no-build --cwd "$OUT" \
       "sweet-spot-paper $COMMON --outputFileName=$name --outputFileSurname=seed-$seed $*" \
       > "$OUT/logs/${name}_seed-${seed}.log" 2>&1; then
    echo "$(date +%T) done   $name seed=$seed"
  else
    echo "$(date +%T) FAILED $name seed=$seed (see $OUT/logs/${name}_seed-${seed}.log)"
  fi
}
export -f run_one
export COMMON OUT

echo "started $(date +%T)"
for seed in $SEEDS; do
  echo "fig2a $seed --algo=noagg"
  echo "fig2b $seed --algo=always"
  echo "fig2c $seed --algo=m1"
done | xargs -P "$JOBS" -L 1 bash -c 'run_one "$@"' _
echo "finished $(date +%T)"

# uv picks the right environment: scratch/lab/.venv on macOS,
# /opt/venv (UV_PROJECT_ENVIRONMENT) inside the dev container
for seed in $SEEDS; do
  if [ "$seed" = 2 ]; then
    uv run --project scratch/lab python scratch/wifi-sweet-spot/plot_fig2.py
  fi
done
if [ $(echo $SEEDS | wc -w) -gt 1 ]; then
  uv run --project scratch/lab python scratch/wifi-sweet-spot/summarize_fig2.py
fi
