#!/bin/bash
# Experiment A: the runs behind Fig. 2 (legacy/sh/test451/452/453, 1 user, seed 2):
#   1 AP, 1 TCP download user + 1 VoIP upload user, 180 s, RngRun=2
#   fig2a: no aggregation        (test451)
#   fig2b: aggregation always on (test452)
#   fig2c: dynamic algorithm, Method #1 (--algo=m1), as stated in the paper
#          text. Note: legacy/sh/test453.sh uses Method #2 (--algo=m2).
# Then plot them with plot_fig2.py -> scratch/wifi-sweet-spot/fig2.png
# Run inside the container, from the ns-3 root:
#   bash scratch/wifi-sweet-spot/sh/exp1.sh
# See docs/PAPER_TESTS.md for the other tests of the paper.
cd "$(dirname "$0")/../../.." || exit 1

COMMON=(
  --simulationTime=180
  --numberVoIPupload=1 --numberTCPdownload=1
  --nodeMobility=2 --constantSpeed=1
  --number_of_APs=1 --number_of_APs_per_row=1 --distance_between_APs=50
  --arpAliveTimeout=1.0
  --outputFileSurname=seed-2
  --rateModel=Ideal --writeMobility=1
  --numChannels=16 --verboseLevel=0 --printSeconds=30
  --channelWidth=20 --propagationLossModel=2 --powerLevel=-3
  --prioritiesEnabled=0 --RtsCtsThreshold=0
  --timeMonitorKPIs=0.25 --latencyBudget=0.004 --stepAdjustAmpdu=3000
)

run() {
  local name=$1; shift
  rm -f "${name}"_* # outputs are appended to, so start clean
  echo "=== ${name} $(date)"
  NS_GLOBAL_VALUE="RngRun=2" ./ns3 run \
    "sweet-spot-paper ${COMMON[*]} --outputFileName=${name} $*" || exit 1
}

run fig2a --algo=noagg
run fig2b --algo=always
run fig2c --algo=m1

# uv picks the right environment: scratch/lab/.venv on macOS,
# /opt/venv (UV_PROJECT_ENVIRONMENT) inside the dev container
uv run --project scratch/lab python scratch/wifi-sweet-spot/plot_fig2.py
