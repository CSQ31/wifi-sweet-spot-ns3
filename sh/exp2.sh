#!/bin/bash
# Experiment B of the paper (Fig. 4-9): the runs of legacy/sh/test4xx.sh and
# test52x.sh, with sweet-spot-paper. 16 APs, 60 s, N TCP download users and N
# VoIP upload users, for every N and seed of the original script.
#
# Usage, inside the container, from the ns-3 root:
#   bash scratch/wifi-sweet-spot/sh/exp2.sh test431 [test411 ...]
#   USERS="2 4" SEEDS="1" JOBS=8 bash scratch/wifi-sweet-spot/sh/exp2.sh test431
# Environment variables (optional):
#   USERS  values of N          (default: as the original script)
#   SEEDS  RngRun values        (default: as the original script)
#   JOBS   runs in parallel     (default: 4)
#
# Outputs, in out/wifi-sweet-spot/exp2/ under the ns-3 root, named as in the
# original scripts:
#   <test>_average.txt                          one line per run
#   <test>_TcpDownUsers-<N>_seed-<S>_*.txt      per-run files
#   <test>_logs/                                console output of each run
# Not ported: test414 (disable algorithm), test432 (Method #3), test434 (Method #4).
# See docs/PAPER_TESTS.md for what each test is.
SCRIPT=$(realpath "$0")
cd "$(dirname "$SCRIPT")/../../.." || exit 1
JOBS=${JOBS:-4}
OUT=$(pwd)/out/wifi-sweet-spot/exp2

# preset <test>: sets ALGO, DEFAULT_USERS, DEFAULT_SEEDS
preset() {
  DEFAULT_USERS=$(seq 2 2 20)
  DEFAULT_SEEDS=$(seq 1 5)
  case $1 in
    test411) ALGO="--algo=noagg" ;;
    test412) ALGO="--algo=always" ;;
    test431) ALGO="--algo=m1 --stepAdjustAmpdu=3000" ;;
    test433) ALGO="--algo=m2" ;;
    test481) ALGO="--algo=m1 --stepAdjustAmpdu=1000";  DEFAULT_SEEDS=$(seq 1 8) ;;
    test482) ALGO="--algo=m1 --stepAdjustAmpdu=5000";  DEFAULT_SEEDS=$(seq 1 8) ;;
    test483) ALGO="--algo=m1 --stepAdjustAmpdu=10000"; DEFAULT_SEEDS=$(seq 1 8) ;;
    test484) ALGO="--algo=m1 --stepAdjustAmpdu=15000"; DEFAULT_SEEDS=$(seq 1 8) ;;
    test52[1-6])
      case $1 in
        test521) ALGO="--algo=m2 --m2Increase=1.618 --m2Decrease=0.618" ;;
        test522) ALGO="--algo=m2 --m2Increase=2.618 --m2Decrease=0.618" ;;
        test523) ALGO="--algo=m2 --m2Increase=1.618 --m2Decrease=0.381" ;;
        test524) ALGO="--algo=m2 --m2Increase=2.618 --m2Decrease=0.381" ;;
        test525) ALGO="--algo=m2 --m2Increase=1.618 --m2Decrease=0.236" ;;
        test526) ALGO="--algo=m2 --m2Increase=2.618 --m2Decrease=0.236" ;;
      esac
      DEFAULT_USERS=$(seq 4 4 20)
      DEFAULT_SEEDS=$(seq 1 15) ;;
    test414|test432|test434) echo "$1: algorithm not ported"; return 1 ;;
    *) echo "$1: unknown test"; return 1 ;;
  esac
}

# parameters of legacy/sh/test431.sh, except those built into sweet-spot-paper
# and --writeMobility (its trace is large and not used)
COMMON="--simulationTime=60 --numberVoIPdownload=0 --numberTCPupload=0
  --nodeMobility=2 --constantSpeed=1
  --number_of_APs=16 --number_of_APs_per_row=4 --distance_between_APs=50
  --arpAliveTimeout=1.0 --rateModel=Ideal --writeMobility=0 --numChannels=16
  --verboseLevel=0 --printSeconds=10 --channelWidth=20 --propagationLossModel=2
  --powerLevel=-3 --prioritiesEnabled=0 --RtsCtsThreshold=0
  --timeMonitorKPIs=0.25 --latencyBudget=0.004"
COMMON=$(echo $COMMON) # one line

[ $# -eq 0 ] && { sed -n '2,20p' "$SCRIPT" | sed 's/^# \{0,1\}//'; exit 1; }

# check every test and the existing outputs before starting anything
for test in "$@"; do
  preset "$test" || exit 1
  if [ -e "$OUT/${test}_average.txt" ]; then
    echo "$OUT/${test}_average.txt already exists and would be appended to: move or delete $OUT/${test}_* first"
    exit 1
  fi
done

./ns3 build scratch/wifi-sweet-spot/cc/sweet-spot-paper.cc || exit 1

# one line per run: <test> <N> <seed> <algorithm options>
for test in "$@"; do
  preset "$test"
  mkdir -p "$OUT/${test}_logs"
  for n in ${USERS:-$DEFAULT_USERS}; do
    for seed in ${SEEDS:-$DEFAULT_SEEDS}; do
      echo "$test $n $seed $ALGO"
    done
  done
done > /tmp/exp2_runs.$$

TOTAL=$(wc -l < /tmp/exp2_runs.$$)
echo "$TOTAL runs, $JOBS in parallel, started $(date +%T)"

run_one() {
  local test=$1 n=$2 seed=$3; shift 3
  local surname="TcpDownUsers-${n}_seed-${seed}"
  if NS_GLOBAL_VALUE="RngRun=$seed" ./ns3 run --no-build --cwd "$OUT" \
       "sweet-spot-paper $COMMON $* --numberVoIPupload=$n --numberTCPdownload=$n --outputFileName=$test --outputFileSurname=$surname" \
       > "$OUT/${test}_logs/${surname}.log" 2>&1; then
    echo "$(date +%T) done   $test N=$n seed=$seed"
  else
    echo "$(date +%T) FAILED $test N=$n seed=$seed (see $OUT/${test}_logs/${surname}.log)"
  fi
}
export -f run_one
export COMMON OUT

xargs -P "$JOBS" -L 1 bash -c 'run_one "$@"' _ < /tmp/exp2_runs.$$
rm -f /tmp/exp2_runs.$$
echo "finished $(date +%T)"
