# 專題實驗設計書：動態 A-MPDU 聚合演算法之精簡復現與生活化泛用評估

本文件針對 `wifi-sweet-spot` 專題，定義一套具備學術嚴謹性的完整實驗規格（涵蓋控制變因、操縱變因、應變變因、量測方法、實驗環境、5 人平行分工與最終圖表呈現），以「**原論文實驗 A & B（維持原樣對齊基準）** + **生活化四場景（深度泛用驗證）**」兩階段架構，驗證動態 A-MPDU 調整演算法與自研演算法之泛用性。

---

## 一、可行性總評與現有 `lib/` 架構整合分析

> [!TIP]
> **總評：高度可行，且專案重構後的 `lib/` 模組已鋪好大部分基礎。**
> 原論文實驗 A、B 維持 `cc/sweet-spot-paper.cc` 不改動，由 5 位組員平行分工即可快速完成；階段二新建 `cc/wifi-realistic-scenarios.cc`，搭配 Pilot 鑑別力檢查與逐封包量測，全面驗證演算法在真實生活場景的表現與適用邊界。

### 1. 現有架構已可直接復用的部分
- **演算法熱插拔（`lib/ampdu-controller.{h,cc}`）**：已具備 `AmpduController` 抽象介面、`ControllerInput`（含 `maxVoipDelay`、`voipDelays`、`now`）、`Reset()` 與 `CreateController()`。自研演算法（`--algo=ours`）只需繼承 `AmpduController` 並註冊進 `CreateController()`，即可同時套用於原論文實驗與生活化四場景。
- **精準 AC 佇列與雙向控制（`lib/ampdu-actuator.{h,cc}`、`lib/central-aggregation-manager.{h,cc}`）**：
  - `SetMaxAmpduSize(nodeId, bytes, acs)` 已內建 `AcMask`（`AC_MASK_BE`、`AC_MASK_BK`、`AC_MASK_VI`、`AC_MASK_VO`、`AC_MASK_ALL`）與 `Config::SetFailSafe` 防呆。
  - `CentralAggregationManager` 已提供 `SetAcMask()`（新場景改用 `AC_MASK_BE | AC_MASK_BK`，不干擾 `AC_VO`）與 `SetControlStas(bool)`（可直接支援場景 1 的「僅控 AP vs. 雙向皆控」消融實驗）。
- **階段一實驗直接沿用（`cc/sweet-spot-paper.cc` + `sh/exp1.sh` / `sh/exp2.sh`）**：不需改動原實驗邏輯，`sh/exp2.sh` 已支援 `USERS`、`SEEDS`、`JOBS` 環境變數與平行執行。
- **獨立執行檔建置（`CMakeLists.txt`）**：凡放在 `cc/*.cc` 的新模擬程式都會自動編成獨立執行檔並連結 `lib/*.cc`。

### 2. 為支援生活化四場景，需對 `lib/` 做的 4 項擴充與實作注意
1. **支援單一 STA 多重流量（場景 1 筆電雙向 TCP、場景 2 單裝置多工、雙向 VoIP）**：
   - 現況：`AssociationTracker` 的 `StaInfo.app` 為單一 `AppType`；`FlowKpiMonitor` 的 `m_bySta` 為一對一映射（一台 STA 僅能註冊一條 flow）；`CentralAggregationManager::Tick()` 以 `IsVoip(sta.app)` 排除所有 VoIP STA 不調整 A-MPDU。
   - **擴充方案**：
     - `FlowKpiMonitor` 支援一台 STA 註冊多條 flow（標記是否為延遲敏感 VoIP flow），讓 `CentralAggregationManager` 能收集雙向 VoIP 與多工 STA 的延遲。
     - `AssociationTracker` / `CentralAggregationManager` 改以能力旗標判斷（例如 `hasVoip`、`hasBulk`），使場景 2 的多工 STA 既回報 VoIP 延遲，其 `AC_BE` 也能受 `SetMaxAmpduSize(..., AC_MASK_BE)` 調控（同時確保 `legacy/verify.sh` 行為不變）。
2. **支援不受控的外部 AP（場景 4 鄰居 AP）**：
   - 現況：`CentralAggregationManager` 會為 `AssociationTracker` 內的每一個 AP 建立 controller；若鄰居 AP 也註冊進 tracker，執行 `--algo=noagg` 會連鄰居一起關掉聚合。
   - **擴充方案**：鄰居 AP **不註冊進 `AssociationTracker`**（或於 `ApInfo` 新增 `bool controlled = true` 旗標，由 `CentralAggregationManager` 跳過 `controlled == false` 的 AP），且鄰居 AP 必須使用**不同 SSID**（如自家 `home-ap`、鄰居 `neighbor-ap`），避免自家 STA 關聯到鄰居 AP。
3. **新增 App 層逐封包延遲記錄模組（`lib/packet-latency-recorder.{h,cc}`）**：
   - 控制迴路（0.25 s）仍沿用 `FlowKpiMonitor`；評估指標（P95/P99、Jitter、4 ms 違規率）不需自訂新 Header，直接啟用 ns-3.49 `OnOffApplication` 內建的 `EnableSeqTsSizeHeader = true`，由 `packet-latency-recorder` 掛接 `PacketSink` 的 `RxWithSeqTsSize` trace，讀取 `SeqTsSizeHeader::GetTs()` 與接收時刻差值寫入 CSV。
4. **場景 3 的換手回呼串接**：
   - 目前 `sweet-spot-paper.cc` 並未呼叫 `AssociationTracker::SetAssocChangeCallback()`；此回呼邏輯需在 `wifi-realistic-scenarios.cc` 中全新實作，於 VoIP STA 換手至新 AP 時呼叫目標 AP 的 `manager.GetController(newApIndex).Reset()`。

### 3. 開跑前必做：Pilot 鑑別力檢查關卡（防止所有演算法退化為 `always`）

> [!WARNING]
> **關鍵物理差異**：原論文實驗 B 設定 `--prioritiesEnabled=0`（所有流量都在 `AC_BE`）。階段二場景 1、2a、3、4 將 VoIP 放入 `AC_VO` 後，因 EDCA 優先權高，VoIP 在 `always` 下的 0.25 s 區間平均延遲可能原本就遠低於 4 ms，導致控制器永遠停在 `65535 B`，使 `m1`、`m2`、`ours` 全部等同 `always`、失去鑑別力。

- **強制檢查流程**：階段二每個場景在正式批次執行前，**必先只跑 `noagg` 與 `always` 兩組（1–2 seeds）進行 Pilot 檢查**。
- **通過條件**：在 `always` 下，VoIP 的 0.25 s 區間平均延遲必須有明顯區段高於 4 ms（能實際觸發控制器調降 A-MPDU）。若未達此條件，則需加重該場景的背景負載（例如增加背景 TCP 裝置數、調整距離／MCS 或改為無優先權對照）直到具鑑別力為止。

---

## 二、兩階段整體實驗策略

| 階段 | 目的 | 程式基礎 | 耗時狀態 |
| --- | --- | --- | --- |
| **階段一：原論文實驗 A & B（維持原樣不改動）** | 直接沿用既有 `sweet-spot-paper`，5 人分工每人跑 1 種演算法，與論文趨勢對齊 | `cc/sweet-spot-paper.cc` + `sh/exp1.sh` / `sh/exp2.sh` | **待實測**（註：專案實測單執行緒 1 個完整腳本約 1 小時；4 核平行受節能核影響，先實測 1 run 再回填） |
| **階段二：生活化四場景（泛用性驗證）** | 打破原論文理想假設，在異質流量、突發負載、單裝置多工、換手、同頻干擾下全面評估 | 新建 `cc/wifi-realistic-scenarios.cc`（復用 `lib/`） | **待實測**（開跑前先各場景跑 1 run 實測牆鐘時間再回填） |

### 階段一規格（原論文實驗 A & B — 不需改動模擬程式）

- **實驗 A（Fig. 2）**：已完成重現，維持現狀；加入 `ours` 後只需用 `sh/exp1.sh` 補跑 1 次即可對照。
- **實驗 B（Fig. 4–7）**：**完全沿用 `cc/sweet-spot-paper.cc` 與 `sh/exp2.sh`**，僅於 `lib/ampdu-controller` 加入 `ours` 並於 `sh/exp2.sh` 新增 preset `test_ours`。
- **統一參數防錯**：`sh/exp2.sh` 中 `test52x` 的預設值為 `USERS=4,8,…,20` × `SEEDS=1..15`（75 runs），與其他 test（`N=2..20` × 5 seeds，50 runs）不同。為確保 Fig. 2 各曲線 X 軸與樣本數完全對齊，**5 位組員一律顯式指定相同的 `USERS` 與 `SEEDS`**：
  - **完整版**：`USERS="2 4 6 8 10 12 14 16 18 20" SEEDS="1 2 3 4 5"`（每人固定 50 runs）。
  - **精簡版（快速迭代用）**：`USERS="4 8 12 16 20" SEEDS="1 2 3"`（每人固定 15 runs）。

---

## 三、實驗環境與控制變因（Control Variables）

所有生活化場景（階段二）均固定以下底層環境參數（所有選項均寫死，避免跨組員實作不一致）：

| 類別 | 參數名稱 | 固定設定值 | 說明 / 依據 |
| --- | --- | --- | --- |
| **模擬器** | ns-3 版本與編譯模式 | ns-3.49 (`optimized` profile) | 與容器環境一致，加速模擬 |
| **無線標準** | Wi-Fi 標準與頻段 | IEEE 802.11ac, 5 GHz, 20 MHz, 1 SS | 沿用原論文無線標準設定 |
| **PHY 模型** | PHY / Channel | `SpectrumWifiPhy` + `MultiModelSpectrumChannel` | 場景 4 同頻 OBSS 干擾必需；全場景統一 |
| **傳播模型** | Path Loss / Delay | `LogDistancePropagationLossModel`（$\gamma=3.0$）+ `ConstantSpeedPropagationDelayModel` | 模擬室內隔牆衰減（註：原論文 `exp2.sh` 使用 `--propagationLossModel=2` 即 `FriisSpectrumPropagationLossModel` + `--powerLevel=-3 dBm`，兩階段目的不同，刻意區分） |
| **發射功率** | `TxPowerStart` / `TxPowerEnd` | 一般場景固定 `16 dBm`（場景 3 換手校準值另載於第六節） | 固定發射功率，避免與路徑損耗交互影響 |
| **速率控制** | Remote Station Manager | `IdealWifiManager` | 排除速率控制演算法變異，專注評估 A-MPDU 影響 |
| **MAC 佇列** | `QosSupported` & `WifiMacQueue` | `QosSupported = true`；`MaxSize = 500p`、`MaxDelay = 500ms` | 寫死 ns-3 預設值，區分 `AC_VO` 與 `AC_BE` |
| **Queue Disc** | Traffic Control (`QueueDisc`) | 場景 1、2a、3、4：ns-3.49 預設 `MqQueueDisc`（各 AC 下為 `FqCoDelQueueDisc`）<br>**場景 2b**：改用 `FifoQueueDisc`（`pfifo`）或移除 QueueDisc | 預設 FQ-CoDel 會按 flow 隔離並抑制排隊延遲；場景 2b 刻意停用 AQM 以真實重現同佇列 Bufferbloat，報告中明確說明此設定 |
| **A-MPDU 範圍** | 下限 / 上限 | $L_{\min} = 1600\text{ B}$（MTU+100）<br>$L_{\max} = 65535\text{ B}$ | 對應 `ControllerParams::{minAmpdu, maxAmpdu}` |
| **控制器參數** | 取樣與調整週期 $T_c$ | `0.25 s`（250 ms） | 與原論文一致 |
| **延遲預算** | Latency Budget $B$ | `4 ms`（0.004 s） | 對應 `ControllerParams::latencyBudget` |
| **傳輸層** | TCP 擁塞控制 / MSS | 寫死 **`TcpCubic`**，SegmentSize = `1448 B` | 貼近現代系統預設值，統一固定 |
| **有線骨幹** | AP ↔ Server 鏈路 | Point-to-Point：`1 Gbps`，延遲寫死 **`1 ms`** | 確保瓶頸只在無線段且固定基線延遲 |
| **模擬時間** | 總長與暖機期 | 場景 1、2a、2b、4：總長 **45 s**（暖機 `0–5 s`，統計 `5–45 s` 共 40 s）<br>**場景 3（漫遊）**：總長 **120 s**（暖機 `0–5 s`，統計 `5–120 s` 共 115 s） | 消除 TCP 慢啟動雜訊；場景 3 延長時間以確保足夠換手樣本數 |
| **統計重複** | 隨機種子（Seeds） | 每組條件跑 **5 個獨立 seeds**（`RngRun = 1..5`） | 5 seeds（$df = 4$）計算 95% CI 採用 Student-$t$ 分佈（$t_{0.975, 4} \approx 2.776$），區間較寬須於報告預先說明；若特定場景變異過大可增至 10 seeds |

---

## 四、操縱變因（Independent Variables）

### 1. 主變因：A-MPDU 動態調整演算法（對照組設計）

每個場景皆跑以下 5 組演算法（參數全部寫死，透過 `--algo` 切換）：

| 代號 | `--algo` 名稱 | `exp2.sh` Preset | 調整策略說明 | 角色定位 |
| --- | --- | --- | --- | --- |
| **B1** | `noagg` | `test411` | 固定關閉聚合（`BE_MaxAmpduSize = 0`） | 延遲下界基準（最低延遲、最低吞吐） |
| **B2** | `always` | `test412` | 固定最大聚合（`BE_MaxAmpduSize = 65535 B`） | 吞吐上界基準（最高吞吐、最高延遲） |
| **P1** | `m1` | `test431` | 論文 Method #1：超過預算線性降（`-10 × 3000 B`）、低於預算線性升（`+3000 B`） | 論文反應式基準 1 |
| **P2** | `m2` | `test521` | 論文 Method #2：寫死 **`m2Increase = 1.618, m2Decrease = 0.618`**（與論文 Fig. 4–7 及 `test521` 一致） | 論文反應式基準 2 |
| **Ours** | `ours` | `test_ours` | 團隊自研之趨勢預測型演算法（依歷史延遲視窗趨勢預判調控） | 本專題核心驗證對象 |

### 2. 次變因：實驗場景與消融對照

- **場景切換**：場景 1（客廳混合）、場景 2a（多工有 QoS）、場景 2b（多工無 QoS）、場景 3（雙 AP 漫遊）、場景 4（鄰居 OBSS 干擾）。
- **消融對照 A（於場景 1）**：`SetControlStas(false)`（僅控 AP 下行）vs. `SetControlStas(true)`（AP + 關聯 STA 雙向皆控）。
- **消融對照 B（於場景 3，僅對 `ours`）**：換手至新 AP 時呼叫目標 AP 的 `AmpduController::Reset()`（重置延遲歷史）vs. 不重置（註：`m1`、`m2` 無內部狀態，其 `Reset()` 為空實作，故此消融僅針對有狀態的 `ours` 進行）。

---

## 五、應變變因與觀察指標（Dependent Variables & Metrics）

捨棄單一平均延遲，改以**分應用體驗指標（Application-level QoE Metrics）**加上**系統控制品質指標**進行全面評估：

> [!IMPORTANT]
> **量測口徑與 4 ms 門檻說明**：
> 1. **控制目標 vs. 逐封包指標差異**：控制器每 0.25 s 讀取的是 `FlowMonitor` 的**區間平均延遲**（目標壓在 4 ms 以下），而下表 VoIP P95 與 4 ms 違規率計算的是 **App 層逐封包延遲**；因此即使演算法運作正常，**P95 本來就會高於 4 ms**，報告中須明確註明，避免誤判。
> 2. **遺失封包處理**：P95、P99、Jitter 與 4 ms 違規率皆**僅針對已接收封包（received packets）計算**；**封包遺失率（Packet Loss %）**單獨作為獨立指標並列呈現，不將遺失封包混入百分位延遲中。

| 應用 / 維度 | 觀察指標 | 計算定義與量測來源 | 目標方向 / 參考門檻 |
| --- | --- | --- | --- |
| **大檔傳輸 (TCP)** | 1. 總吞吐量（Mbps）<br>2. 上下行吞吐量（Mbps） | 統計區間內接收總位元數 ÷ 統計秒數（`PacketSink`） | 越高越好（越接近 `always` 越佳） |
| **語音通話 (VoIP)** | 1. 平均延遲（ms）<br>2. **P95 延遲（ms）**<br>3. **Jitter（ms）**<br>4. **4 ms 違規率（%）**<br>5. **封包遺失率（%）** | `PacketSink::RxWithSeqTsSize` 逐封包記錄（僅計已收封包）：<br>- P95：第 95 百分位單向延遲<br>- Jitter：$\text{mean}(\|d_i - d_{i-1}\|)$<br>- 違規率：$\frac{\#(d_i > 4\text{ ms})}{N_{\text{rx}}} \times 100\%$ | 越低越好；違規率與 P95 顯著低於 `always`，且遺失率接近 0% |
| **線上遊戲 (UDP, `AC_BE`)** | 1. 平均延遲（ms）<br>2. **P99 尾端延遲（ms）**<br>3. 爆 Ping 比例（`> 30 ms` %）<br>4. 封包遺失率（%） | `PacketSink::RxWithSeqTsSize` 逐封包記錄 | P99 越低越好（避免偶發卡頓） |
| **4K 串流 (Chunk TCP)** | 1. **區塊無卡頓率（%）**<br>2. 平均區塊下載時間（s） | 自訂輕量 Chunk TCP App：每 2.0 s 循序拉取 4 MB 區塊（超時則等完成後再發下一個，不重疊）；統計 `耗時 <= 2.0 s` 的區塊比例 | 越接近 100% 越好 |
| **控制器行為 (系統面)** | 1. **A-MPDU 震盪度**<br>2. **A-MPDU 平均大小（B）**<br>3. 停留 `minAmpdu` 比例（%）<br>4. 實際換手次數（場景 3） | 從 `ampduFileName` 計算 $\frac{1}{K}\sum \|A_t - A_{t-1}\|$ 與停留比例；場景 3 從 `AssociationTracker` 輸出換手總次數 | 評估趨勢型演算法是否更平滑，以及是否陷入無效降載 |
| **綜合權衡 (視覺化)** | **Pareto 權衡圖** | X 軸：VoIP P95 延遲（ms）；Y 軸：TCP 總吞吐量（Mbps） | 越往**左上角**（低延遲 + 高吞吐）越優 |

---

## 六、四大生活化場景詳細規格

### 場景 1：居家／宿舍客廳（多裝置異質混合流量）

- **拓樸**：1 AP 位於 `(0, 0, 1.5)`，4 台 STA 分佈於半徑 5–12 m 內（靜態或微幅移動 0.3 m/s，模擬室內走動）。
- **角色與流量配置**：
  1. **STA 1（筆電，下載 + 備份）**：下行 `BulkSend` TCP（`AC_BE`）+ 上行 `BulkSend` TCP（`AC_BE`），雙向滿載。
  2. **STA 2（手機，語音通話）**：雙向 `OnOffApplication`（UDP，`EnableSeqTsSizeHeader=true`，`ToS=0xc0` → `AC_VO`），每 20 ms 傳 160 B（G.711 等級，雙向各 64 kbps）。
  3. **STA 3（電視，4K 串流）**：下行自訂輕量 **Chunk TCP App**（`AC_BE`），每 2.0 s 循序拉取 4 MB 區塊（若上個區塊超時 > 2.0 s，等下載完成後才立即發出下一次請求，不重疊並發）。
  4. **STA 4（桌機，線上遊戲）**：雙向 `OnOffApplication`（UDP，`EnableSeqTsSizeHeader=true`，`ToS=0x00` → `AC_BE`），每 16 ms 傳 80 B（約 60 Hz）。
- **驗證假說**：面對每 2 秒週期性突發的 4K 區塊拉取與雙向 TCP 搶佔，趨勢預測型演算法（`ours`）的 A-MPDU 震盪度與 VoIP 4 ms 違規率應明顯低於反應式 `m1` / `m2`，且雙向皆控優於僅控 AP。（開跑前先通過 Pilot 檢查，若 `AC_VO` 下負載不足則增加背景 TCP 裝置數。）

### 場景 2：單一裝置多工（邊下載邊通話／遊戲）

- **拓樸**：1 AP 位於 `(0, 0, 1.5)`，2 台靜態 STA 位於 `(8, 0, 1.0)` 與 `(-8, 0, 1.0)`。
- **流量配置**：每台 STA **同時**執行「背景系統更新（下行滿載 TCP，`AC_BE`）」＋「雙向語音／遊戲（每 20 ms 傳 160 B UDP，`EnableSeqTsSizeHeader=true`）」。
  - **子場景 2a（有 QoS + 預設 FQ-CoDel）**：UDP 設 `ToS=0xc0`（`AC_VO`），保留預設 `MqQueueDisc (FqCoDel)`。驗證在有 EDCA 佇列隔離時，動態聚合能否兼顧低延遲與高吞吐。
  - **子場景 2b（無 QoS + `FifoQueueDisc`）**：UDP 設 `ToS=0x00`（`AC_BE`），且改用 `FifoQueueDisc`（`pfifo`）或移除 QueueDisc。**此設定最接近原論文（`prioritiesEnabled=0`）的前提**，直接檢驗當 TCP 與 UDP 共用同一個 FIFO 佇列且混包聚合時，調降 `BE_MaxAmpduSize` 的實際壓低延遲效果與 Bufferbloat 互動現象。

### 場景 3：辦公室／走廊漫遊（精簡雙 AP 換手）

- **拓樸**：2 AP 位於 `(0, 0, 2.5)`（Ch 36）與 `(50, 0, 2.5)`（Ch 40），共用同一個漫遊 SSID，搭配 `AssociationTracker::EnableChannelSwitchOnDeassoc(true, 20)`。發射功率與 `RxSensitivity` 經事前校準，使覆蓋於 $x = 25\text{ m}$ 處交界並穩定觸發換手。
- **模擬時間與移動設定**：總長 **120 s**（暖機 `0–5 s`，統計 `5–120 s`）。
- **角色與流量配置**：
  - AP #1 與 AP #2 底下各有 2 台靜態背景裝置（1 台 TCP 下載 + 1 台 TCP 上傳）。
  - 1 台漫遊手機（雙向 VoIP，`AC_VO`）以 **2.0 m/s** 沿直線在 $x \in [5, 45]\text{ m}$ 折返移動（單趟 20 s，115 s 統計期間可穩定觸發 **5～6 次換手**，並輸出實際換手次數確認）。
- **驗證假說**：量測換手前後 $\Delta t \in [-3, +5]\text{ s}$ 窗口的 VoIP 延遲尖峰與恢復時間，並針對 `ours` 比較「換手時呼叫**新關聯 AP（目標 AP）**的 `Reset()`」vs.「不重置」對演算法收斂速度的影響。

### 場景 4：公寓鄰居干擾（同頻 OBSS 競爭）

- **拓樸**：2 AP 相距 20 m——自家 AP #1 位於 `(0, 0, 1.5)`（SSID = `home-ap`），鄰居 AP #2 位於 `(20, 0, 1.5)`（SSID = `neighbor-ap`），**共用頻道 Ch 36（5 GHz, 20 MHz）**。
- **角色與流量配置**：
  - **AP #1（自家，受控）**：跑「場景 1」的 4 台混合流量裝置，啟用各待測演算法。
  - **AP #2（鄰居，不受控）**：**不註冊進 `AssociationTracker`**（或標記 `controlled = false`），底下 1–2 台 STA 跑固定最大聚合（65535 B）的滿載下行 TCP。
- **驗證假說**：檢驗當延遲主因來自外部鄰居搶通道時，演算法是否會陷入「無效降載」（A-MPDU 鎖死在 1600 B 導致自家吞吐暴跌但延遲無法改善），評估演算法在真實公寓環境的強健性（Robustness）。

---

## 七、5 人團隊平行分工與資料合併規範

為避免跨機器檔案覆寫、確保實驗結果可重現且可公平比較，採用「**階段一按演算法切分、階段二按場景切分**」的 5 人分工策略：

### 1. 階段一（原論文實驗 B）分工表 — 按演算法切分
每個人跑不同 `<test>`，輸出的 `out/wifi-sweet-spot/exp2/<test>_average.txt` 檔名天然不衝突。**所有人一律顯式帶入相同的 `USERS` 與 `SEEDS`**（避免 `test521` 預設 75 runs 與其他 test 預設 50 runs 不一致）：

| 成員 | 負責 Preset | 完整版執行指令（每人固定 50 runs；精簡版改為 `USERS="4 8 12 16 20" SEEDS="1 2 3"`） | 耗時 |
| --- | --- | --- | --- |
| **成員 1** | `test411`（`noagg`） | `USERS="2 4 6 8 10 12 14 16 18 20" SEEDS="1 2 3 4 5" JOBS=4 bash scratch/wifi-sweet-spot/sh/exp2.sh test411` | 待實測 |
| **成員 2** | `test412`（`always`） | `USERS="2 4 6 8 10 12 14 16 18 20" SEEDS="1 2 3 4 5" JOBS=4 bash scratch/wifi-sweet-spot/sh/exp2.sh test412` | 待實測 |
| **成員 3** | `test431`（`m1`） | `USERS="2 4 6 8 10 12 14 16 18 20" SEEDS="1 2 3 4 5" JOBS=4 bash scratch/wifi-sweet-spot/sh/exp2.sh test431` | 待實測 |
| **成員 4** | `test521`（`m2`） | `USERS="2 4 6 8 10 12 14 16 18 20" SEEDS="1 2 3 4 5" JOBS=4 bash scratch/wifi-sweet-spot/sh/exp2.sh test521` | 待實測 |
| **成員 5** | `test_ours`（`ours`） | `USERS="2 4 6 8 10 12 14 16 18 20" SEEDS="1 2 3 4 5" JOBS=4 bash scratch/wifi-sweet-spot/sh/exp2.sh test_ours` | 待實測 |

### 2. 階段二（生活化四場景）分工表 — 按場景切分
**為何按場景切分？** 若組員電腦架構不同（如 Apple Silicon vs. x86），由**同一人跑完同一場景內的全部 5 種演算法**，可保證同場景內的演算法比較 100% 處於完全相同的硬體與浮點環境；同時每人也能先執行自己場景的 Pilot 檢查並深入確認物理現象。

| 成員 | 負責場景與任務 | 條件組合數（每組 5 seeds） | 輸出目錄 | 耗時 |
| --- | --- | --- | --- | --- |
| **成員 1** | **場景 1**（客廳混合 + 單／雙向控制消融） | (5 演算法 + 1 單向對照) × 5 = 30 runs | `out/wifi-sweet-spot/realistic/s1/` | 待實測 |
| **成員 2** | **場景 2a**（單裝置多工，有 QoS + FQ-CoDel） | 5 演算法 × 5 = 25 runs | `out/wifi-sweet-spot/realistic/s2a/` | 待實測 |
| **成員 3** | **場景 2b**（單裝置多工，無 QoS + `FifoQueueDisc`） | 5 演算法 × 5 = 25 runs | `out/wifi-sweet-spot/realistic/s2b/` | 待實測 |
| **成員 4** | **場景 3**（雙 AP 漫遊 120 s + `ours` 重置消融） | (5 演算法 + 1 `ours` 不重置對照) × 5 = 30 runs | `out/wifi-sweet-spot/realistic/s3/` | 待實測 |
| **成員 5** | **場景 4**（公寓鄰居同頻 OBSS 干擾） | 5 演算法 × 5 = 25 runs | `out/wifi-sweet-spot/realistic/s4/` | 待實測 |

### 3. 跨機器協作防踩坑規範
1. **鎖定程式碼與環境**：開跑前全員 `git pull` 到**同一個 commit hash**，並在相同的 Docker 容器（ns-3.49、`optimized` profile）下編譯執行。
2. **一 Run 一檔、絕不追加寫入**：階段二的輸出採每個 run 獨立存檔（如 `s1_algo-m1_ctrlsta-1_seed-1_summary.json` 與 `*_packets.csv`），合併時只需把 5 個子資料夾放進同一個 `out/wifi-sweet-spot/realistic/` 即可。
3. **腳本支援分片參數**：`sh/exp_realistic.sh` 設計為可指定場景參數（例如 `JOBS=4 bash scratch/wifi-sweet-spot/sh/exp_realistic.sh s3`）與 `--pilot` 模式（只跑 `noagg`、`always` 做鑑別力檢查）。

---

## 八、最終結果呈現規劃（表格與圖表清單）

最終報告固定產出以下 **2 張核心表格 + 8 張圖表**（誤差線統一標明 `mean ± 95% CI (t-dist, df=4)` 或 `mean ± SD`）：

### 表格清單（Tables）

| 編號 | 表格名稱 | 欄位內容 | 呈現目的 |
| --- | --- | --- | --- |
| **Table 1** | **原論文實驗 B 彙總表** | 列：5 種演算法<br>欄：VoIP 平均延遲（ms）、TCP 總吞吐量（Mbps）、相對 `always` 吞吐保留率（%）、延遲降幅（%） | 量化對齊原論文趨勢，證明基準線與自研演算法在標準環境的表現。 |
| **Table 2** | **生活化四場景綜合體驗總表（壓軸總表）** | 列：5 種演算法<br>欄：依場景分組列出 TCP 吞吐量、VoIP P95、4 ms 違規率、VoIP 遺失率、遊戲 P99、4K 無卡頓率、A-MPDU 震盪度（`mean ± std`，最佳值粗體） | 一張表總結全專題所有場景與多維度 QoE 勝負。 |

### 圖表清單（Figures）

| 編號 | 圖表名稱與類型 | 座標軸與視覺設計 | 想傳達的核心故事 |
| --- | --- | --- | --- |
| **Fig. 1** | **實驗 A 時間序列對照圖**<br>*(多子圖折線圖，已有 `fig2.png` 擴充)* | X 軸：時間 `0–120 s`<br>Y 軸（雙軸）：TCP 吞吐量（Mbps）+ VoIP 延遲（ms），另附 A-MPDU 大小子圖 | 展示單一使用者下 `noagg` / `always` / `m1` / `ours` 的即時行為差異。 |
| **Fig. 2** | **實驗 B 擴展性趨勢圖**<br>*(1×2 並列折線圖 + 誤差線)* | X 軸：使用者數 $N$（`2..20`）<br>左圖 Y 軸：VoIP 平均延遲（ms，含 **4 ms 預算虛線**）<br>右圖 Y 軸：TCP 總吞吐量（Mbps） | 重現原論文 Fig. 4–7 主結論，展示負載升高時各演算法的擴展性。 |
| **Fig. 3** | **跨場景 Sweet Spot Pareto 權衡圖（核心總覽圖）**<br>*(2×2 散點圖 + 十字誤差線)* | 4 個子圖對應場景 1、2b、3、4（或 1、2a、3、4）<br>X 軸：VoIP **P95 延遲（ms）**（越左越好）<br>Y 軸：TCP **總吞吐量（Mbps）**（越上越好） | **全報告最重要的一張圖**：一眼看出自研演算法是否最靠近**左上角（高吞吐 + 低延遲）**。 |
| **Fig. 4** | **場景 1 突發流量微觀波形剖析**<br>*(3 層堆疊時間序列，取代表性 seed)* | X 軸：時間 `15–35 s`（放大 20 秒區間）<br>上層：4K Chunk TCP 突發吞吐波形<br>中層：VoIP 延遲波形（標 4 ms 參考線）<br>下層：A-MPDU 大小曲線（`m1` vs. `m2` vs. `ours`） | 直觀對比反應式演算法遇到 4K 突發時的「劇烈鋸齒震盪」與趨勢預測型演算法的「平滑預判」。 |
| **Fig. 5** | **場景 1 多維度應用體驗 & 雙向控制消融圖**<br>*(分組長條圖 + 誤差線)* | (a) 各演算法的 4 ms 違規率（%）、遊戲 P99（ms）、4K 無卡頓率（%）、A-MPDU 震盪度<br>(b) 小圖對比「僅控 AP」vs.「AP + STA 雙向皆控」的 VoIP P95 延遲 | 證明多應用體驗同步改善，並驗證「上傳 TCP 也必須受控」的必要性。 |
| **Fig. 6** | **場景 2 單裝置多工：有 QoS vs. 無 QoS 延遲分佈**<br>*(1×2 累積分佈函數 CDF 曲線)* | 左圖：場景 2a（`AC_VO` + FQ-CoDel）；右圖：場景 2b（`AC_BE` + FIFO）<br>X 軸：UDP 封包延遲（ms，對數尺度）；Y 軸：CDF（`0–100%`，標示 P95 / P99 與 4 ms 垂直線） | 清楚對比 EDCA 佇列隔離與無 QoS 同佇列（貼近原論文前提）下，動態聚合的實際效用與 Bufferbloat 邊界。 |
| **Fig. 7** | **場景 3 雙 AP 漫遊換手瞬間恢復圖**<br>*(事件對齊折線圖，彙整多次換手)* | X 軸：相對換手時刻 $\Delta t \in [-3, +5]\text{ s}$（$t=0$ 標示換手虛線）<br>Y 軸：VoIP 延遲（ms）與 A-MPDU 大小<br>比較曲線：`ours` 換手「重置目標 AP」vs.「不重置」 | 量化換手瞬間的延遲尖峰高度與收斂恢復時間（Recovery Time），驗證狀態重置設計的價值。 |
| **Fig. 8** | **場景 4 鄰居同頻干擾強健性對比圖**<br>*(成對長條圖 / 降幅比較圖)* | X 軸：5 種演算法<br>對比「無鄰居（場景 1）」vs.「有鄰居（場景 4）」的自家 TCP 吞吐量跌幅（%）與 VoIP P95 延遲，並標註停留在 `minAmpdu (1600 B)` 的時間比例（%） | 檢驗面對外部 OBSS 干擾時，演算法是否會陷入無效降載，展現真實公寓環境下的強健性。 |

---

## 九、實作步驟藍圖（Roadmap）

1. **加入自研演算法與 Preset**：在 `lib/ampdu-controller.{h,cc}` 繼承 `AmpduController` 實作 `ours` 並註冊進 `CreateController()`，同時在 `sh/exp2.sh` 新增 preset **`test_ours`**（對齊 `--algo=ours`）。
2. **階段一 5 人平行執行（原論文實驗 B）**：全員不改動 `sweet-spot-paper.cc`，先實測 1 run 確認耗時，再依第七節分工表以統一 `USERS` / `SEEDS` 各自跑負責的 preset；彙整 `<test>_average.txt` 後撰寫 `plot_exp2.py` 產出 **Fig. 2** 與 **Table 1**。
3. **擴充 `lib/` 以支援多工、不受控 AP 與逐封包量測**：
   - 擴充 `FlowKpiMonitor` / `AssociationTracker` / `CentralAggregationManager` 支援單台 STA 多條 flow 與不受控 AP（確保不破壞 `legacy/verify.sh` 與 `sweet-spot-paper`）。
   - 新增 `lib/packet-latency-recorder.{h,cc}`，掛接 `PacketSink::RxWithSeqTsSize` 輸出逐封包延遲 CSV。
4. **實作階段二模擬器與 Pilot 檢查**：
   - 新建 `cc/wifi-realistic-scenarios.cc`（含輕量 Chunk TCP App 與場景 3 的 `SetAssocChangeCallback` 換手重置邏輯），以 `--scenario=1|2a|2b|3|4`、`--algo=...`、`--controlStas=0|1`、`--resetOnHandoff=0|1` 控制。
   - **執行 Pilot 檢查**：各場景先跑 `noagg` 與 `always`，確認 `always` 的 VoIP 0.25 s 平均延遲能超過 4 ms（具鑑別力）、場景 3 確實觸發 5 次以上換手、場景 4 鄰居 AP 未受控且未搶走自家 STA；同時記錄單 run 耗時回填本文。
5. **階段二 5 人平行執行與統一繪圖**：
   - 撰寫 `sh/exp_realistic.sh`（支援指定場景、`--pilot` 與 `JOBS` 平行），5 人依分工表各自跑完負責場景。
   - 撰寫 `plot_realistic.py` 讀取合併後的 `out/wifi-sweet-spot/realistic/`，一次產出 **Table 2** 與 **Fig. 3～Fig. 8**。
