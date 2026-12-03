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
  sweet-spot-paper.cc the experiments of the paper (refactored v199)
lib/                  reusable modules (no main)
  ampdu-controller        A-MPDU algorithms: noagg, always, m1, m2 (pure logic)
  ampdu-actuator          sets <AC>_MaxAmpduSize of a node (fails if nothing matched)
  association-tracker     STA -> AP association, handoff by channel switch
  flow-kpi-monitor        per-interval delay/jitter/throughput of each flow (FlowMonitor)
  central-aggregation-manager  every interval: KPIs -> controller of each AP -> actuator
  result-writer           <name>_<surname>_flows.txt and <name>_average.txt
fig2.sh, plot_fig2.py experiment A: Fig. 2 of the paper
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

The scripts in `legacy/sh/` use 16 APs and 60 s (1 AP and 180 s for Fig. 1-3),
N TCP download users and as many VoIP upload users (N up to 20), and several
seeds (see each script). Their algorithm options map to `sweet-spot-paper` as
follows:

| Script | Figure | `sweet-spot-paper` |
|---|---|---|
| `test411.sh` | 4-7, no aggregation | `--algo=noagg` |
| `test412.sh` | 4-7, aggregation always active | `--algo=always` |
| `test414.sh` | 4-7, disable algorithm | not ported |
| `test431.sh` | 4-7 and 8, Method #1 | `--algo=m1 --stepAdjustAmpdu=3000` |
| `test481.sh`-`test484.sh` | 8, Method #1 steps | `--algo=m1 --stepAdjustAmpdu=1000 / 5000 / 10000 / 15000` |
| `test521.sh` | 4-7 and 9, Method #2 | `--algo=m2 --m2Increase=1.618 --m2Decrease=0.618` |
| `test522.sh` | 9 | `--algo=m2 --m2Increase=2.618 --m2Decrease=0.618` |
| `test523.sh` | 9 | `--algo=m2 --m2Increase=1.618 --m2Decrease=0.381` |
| `test524.sh` | 9 | `--algo=m2 --m2Increase=2.618 --m2Decrease=0.381` |
| `test525.sh` | 9 | `--algo=m2 --m2Increase=1.618 --m2Decrease=0.236` |
| `test526.sh` | 9 | `--algo=m2 --m2Increase=2.618 --m2Decrease=0.236` |
| `test433.sh` | - | `--algo=m2` (v199 factors 2 / 0.618) |
| `test432.sh`, `test434.sh` | 4-7, Methods #3, #4 | not ported |
| `test451/452/453` | 1-3 | `fig2.sh` |

v199 options that no longer exist: `wifiModel`, `version80211`,
`errorRateModel`, `topology`, `enablePcap`, `generateHistograms`,
`numberVideoDownload`, `aggregationDisableAlgorithm`, `rateAPsWithAMPDUenabled`,
`aggregationDynamicAlgorithm`, `methodAdjustAmpdu` (and the v215 dual-band
options).

## How to use it

Inside the ns-3.49 container, from the ns-3 root:

```bash
./ns3 run "sweet-spot-paper --help"
bash scratch/wifi-sweet-spot/run.sh    # smoke test
bash scratch/wifi-sweet-spot/fig2.sh   # Fig. 2 (3 runs of 180 s) and its plot
```

Output files are written to the current directory (the ns-3 root):
`<name>_<surname>_KPIs.txt`, `_AMPDUvalues.txt`, `_positions.txt`,
`_flows.txt` (appended) and `<name>_average.txt` (appended, one line per run).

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
