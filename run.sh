#!/bin/bash
# Smoke test: Method #1 (legacy/sh/test431.sh parameters), small scale.
# Outputs, and the console output (run.log), go to out/wifi-sweet-spot/smoke/
# under the ns-3 root.
cd "$(dirname "$0")/../.." || exit 1
OUT=$(pwd)/out/wifi-sweet-spot/smoke
rm -rf "$OUT"
mkdir -p "$OUT"

ARGS=(
  --simulationTime=10
  --numberVoIPupload=2
  --numberTCPdownload=2
  --nodeMobility=2
  --constantSpeed=1
  --number_of_APs=4
  --number_of_APs_per_row=2
  --distance_between_APs=50
  --arpAliveTimeout=1.0
  --outputFileName=smoke
  --outputFileSurname=test
  --rateModel=Ideal
  --writeMobility=0
  --numChannels=4
  --verboseLevel=1
  --printSeconds=1
  --channelWidth=20
  --propagationLossModel=2
  --powerLevel=-3
  --prioritiesEnabled=0
  --RtsCtsThreshold=0
  --algo=m1
  --timeMonitorKPIs=0.25
  --latencyBudget=0.004
  --stepAdjustAmpdu=3000
)

./ns3 run --cwd "$OUT" "scratch/wifi-sweet-spot/cc/sweet-spot-paper.cc ${ARGS[*]}" 2>&1 \
  | tee "$OUT/run.log"
