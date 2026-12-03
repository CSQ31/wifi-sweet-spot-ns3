#!/bin/bash
# Check that sweet-spot-paper reproduces wifi-central-controlled-aggregation_v199.
#
# Runs both programs with the same parameters and RngRun for every algorithm,
# in two short scenarios, and compares their output files:
#   smoke  4 APs, 2 VoIP upload + 2 TCP download users, random walk, 10 s
#   fig2   1 AP, 1 VoIP upload + 1 TCP download user (Fig. 2 setup), 30 s
# Outputs go to scratch/wifi-sweet-spot/verify/{old,new}/<scenario>-<algo>/.
#
# v199 is not built any more: copy it back to cc/ first (remove it afterwards).
# Run inside the container, from the ns-3 root:
#   cp scratch/wifi-sweet-spot/legacy/cc/wifi-central-controlled-aggregation_v199.cc scratch/wifi-sweet-spot/cc/
#   bash scratch/wifi-sweet-spot/legacy/verify.sh
#   rm scratch/wifi-sweet-spot/cc/wifi-central-controlled-aggregation_v199.cc
cd "$(dirname "$0")/../../.." || exit 1
ROOT=$(pwd)
OUT=$ROOT/scratch/wifi-sweet-spot/verify
OLD=wifi-central-controlled-aggregation_v199
NEW=sweet-spot-paper

./ns3 build "scratch/wifi-sweet-spot/cc/${OLD}.cc" "scratch/wifi-sweet-spot/cc/${NEW}.cc" || exit 1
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
# parameters that only v199 has (the new program has these values built in)
OLD_ONLY=(--wifiModel=1 --version80211=1 --errorRateModel=0 --topology=2
          --enablePcap=0 --generateHistograms=0 --aggregationDisableAlgorithm=0)

SMOKE=(--simulationTime=10 --numberVoIPupload=2 --numberTCPdownload=2
       --number_of_APs=4 --number_of_APs_per_row=2 --numChannels=4)
FIG2=(--simulationTime=30 --numberVoIPupload=1 --numberTCPdownload=1
      --number_of_APs=1 --number_of_APs_per_row=1 --numChannels=16)

# v199 parameters equivalent to --algo
old_algo() {
  case $1 in
    noagg)  echo "--rateAPsWithAMPDUenabled=0.0 --aggregationDynamicAlgorithm=0" ;;
    always) echo "--rateAPsWithAMPDUenabled=1.0 --aggregationDynamicAlgorithm=0" ;;
    m1)     echo "--rateAPsWithAMPDUenabled=1.0 --aggregationDynamicAlgorithm=1 --methodAdjustAmpdu=0" ;;
    m2)     echo "--rateAPsWithAMPDUenabled=1.0 --aggregationDynamicAlgorithm=1 --methodAdjustAmpdu=3" ;;
  esac
}

run() { # <program> <dir> <args...>
  local program=$1 dir=$2; shift 2
  mkdir -p "$dir"
  NS_GLOBAL_VALUE="RngRun=2" ./ns3 run --no-build --cwd "$dir" "$program $*" \
    > "$dir/stdout.txt" 2>&1 || { echo "FAILED: $program $* (see $dir/stdout.txt)"; exit 1; }
}

# compare <file> [cut-fields]: optional cut to skip columns that are known to differ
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
for scenario in smoke fig2; do
  if [ $scenario = smoke ]; then ARGS=("${SMOKE[@]}"); else ARGS=("${FIG2[@]}"); fi
  for algo in noagg always m1 m2; do
    case=$scenario-$algo
    echo "=== $case $(date +%T)"
    run "$OLD" "$OUT/old/$case" "${COMMON[*]} ${ARGS[*]} ${OLD_ONLY[*]} $(old_algo $algo) --outputFileSurname=$case"
    run "$NEW" "$OUT/new/$case" "${COMMON[*]} ${ARGS[*]} --algo=$algo --outputFileSurname=$case"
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
