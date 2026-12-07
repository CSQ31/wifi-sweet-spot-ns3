# wifi-sweet-spot ns3

[English](README.md) | 繁體中文

用 ns-3 模擬 802.11 動態訊框聚合（A-MPDU）的實驗程式。

這個研究的前一個版本：https://github.com/Wi5/ns3_802.11_frame_aggregation


## 引用

使用這份程式碼時，請引用以下論文：

Jose Saldana, Omer Topal, Jose Ruiz-Mas, Julian Fernandez-Navajas, "Finding the Sweet Spot for Frame Aggregation in 802.11 WLANs," in IEEE Communications Letters, vol. 25, no. 4, pp. 1368-1372, April 2021, doi: [10.1109/LCOMM.2020.3044231](https://doi.org/10.1109/LCOMM.2020.3044231)

https://ieeexplore.ieee.org/document/9291427

作者自行公開的版本：https://github.com/wifi-sweet-spot/ns3/blob/main/LCOMM3044231_authors_version.pdf


## 目錄結構

```
CMakeLists.txt        把每個 cc/*.cc 編成一個程式，並連結 lib/*.cc
cc/
  sweet-spot-paper.cc         論文的實驗（由 v199 重構而來）
  wifi-realistic-scenarios.cc 生活化泛用場景（s1、s2a、s2b、s3、s4）
lib/                  可重用的模組（沒有 main）
  ampdu-controller            A-MPDU 演算法：noagg、always、m1、m2（純演算法邏輯）
  ampdu-actuator              設定節點的 <AC>_MaxAmpduSize（路徑比對不到物件就中止）
  association-tracker         STA 與 AP 的關聯狀態、多工流量旗標，以及換手機制
  flow-kpi-monitor            每個 flow 每個區間的延遲、jitter、吞吐量（FlowMonitor）
  central-aggregation-manager 每個區間：KPI -> 各 AP 的演算法 -> 套用 A-MPDU
  packet-latency-recorder     透過 RxWithSeqTsSize 記錄 App 層逐封包延遲 CSV
  result-writer               <name>_<surname>_flows.txt 和 <name>_average.txt
sh/
  exp1.sh             實驗 A：論文的 Fig. 2（用 plot_fig2.py 畫圖；
                      多個 seed 時由 summarize_fig2.py 取平均）
  exp2.sh             實驗 B：Fig. 4-9，每個參數對應 legacy/sh/ 的一個 test
                      （用 plot_exp2.py 彙整與畫圖）
  exp_realistic.sh    生活化場景批次腳本（s1、s2a、s2b、s3、s4；用 plot_realistic.py 畫圖）
docs/
  PAPER_TESTS.md      論文每個 test 的對照和執行方式
  reproduce_report.md 移植到 ns-3.48 和重現 Fig. 2 的報告
  experiment_design.md 實驗設計與規格說明書
  TEAM_GUIDE.md       5 人分工執行與結果統整指南
  AGENT_GUIDE.md      給組員 AI Agent 閱讀的工作守則
run.sh                smoke test（4 個 AP、10 秒）
legacy/               原始程式和腳本，不編譯（見 legacy/README.md）
```

原始程式（v199、v199b、v199b11～b16、v215，ns-3.48 移植版）放在
`legacy/cc/`；ns-3.30 的版本在 git 歷史裡。

`cc/sweet-spot-paper.cc` 只保留論文用到的功能（802.11ac、SpectrumWifiPhy、
topology 2、沒有影片串流）。它建立 ns-3 物件的順序和 v199 完全相同，所以同一個
`RngRun` 產生的 `_KPIs.txt`、`_AMPDUvalues.txt`、`_flows.txt`、`_average.txt`
都和 v199 完全一致（已用 `legacy/verify.sh` 對 noagg、always、m1、m2 驗證過）。

### A-MPDU 演算法（`--algo`）

| `--algo` | 論文 | v199 的參數 |
|---|---|---|
| `noagg` | 不聚合 | `--rateAPsWithAMPDUenabled=0.0` |
| `always` | 一直聚合 | `--rateAPsWithAMPDUenabled=1.0 --aggregationDynamicAlgorithm=0` |
| `m1` | Method #1：線性降（10 x `stepAdjustAmpdu`）、線性升（`stepAdjustAmpdu`） | `--aggregationDynamicAlgorithm=1 --methodAdjustAmpdu=0` |
| `m2` | Method #2：達到或超過預算時 x `m2Decrease`，低於預算時 x `m2Increase` | `--aggregationDynamicAlgorithm=1 --methodAdjustAmpdu=3` |

預設值是 `--m2Increase=2.0 --m2Decrease=0.618`（和 v199 相同）。注意：論文
Fig. 4-7 的 Method #2 曲線（`test521.sh`）用的是 v199b11，也就是
`--m2Increase=1.618`。

演算法的其他參數：`--latencyBudget`（秒）、`--stepAdjustAmpdu`（bytes）、
`--maxAmpduSize`、`--timeMonitorKPIs`（控制週期，秒），以及 `--controlStas`
（是否把 AP 的 A-MPDU 大小也套用到它底下的非 VoIP STA，預設 1，和 v199 相同）。

要加入新的演算法，就實作 `lib/ampdu-controller.h` 的 `AmpduController`，
再把它加進 `CreateController()`。

### 論文的各張圖

`sweet-spot-paper` 每次執行只跑一次模擬；`sh/exp1.sh`（Fig. 2）和
`sh/exp2.sh <test>`（Fig. 4-9）用 `legacy/sh/` 原始腳本的使用者數量和 seed
重複執行它。每個 test 的參數、以及未移植的 test（`test414`、`test432`、
`test434`）見 [PAPER_TESTS.md](docs/PAPER_TESTS.md)。

v199 有、但新程式已經沒有的參數：`wifiModel`、`version80211`、
`errorRateModel`、`topology`、`enablePcap`、`generateHistograms`、
`numberVideoDownload`、`aggregationDisableAlgorithm`、`rateAPsWithAMPDUenabled`、
`aggregationDynamicAlgorithm`、`methodAdjustAmpdu`（以及 v215 的雙頻段參數）。

## 使用方式

從 ns-3 根目錄執行（本機 ns-3.48/3.49 或 Docker 容器內皆可）：

```bash
./ns3 run "sweet-spot-paper --help"
bash scratch/wifi-sweet-spot/run.sh                            # smoke test
bash scratch/wifi-sweet-spot/sh/exp1.sh                        # Fig. 2（3 次 180 秒的模擬）並畫圖
bash scratch/wifi-sweet-spot/sh/exp2.sh test431 test521        # Fig. 4-9 的模擬
USERS=2 SEEDS=1 bash scratch/wifi-sweet-spot/sh/exp2.sh test431

# 生活化泛用場景（s1、s2a、s2b、s3、s4）
./ns3 run "wifi-realistic-scenarios --help"
bash scratch/wifi-sweet-spot/sh/exp_realistic.sh s1 s4         # 跑指定場景
PILOT=1 SEEDS=1 bash scratch/wifi-sweet-spot/sh/exp_realistic.sh all

# 彙整與畫圖（輸出到 out/wifi-sweet-spot/figures/）
python3 scratch/wifi-sweet-spot/plot_exp2.py
python3 scratch/wifi-sweet-spot/plot_realistic.py
```

`sweet-spot-paper` 的輸出寫在 `out/wifi-sweet-spot/<exp1|exp2|smoke|verify>/`
（含 `<name>_<surname>_KPIs.txt`、`_AMPDUvalues.txt`、`_positions.txt`、`_flows.txt`、
`<name>_average.txt`）。
`wifi-realistic-scenarios` 採一 run 一檔，將 `_summary.json`、`_packets.csv`、
`_ampdu.txt`、`_chunks.csv`、`_handoffs.csv` 寫入
`out/wifi-sweet-spot/realistic/<scenario>/`。
完整的實驗規格與 5 人分工步驟見 [experiment_design.md](docs/experiment_design.md) 與
[TEAM_GUIDE.md](docs/TEAM_GUIDE.md)。

## 移植到 ns-3.48

重構之前，原始程式先從 ns-3.30.1 移植到 ns-3.48（ns-3.30 的版本在 git 歷史裡）。
修改如下：

| ns-3.30.1 | ns-3.48 |
|---|---|
| `YansWifiPhyHelper::Default ()`、`SpectrumWifiPhyHelper::Default ()` | 直接用建構式 |
| `WIFI_PHY_STANDARD_80211n_5GHZ` / `_2_4GHZ` / `80211ac` / `80211g` / `80211a` | `WIFI_STANDARD_80211n` / `80211ac` / `80211g` / `80211a`；頻段改由頻道決定 |
| PHY 屬性 `ChannelNumber`、`ChannelWidth`（已變成唯讀）和 `WifiPhy::SetChannelNumber ()`（已移除） | `ChannelSettings` 屬性，由 `ChannelSettingsStr ()` 產生（頻道 1-14 -> 2.4 GHz / 20 MHz；其他 -> 5 GHz / `--channelWidth`） |
| PHY 屬性 `ShortGuardEnabled` | 已移除（預設不使用 short GI） |
| `ns3::WifiPhy::EnergyDetectionThreshold` | `ns3::WifiPhy::RxSensitivity` |
| 含 `$ns3::RegularWifiMac/` 的 Config 路徑 | 從路徑中拿掉（`.../Mac/BE_MaxAmpduSize`、`.../Mac/$ns3::StaWifiMac/Assoc`） |
| `TcpWestwood` + `ProtocolType=WESTWOODPLUS` | `TcpWestwoodPlus` |
| `Ptr == 0`、`isnan` | `Ptr == nullptr`、`std::isnan` |
| `InetSocketAddress::SetTos ()`（已移除） | 改設定 client 應用程式（`UdpClient`、`BulkSend`）的 `Tos` 屬性 |
| 把變長陣列 `FlowStatistics x[n]` 傳給 `Simulator::Schedule` | `static_cast<FlowStatistics*> (x)` |
| 用寫死的 `"02-06-" << mac` 前綴比對 STA 和 AP | `Address (mac)`。ns-3.48 中 `Mac48Address` 的 `Address` 類型編號是 01，寫死的前綴永遠比對不到：演算法找不到任何 AP 底下的 STA，看到的 VoIP 延遲永遠是 0。`lib/` 直接比較 `Mac48Address` 的值。 |

重要：路徑裡有 `$ns3::RegularWifiMac` 時，`Config::Set` 比對不到任何物件，
卻不會報錯、什麼都不做，所以動態 A-MPDU 演算法實際上完全沒有作用。
`lib/ampdu-actuator.cc` 改用 `Config::SetFailSafe`，路徑比對不到物件時就中止。

注意：ns-3.30 和 ns-3.48 的 PHY/MAC 模型不同，所以結果應該和論文有相同的趨勢，
但數值不會完全一樣。

## Four-delay 配對實驗

PR #1 的四筆延遲歷史控制器與對稱線性基準保留於獨立程式
`cc/sweet-spot-delay-study.cc`，以 `run_delay_study.py` 平行執行。
建置、參數及輸出定義請見 [DELAY_HISTORY_STUDY.md](docs/DELAY_HISTORY_STUDY.md)。
此程式保留原本單 AP 配對實驗；模組化程式的 `--algo` 選項維持
`noagg`、`always`、`m1`、`m2`。`legacy/cc/` 原始參考程式保持不變。
`plot_fig2.py --study-dir <results> --run <RngRun>` 可繪製配對實驗，
不帶參數時仍產出原論文實驗的合併圖及個別子圖。
