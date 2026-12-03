#!/bin/bash
# Experiments of docs/reproduce_report.md section 3.3 (Method #1 keeps much
# less TCP throughput than in the paper). Fig. 2 setup (1 AP, 1 TCP download +
# 1 VoIP upload user), 120 s, the same seeds for every case.
#   e1  ARP: noagg and m1, with --arpAliveTimeout=1.0 (as the paper's scripts)
#       and 100 (the scripts' commented-out single-AP option). 4 cases.
#   e2  fixed A-MPDU size (--algo=always --maxAmpduSize), ARP timeout 100:
#       1600, 4000, 8000, 16000, 65535 bytes. 5 cases.
# Then analyze_diff2.py prints, for each case and seed, the TCP throughput, the
# UDP delay, the share of intervals above the 4 ms budget and of the gaps
# between them that last 1.0-1.25 s, and for m1 the A-MPDU size.
#
# Run inside the container, from the ns-3 root:
#   bash scratch/wifi-sweet-spot/sh/diff2.sh e1 [e2]
#   SEEDS="1 2 3 4 5" JOBS=8 bash scratch/wifi-sweet-spot/sh/diff2.sh e2
# Environment variables (optional):
#   SEEDS  RngRun values    (default: 1 2 3)
#   JOBS   runs in parallel (default: 4)
# Outputs: out/wifi-sweet-spot/diff2/<e1|e2>/ under the ns-3 root (deleted first),
# <case>_seed-<S>_*.txt, and the console output of each run in logs/.
cd "$(dirname "$0")/../../.." || exit 1
SEEDS=${SEEDS:-1 2 3}
JOBS=${JOBS:-4}

# as sh/exp1.sh, but 120 s and no mobility trace
COMMON="--simulationTime=120
  --numberVoIPupload=1 --numberTCPdownload=1
  --nodeMobility=2 --constantSpeed=1
  --number_of_APs=1 --number_of_APs_per_row=1 --distance_between_APs=50
  --rateModel=Ideal --writeMobility=0
  --numChannels=16 --verboseLevel=0 --printSeconds=30
  --channelWidth=20 --propagationLossModel=2 --powerLevel=-3
  --prioritiesEnabled=0 --RtsCtsThreshold=0
  --timeMonitorKPIs=0.25 --latencyBudget=0.004 --stepAdjustAmpdu=3000"
COMMON=$(echo $COMMON) # one line

# cases <exp>: one line per case, "<name> <options>"
cases() {
  case $1 in
    e1)
      echo "noagg-arp1 --algo=noagg --arpAliveTimeout=1.0"
      echo "noagg-arp100 --algo=noagg --arpAliveTimeout=100"
      echo "m1-arp1 --algo=m1 --arpAliveTimeout=1.0"
      echo "m1-arp100 --algo=m1 --arpAliveTimeout=100" ;;
    e2)
      for size in 1600 4000 8000 16000 65535; do
        echo "fixed-$size --algo=always --maxAmpduSize=$size --arpAliveTimeout=100"
      done ;;
    *) return 1 ;;
  esac
}

[ $# -eq 0 ] && { sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; exit 1; }
for exp in "$@"; do
  cases "$exp" > /dev/null || { echo "unknown experiment: $exp (e1, e2)"; exit 1; }
done

./ns3 build scratch/wifi-sweet-spot/cc/sweet-spot-paper.cc || exit 1

run_one() { # <out dir> <case> <seed> <options>
  local out=$1 name=$2 seed=$3; shift 3
  if NS_GLOBAL_VALUE="RngRun=$seed" ./ns3 run --no-build --cwd "$out" \
       "sweet-spot-paper $COMMON --outputFileName=$name --outputFileSurname=seed-$seed $*" \
       > "$out/logs/${name}_seed-${seed}.log" 2>&1; then
    echo "$(date +%T) done   $name seed=$seed"
  else
    echo "$(date +%T) FAILED $name seed=$seed (see $out/logs/${name}_seed-${seed}.log)"
  fi
}
export -f run_one
export COMMON

for exp in "$@"; do
  OUT=$(pwd)/out/wifi-sweet-spot/diff2/$exp
  rm -rf "$OUT"
  mkdir -p "$OUT/logs"
  echo "=== $exp started $(date +%T)"
  cases "$exp" | while read -r name options; do
    for seed in $SEEDS; do echo "$OUT $name $seed $options"; done
  done | xargs -P "$JOBS" -L 1 bash -c 'run_one "$@"' _
  echo "=== $exp finished $(date +%T)"
  # uv picks the right environment: scratch/lab/.venv on macOS,
  # /opt/venv (UV_PROJECT_ENVIRONMENT) inside the dev container
  uv run --project scratch/lab python scratch/wifi-sweet-spot/analyze_diff2.py "$exp"
done
