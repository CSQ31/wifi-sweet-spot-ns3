# AGENT_GUIDE.md — 給組員的 AI Coding Agent 閱讀的工作守則

如果你是組員使用的 AI Agent（Cursor、Claude Code、Antigravity、Copilot 等），在協助組員執行實驗、除錯或加入新演算法前，請**嚴格遵守**以下規則。

---

## 1. 專案與環境鐵律（違反會導致組員間結果無法合併）

1. **確認 ns-3 環境與編譯方式（同圖同環境原則）**：
   - 本專題允許組員各自使用 ns-3.48 或 3.49（統一 `optimized` / `release` build profile），因分工已按「**需要畫在同一張圖比較的所有實驗由同一人執行**」切分（見 `docs/TEAM_GUIDE.md`）：成員 1 獨跑實驗 B、成員 2 獨跑 `s1+s4`、成員 3 獨跑 `s2a+s2b`、成員 4 獨跑 `s3`、成員 5 負責實驗 A 與統整繪圖。
   - 切勿混用容器與本機的 `cmake-cache`。
2. **禁止擅自更動控制變因或場景參數**：
   - 本專題採 5 人跨機器平行執行。所有控制變因均已在 `docs/experiment_design.md` 第三節寫死（`TcpCubic`、`SegmentSize=1448`、`LogDistance γ=3.0`、`TxPower=16 dBm` [s3 為 `8 dBm`]、`m2Increase=1.618 / m2Decrease=0.618`、`s2b` 使用 `FifoQueueDisc`、`s3` 模擬 `120 s`）。
   - **不要**替組員「優化」或微調上述參數，除非全組明確決定更新並重新同步 commit。
3. **不要更動原論文實驗程式的物件建立順序**：
   - `cc/sweet-spot-paper.cc` 建立含亂數物件的順序與原作者 v199 完全一致，多建或少建任何物件都會改變 `RngRun` 軌跡。
4. **不要把 `out/` 模擬結果 commit 進 git，也不要擅自 `git push`**（除非組員明確要求）。
5. **不要在未經組員同意下啟動長時間批次**（例如未加縮減參數的完整 `exp2.sh`）。

---

## 2. 程式碼架構速覽

```text
scratch/wifi-sweet-spot/
├── CMakeLists.txt                   # 自動將 cc/*.cc 各編成獨立執行檔並連結 lib/*.cc
├── cc/
│   ├── sweet-spot-paper.cc          # 階段一：原論文實驗 A & B（維持原樣）
│   └── wifi-realistic-scenarios.cc  # 階段二：生活化四場景（s1, s2a, s2b, s3, s4）
├── lib/
│   ├── ampdu-controller.{h,cc}      # 純演算法介面（AmpduController + CreateController）
│   ├── ampdu-actuator.{h,cc}        # SetMaxAmpduSize(..., AcMask) + SetFailSafe 防呆
│   ├── association-tracker.{h,cc}   # AP/STA 關聯追蹤、支援多工流量旗標與不受控 AP
│   ├── central-aggregation-manager.{h,cc} # 0.25 s 控制迴路、SetControlStas、SetAcMask
│   ├── flow-kpi-monitor.{h,cc}      # FlowMonitor 0.25 s 區間平均 KPI（支援單 STA 多 flow）
│   ├── packet-latency-recorder.{h,cc} # 掛接 PacketSink::RxWithSeqTsSize 寫逐封包 CSV
│   └── result-writer.{h,cc}         # 階段一輸出（*_average.txt）
├── sh/
│   ├── exp1.sh                      # 實驗 A（Fig. 2）
│   ├── exp2.sh                      # 實驗 B（支援 USERS / SEEDS / JOBS）
│   └── exp_realistic.sh             # 階段二（支援場景分片、PILOT=1、ALGOS、SEEDS、JOBS）
├── plot_exp2.py                     # 產出 Table 1 & Fig. 2
├── plot_realistic.py                # 產出 Table 2 & Fig. 3-8
└── docs/
    ├── experiment_design.md         # 完整實驗規格書（Single Source of Truth）
    ├── TEAM_GUIDE.md                # 組員執行與繳交步驟
    └── AGENT_GUIDE.md               # 本文件
```

---

## 3. 協助組員跑實驗時的標準檢查清單

當組員叫你幫忙「跑我負責的實驗」時，請依序執行：

1. **環境健檢**：
   - 記錄 ns-3 版本（3.48 或 3.49）、確認 branch 為 `exp-improve`，輸出 `git rev-parse --short HEAD` 讓組員與其他人核對。
   - 確認 `grep CMAKE_BUILD_TYPE cmake-cache/CMakeCache.txt` 為 `release`（`optimized`）。
   - 確認對應執行檔已編譯完成（`./ns3 build ...`）。
2. **確認組員負責哪一塊**（參考 `docs/TEAM_GUIDE.md`）：
   - **成員 1（實驗 B 全部演算法）**：務必顯式帶入統一的 `USERS` 與 `SEEDS`（避免 `test521` 預設 75 runs 與其他 test 不一致）。若 `out/wifi-sweet-spot/exp2/<test>_average.txt` 已存在，須先提醒組員刪除舊檔再重跑，避免追加重複資料。
   - **成員 2（`s1 s4`）、成員 3（`s2a s2b`）、成員 4（`s3`）**：只跑該組員負責的場景組合，預設 `ALGOS="noagg always m1 m2"`、`SEEDS="1 2 3 4 5"`。
   - **成員 5（實驗 A 與統整繪圖）**：負責 `exp1.sh` 與收集成員 1～4 的壓縮檔執行 `plot_exp2.py`、`plot_realistic.py`。
3. **跑完後的自動驗證**：
   - **階段一**：檢查 `out/wifi-sweet-spot/exp2/<test>_average.txt` 行數是否等於 `len(USERS) * len(SEEDS)`，且無 NaN 或空值異常。
   - **階段二**：
     - 檢查 `out/wifi-sweet-spot/realistic/<sc>/*_summary.json` 檔案數是否完整（`s1` 應為 30 個，其餘 4 演算法為 20 個）。
     - 檢查 `logs/` 內有無 `FAILED` 或 `SIGABRT`。
     - 若為 `s3`，確認每個 JSON 的 `handoff_count >= 5`（120 s 預設）。
     - 若為 `s4`，確認 `noagg` 的自家 TCP 吞吐量遠低於 `always`（代表鄰居 AP 未被誤控）。
   - 可用 `python3 scratch/wifi-sweet-spot/plot_realistic.py` 測試單一場景是否能正常解析，確認沒壞檔後再幫組員打包。

---

## 4. 後續加入自研演算法（`ours`）的標準接線方式

當團隊準備實作自研演算法時，**不要複製貼上模擬程式**，只需改 3 個地方：

1. **`lib/ampdu-controller.h` & `.cc`**：
   - 新增類別繼承 `sweetspot::AmpduController`，實作 `GetName()`、`GetInitialSize()`、`Update(uint32_t current, const ControllerInput& input)` 與 `Reset()`（若為有狀態演算法如 Four-delay / Median trend，請在 `Reset()` 清空歷史視窗）。
   - 在 `CreateController()` 與 `GetControllerNames()` 註冊名稱（例如 `"ours"` 或最終命名）。
2. **`sh/exp2.sh`**：
   - 在 `preset()` 新增 `test_ours) ALGO="--algo=ours" ;;`。
3. **執行補跑**：
   - 階段一：成員 5 執行 `test_ours`。
   - 階段二：5 位組員各自對自己場景執行 `ALGOS="ours" SEEDS="1 2 3 4 5" JOBS=4 bash scratch/wifi-sweet-spot/sh/exp_realistic.sh <sc>`（`s1` 會自動加跑 `ctrlsta-0` 消融，`s3` 會自動加跑 `resetho-0` 消融），完全不會覆蓋已跑好的 `noagg/always/m1/m2` 結果。
