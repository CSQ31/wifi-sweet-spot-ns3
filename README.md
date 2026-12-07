# wifi-sweet-spot ns3

English | [繁體中文](README.zh-TW.md)

ns3 scripts for simulating scenarios in which dynamic 802.11 frame aggregation is studied.

A previous version of this study can be found here: https://github.com/Wi5/ns3_802.11_frame_aggregation


## Citation
If you use this code, please cite the next research article (final reference still pending):

Jose Saldana, Omer Topal, Jose Ruiz-Mas, Julian Fernandez-Navajas, "Finding the Sweet Spot for Frame Aggregation in 802.11 WLANs," in IEEE Communications Letters, vol. 25, no. 4, pp. 1368-1372, April 2021, doi: [10.1109/LCOMM.2020.3044231](https://doi.org/10.1109/LCOMM.2020.3044231)

https://ieeexplore.ieee.org/document/9291427

Author's self-archive version: https://github.com/wifi-sweet-spot/ns3/blob/main/LCOMM3044231_authors_version.pdf


## Content of the repository

```
CMakeLists.txt        builds every cc/*.cc as a program, linked with lib/*.cc
cc/
  sweet-spot-paper.cc         the experiments of the paper (refactored v199)
  wifi-realistic-scenarios.cc life-like scenarios (s1, s2a, s2b, s3, s4)
lib/                  reusable modules (no main)
  ampdu-controller            A-MPDU algorithms: noagg, always, m1, m2 (pure logic)
  ampdu-actuator              sets <AC>_MaxAmpduSize of a node (fails if nothing matched)
  association-tracker         STA -> AP association, multi-flow flags, handoff by channel switch
  flow-kpi-monitor            per-interval delay/jitter/throughput of each flow (FlowMonitor)
  central-aggregation-manager every interval: KPIs -> controller of each AP -> actuator
  packet-latency-recorder     per-packet app-layer latency CSV via RxWithSeqTsSize
  result-writer               <name>_<surname>_flows.txt and <name>_average.txt
sh/
  exp1.sh             experiment A: Fig. 2 of the paper (plotted by plot_fig2.py;
                      several seeds averaged by summarize_fig2.py)
  exp2.sh             experiment B: Fig. 4-9, one test of legacy/sh/ per argument
                      (plotted by plot_exp2.py)
  exp_realistic.sh    realistic scenarios runner (s1, s2a, s2b, s3, s4; plotted by
                      plot_realistic.py)
docs/
  PAPER_TESTS.md      each test of the paper and how to run it (Traditional Chinese)
  reproduce_report.md report of the ns-3.48 port and of Fig. 2 (Traditional Chinese)
  experiment_design.md experiment specification for Phase 1 & Phase 2 (Traditional Chinese)
  TEAM_GUIDE.md       5-person execution & result merging guide (Traditional Chinese)
  AGENT_GUIDE.md      instructions for teammates' AI coding agents (Traditional Chinese)
run.sh                smoke test (4 APs, 10 s)
legacy/               original programs and scripts, not built (see legacy/README.md)
```

The original programs (v199, v199b, v199b11-b16, v215; ns-3.48 port) are in
`legacy/cc/`; their ns-3.30 versions are in the git history.
`cc/sweet-spot-paper.cc` keeps only what the paper uses
(802.11ac, SpectrumWifiPhy, topology 2, no video). It creates the ns-3 objects
in the same order as v199, so for the same `RngRun` it writes exactly the same
`_KPIs.txt`, `_AMPDUvalues.txt`, `_flows.txt` and `_average.txt` files as v199
(checked with `legacy/verify.sh` for noagg, always, m1 and m2).

### A-MPDU algorithms (`--algo`)

| `--algo` | Paper | v199 parameters |
|---|---|---|
| `noagg` | No aggregation | `--rateAPsWithAMPDUenabled=0.0` |
| `always` | Aggregation always active | `--rateAPsWithAMPDUenabled=1.0 --aggregationDynamicAlgorithm=0` |
| `m1` | Method #1: linear decrease (10 x `stepAdjustAmpdu`), linear increase (`stepAdjustAmpdu`) | `--aggregationDynamicAlgorithm=1 --methodAdjustAmpdu=0` |
| `m2` | Method #2: x `m2Decrease` at or above the budget, x `m2Increase` below | `--aggregationDynamicAlgorithm=1 --methodAdjustAmpdu=3` |

Defaults: `--m2Increase=2.0 --m2Decrease=0.618` (v199). Note that the paper's
Fig. 4-7 curve of Method #2 (`test521.sh`) used v199b11, i.e. `--m2Increase=1.618`.

Other options of the controller: `--latencyBudget` (s), `--stepAdjustAmpdu`
(bytes), `--maxAmpduSize`, `--timeMonitorKPIs` (control interval, s) and
`--controlStas` (also apply the AP's size to its non-VoIP STAs, default 1 as
v199). New algorithms implement `AmpduController` in `lib/ampdu-controller.h`
and are added to `CreateController()`.

### Figures of the paper

`sweet-spot-paper` runs one simulation; `sh/exp1.sh` (Fig. 2) and
`sh/exp2.sh <test>` (Fig. 4-9) run it for every number of users and seed of
the original scripts in `legacy/sh/`. See [PAPER_TESTS.md](docs/PAPER_TESTS.md) for
each test, its options and the tests that are not ported (`test414`,
`test432`, `test434`).

v199 options that no longer exist: `wifiModel`, `version80211`,
`errorRateModel`, `topology`, `enablePcap`, `generateHistograms`,
`numberVideoDownload`, `aggregationDisableAlgorithm`, `rateAPsWithAMPDUenabled`,
`aggregationDynamicAlgorithm`, `methodAdjustAmpdu` (and the v215 dual-band
options).

## How to use it

From the ns-3 root (native ns-3.48/3.49 or inside the Docker container):

```bash
./ns3 run "sweet-spot-paper --help"
bash scratch/wifi-sweet-spot/run.sh                           # smoke test
bash scratch/wifi-sweet-spot/sh/exp1.sh                       # Fig. 2 (3 runs of 180 s) and plot
bash scratch/wifi-sweet-spot/sh/exp2.sh test431 test521       # Fig. 4-9 runs
USERS=2 SEEDS=1 bash scratch/wifi-sweet-spot/sh/exp2.sh test431

# Realistic scenarios (s1, s2a, s2b, s3, s4)
./ns3 run "wifi-realistic-scenarios --help"
bash scratch/wifi-sweet-spot/sh/exp_realistic.sh s1 s4        # run selected scenarios
PILOT=1 SEEDS=1 bash scratch/wifi-sweet-spot/sh/exp_realistic.sh all

# Aggregate & plot (outputs to out/wifi-sweet-spot/figures/)
python3 scratch/wifi-sweet-spot/plot_exp2.py
python3 scratch/wifi-sweet-spot/plot_realistic.py
```

`sweet-spot-paper` writes `<name>_<surname>_KPIs.txt`, `_AMPDUvalues.txt`,
`_positions.txt`, `_flows.txt` (appended) and `<name>_average.txt` (appended)
to `out/wifi-sweet-spot/<exp1|exp2|smoke|verify>/`.
`wifi-realistic-scenarios` writes independent per-run `_summary.json`,
`_packets.csv`, `_ampdu.txt`, `_chunks.csv` and `_handoffs.csv` files to
`out/wifi-sweet-spot/realistic/<scenario>/`.
See [TEAM_GUIDE.md](docs/TEAM_GUIDE.md) and [experiment_design.md](docs/experiment_design.md)
for the full experiment specification and 5-person execution workflow.

## Ported to ns-3.48

The original programs were ported from ns-3.30.1 to ns-3.48 before the
refactoring (the ns-3.30 versions are in the git history). Changes:

| ns-3.30.1 | ns-3.48 |
|---|---|
| `YansWifiPhyHelper::Default ()`, `SpectrumWifiPhyHelper::Default ()` | plain constructors |
| `WIFI_PHY_STANDARD_80211n_5GHZ` / `_2_4GHZ` / `80211ac` / `80211g` / `80211a` | `WIFI_STANDARD_80211n` / `80211ac` / `80211g` / `80211a`; the band is now given by the channel |
| PHY attributes `ChannelNumber`, `ChannelWidth` (now read-only) and `WifiPhy::SetChannelNumber ()` (removed) | `ChannelSettings` attribute, built by `ChannelSettingsStr ()` (channels 1-14 -> 2.4 GHz / 20 MHz; others -> 5 GHz / `--channelWidth`) |
| PHY attribute `ShortGuardEnabled` | removed (short GI is disabled by default) |
| `ns3::WifiPhy::EnergyDetectionThreshold` | `ns3::WifiPhy::RxSensitivity` |
| Config paths with `$ns3::RegularWifiMac/` | removed from the path (`.../Mac/BE_MaxAmpduSize`, `.../Mac/$ns3::StaWifiMac/Assoc`) |
| `TcpWestwood` + `ProtocolType=WESTWOODPLUS` | `TcpWestwoodPlus` |
| `Ptr == 0`, `isnan` | `Ptr == nullptr`, `std::isnan` |
| `InetSocketAddress::SetTos ()` (removed) | `Tos` attribute of the client application (`UdpClient`, `BulkSend`) |
| VLA `FlowStatistics x[n]` passed to `Simulator::Schedule` | `static_cast<FlowStatistics*> (x)` |
| STA->AP matching with a hard-coded `"02-06-" << mac` prefix | `Address (mac)` (the `Address` type id of `Mac48Address` is 01 in ns-3.48, so the hard-coded prefix never matched: no STA was ever found under its AP and the algorithms saw a VoIP latency of 0). `lib/` compares `Mac48Address` values directly. |

Important: with `$ns3::RegularWifiMac` in the path, `Config::Set` matched no
object and silently did nothing, i.e. the dynamic A-MPDU algorithm had no
effect. `lib/ampdu-actuator.cc` uses `Config::SetFailSafe` and aborts if the
path matches nothing.

Note: the PHY/MAC models changed between ns-3.30 and ns-3.48, so the results
are expected to follow the same trends as the paper, not to be identical.

## Paired four-delay study

The four-delay controller and its matched symmetric linear baseline are retained
in `cc/sweet-spot-delay-study.cc`, with the parallel runner `run_delay_study.py`.
This separate executable preserves the original single-AP experiment and its
packet-deadline, aggregation and decision logs. It is built by the same CMake
configuration as the modular programs. Its policies are selected with
`run_delay_study.py --policies linear four-delay`.

See [DELAY_HISTORY_STUDY.md](docs/DELAY_HISTORY_STUDY.md) for build commands,
parameters, controller rules and output definitions. These controllers are not
registered in the modular `--algo` factory; the paper and realistic-scenario
programs retain their existing `noagg`, `always`, `m1` and `m2` choices.
The original `legacy/cc/` reference programs remain unchanged for regression
comparison, and `legacy/verify.sh` does not overwrite the delay-study source.

`plot_fig2.py` supports both workflows: without arguments it reads the paper
experiment under `out/wifi-sweet-spot/exp1/` and writes combined and individual
panels; `--study-dir <results> --run <RngRun>` plots the completed paired-study
policies in that results directory.
