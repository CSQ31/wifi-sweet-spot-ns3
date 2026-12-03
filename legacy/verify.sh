#!/bin/bash
# Check that sweet-spot-paper reproduces the original programs.
#
# Runs the original program and sweet-spot-paper with the same parameters and
# RngRun for every algorithm and compares their output files. Scenarios:
#   smoke  4 APs, 2 VoIP upload + 2 TCP download users, random walk, 10 s, RngRun=2
#   fig2   1 AP, 1 VoIP upload + 1 TCP download user (Fig. 2 setup), 30 s, RngRun=2
#   exp2   16 APs, 1 VoIP upload + 1 TCP download user (Fig. 4-9 setup,
#          legacy/sh/test4xx.sh with N=1), 60 s, RngRun=1; also compares
#          v199b11 (test521.sh) with --algo=m2 --m2Increase=1.618
# Outputs go to out/wifi-sweet-spot/verify/{old,new}/<scenario>-<algo>/ under the ns-3 root.
#
# The original programs are not built normally: this script copies them to cc/,
# builds, and removes the copies when it ends.
#
# Run inside the container, from the ns-3 root:
#   bash scratch/wifi-sweet-spot/legacy/verify.sh              # all scenarios
#   bash scratch/wifi-sweet-spot/legacy/verify.sh exp2         # only some
cd "$(dirname "$0")/../../.." || exit 1
ROOT=$(pwd)
DIR=scratch/wifi-sweet-spot
OUT=$ROOT/out/wifi-sweet-spot/verify
NEW=sweet-spot-paper
LEGACY=(wifi-central-controlled-aggregation_v199 wifi-central-controlled-aggregation_v199b11)
SCENARIOS=("$@")
[ ${#SCENARIOS[@]} -eq 0 ] && SCENARIOS=(smoke fig2 exp2)

cleanup() {
  for p in "${LEGACY[@]}"; do rm -f "$DIR/cc/$p.cc"; done
}
trap cleanup EXIT
for p in "${LEGACY[@]}"; do cp "$DIR/legacy/cc/$p.cc" "$DIR/cc/"; done
# build everything: CMake has to pick up the copied files first
./ns3 build || exit 1
rm -rf "$OUT"

COMMON=(
  --numberVoIPdownload=0 --numberTCPupload=0
  --nodeMobility=2 --constantSpeed=1 --distance_between_APs=50
  --arpAliveTimeout=1.0 --rateModel=Ideal --channelWidth=20 --powerLevel=-3
  --prioritiesEnabled=0 --RtsCtsThreshold=0 --propagationLossModel=2
  --timeMonitorKPIs=0.25 --latencyBudget=0.004 --stepAdjustAmpdu=3000
  --verboseLevel=0 --printSeconds=0 --writeMobility=0
  --outputFileName=verify
)
# parameters that only the original programs have (built into the new one)
OLD_ONLY=(--wifiModel=1 --version80211=1 --errorRateModel=0 --topology=2
          --enablePcap=0 --generateHistograms=0 --aggregationDisableAlgorithm=0)

SMOKE=(--simulationTime=10 --numberVoIPupload=2 --numberTCPdownload=2
       --number_of_APs=4 --number_of_APs_per_row=2 --numChannels=4)
FIG2=(--simulationTime=30 --numberVoIPupload=1 --numberTCPdownload=1
      --number_of_APs=1 --number_of_APs_per_row=1 --numChannels=16)
EXP2=(--simulationTime=60 --numberVoIPupload=1 --numberTCPdownload=1
      --number_of_APs=16 --number_of_APs_per_row=4 --numChannels=16)

# original program and its parameters equivalent to an algorithm
old_program() {
  case $1 in
    m2b11) echo wifi-central-controlled-aggregation_v199b11 ;;
    *)     echo wifi-central-controlled-aggregation_v199 ;;
  esac
}
old_algo() {
  case $1 in
    noagg)    echo "--rateAPsWithAMPDUenabled=0.0 --aggregationDynamicAlgorithm=0" ;;
    always)   echo "--rateAPsWithAMPDUenabled=1.0 --aggregationDynamicAlgorithm=0" ;;
    m1)       echo "--rateAPsWithAMPDUenabled=1.0 --aggregationDynamicAlgorithm=1 --methodAdjustAmpdu=0" ;;
    m2|m2b11) echo "--rateAPsWithAMPDUenabled=1.0 --aggregationDynamicAlgorithm=1 --methodAdjustAmpdu=3" ;;
  esac
}
new_algo() {
  case $1 in
    m2b11) echo "--algo=m2 --m2Increase=1.618 --m2Decrease=0.618" ;;
    *)     echo "--algo=$1" ;;
  esac
}

run() { # <program> <dir> <rngrun> <args...>
  local program=$1 dir=$2 rngrun=$3; shift 3
  mkdir -p "$dir"
  NS_GLOBAL_VALUE="RngRun=$rngrun" ./ns3 run --no-build --cwd "$dir" "$program $*" \
    > "$dir/stdout.txt" 2>&1 || { echo "FAILED: $program $* (see $dir/stdout.txt)"; exit 1; }
}

# compare <case> <file> [cut-fields]: optional cut to skip columns that are known to differ
compare() {
  local case=$1 file=$2 fields=$3 a b
  a=$OUT/old/$case/$file
  b=$OUT/new/$case/$file
  if [ ! -e "$a" ] && [ ! -e "$b" ]; then return; fi
  if [ -n "$fields" ]; then
    diff -q <(cut -f "$fields" "$a") <(cut -f "$fields" "$b") > /dev/null
  else
    diff -q "$a" "$b" > /dev/null
  fi
  if [ $? -eq 0 ]; then
    echo "  same      $file"
  else
    echo "  DIFFERENT $file"
    STATUS=1
  fi
}

STATUS=0
for scenario in "${SCENARIOS[@]}"; do
  ALGOS=(noagg always m1 m2)
  case $scenario in
    smoke) ARGS=("${SMOKE[@]}"); RNGRUN=2 ;;
    fig2)  ARGS=("${FIG2[@]}"); RNGRUN=2 ;;
    exp2)  ARGS=("${EXP2[@]}"); RNGRUN=1; ALGOS+=(m2b11) ;;
    *) echo "unknown scenario: $scenario (smoke, fig2, exp2)"; exit 1 ;;
  esac
  for algo in "${ALGOS[@]}"; do
    case=$scenario-$algo
    echo "=== $case $(date +%T)"
    run "$(old_program $algo)" "$OUT/old/$case" $RNGRUN \
      "${COMMON[*]} ${ARGS[*]} ${OLD_ONLY[*]} $(old_algo $algo) --outputFileSurname=$case"
    run "$NEW" "$OUT/new/$case" $RNGRUN \
      "${COMMON[*]} ${ARGS[*]} $(new_algo $algo) --outputFileSurname=$case"
    compare "$case" "verify_${case}_KPIs.txt"
    compare "$case" "verify_${case}_AMPDUvalues.txt"
    compare "$case" "verify_${case}_flows.txt"
    compare "$case" "verify_average.txt"
    # column 3 (port label) differs on purpose: v199 writes <first port of the class> + <STA index>
    compare "$case" "verify_${case}_positions.txt" "1,2,4-"
  done
done

if [ $STATUS -eq 0 ]; then
  echo "All outputs are identical."
else
  echo "Some outputs differ; inspect them with e.g. diff $OUT/old/<case>/<file> $OUT/new/<case>/<file>"
fi
exit $STATUS
