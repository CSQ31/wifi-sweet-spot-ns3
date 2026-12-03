# 論文各個 test 的對照

`legacy/sh/` 裡是原作者的腳本，每個 test 一支，呼叫 v199（或 v199b11～b16）。
`sweet-spot-paper` 每次執行只跑一次模擬，所以重複執行的部分由 `sh/` 的兩支腳本負責：

| 腳本 | 實驗 | 內容 |
|---|---|---|
| `sh/exp1.sh` | 實驗 A（Fig. 2） | 1 個 AP，1 個 TCP 下載 + 1 個 VoIP 上傳使用者，180 秒，RngRun=2，跑 3 種設定後用 `plot_fig2.py` 畫圖 |
| `sh/exp2.sh <test>...` | 實驗 B（Fig. 4-9） | 16 個 AP（4 x 4），N 個 TCP 下載 + N 個 VoIP 上傳使用者，隨機移動、換手，60 秒；對每個 N 和 seed 各跑一次（RngRun = seed） |

以下指令都在容器裡、從 ns-3 根目錄執行（或在前面加 `docker compose exec ns3`）。

## 實驗 A：Fig. 2

```bash
bash scratch/wifi-sweet-spot/sh/exp1.sh                                # seed 2，畫 Fig. 2
SEEDS="$(seq 1 30)" JOBS=8 bash scratch/wifi-sweet-spot/sh/exp1.sh    # 多個 seed 取平均
```

| 原始腳本 | 圖 | `sh/exp1.sh` 裡的設定 |
|---|---|---|
| `test451-1user-seed1-10.sh` | Fig. 2(a)，不聚合 | `fig2a`：`--algo=noagg` |
| `test452-1user-seed1-10.sh`、`test452-1user-seed2.sh` | Fig. 2(b)，一直聚合 | `fig2b`：`--algo=always` |
| `test453-1user-seed1-10.sh` | Fig. 2(c)，動態演算法 | `fig2c`：`--algo=m1` |

- 原始腳本跑 seed 1～10，論文的圖用 seed 2；`sh/exp1.sh` 預設只跑 seed 2。
- 輸出寫在 ns-3 根目錄下的 `out/wifi-sweet-spot/exp1/`（每次執行前會清空），每次模擬的終端機輸出在其中的 `logs/`；
  圖畫在 `scratch/wifi-sweet-spot/fig2*.png`。
- 每個 seed 的使用者移動路線不同。`SEEDS` 有多個值時，`summarize_fig2.py` 會列出每個 seed
  前 120 秒的平均 TCP 吞吐量和平均 UDP 延遲，以及各設定跨 seed 的平均（95% 信賴區間）和論文的數值。
- `test453` 用的是 Method #2，但論文寫 Fig. 2(c) 是 Method #1，`sh/exp1.sh` 以論文為準。

## 實驗 B：Fig. 4-9

```bash
bash scratch/wifi-sweet-spot/sh/exp2.sh test431 test521        # 完整跑，要數小時
USERS=2 SEEDS=1 bash scratch/wifi-sweet-spot/sh/exp2.sh test431 # 只跑 N=2、seed 1
```

| `<test>` | 圖 | 演算法 | `sweet-spot-paper` 的參數 | N | seed | 次數 |
|---|---|---|---|---|---|---|
| `test411` | 4-7 | 不聚合 | `--algo=noagg` | 2..20，間隔 2 | 1..5 | 50 |
| `test412` | 4-7 | 一直聚合 | `--algo=always` | 2..20，間隔 2 | 1..5 | 50 |
| `test414` | 4-7 | Disable algorithm | 未移植 | | | |
| `test431` | 4-8 | Method #1 | `--algo=m1 --stepAdjustAmpdu=3000` | 2..20，間隔 2 | 1..5 | 50 |
| `test432` | 4-7 | Method #3 | 未移植 | | | |
| `test433` | - | Method #2（v199 的係數） | `--algo=m2`（x2 / x0.618） | 2..20，間隔 2 | 1..5 | 50 |
| `test434` | 4-7 | Method #4（v215） | 未移植 | | | |
| `test481` | 8 | Method #1 | `--algo=m1 --stepAdjustAmpdu=1000` | 2..20，間隔 2 | 1..8 | 80 |
| `test482` | 8 | Method #1 | `--algo=m1 --stepAdjustAmpdu=5000` | 2..20，間隔 2 | 1..8 | 80 |
| `test483` | 8 | Method #1 | `--algo=m1 --stepAdjustAmpdu=10000` | 2..20，間隔 2 | 1..8 | 80 |
| `test484` | 8 | Method #1 | `--algo=m1 --stepAdjustAmpdu=15000` | 2..20，間隔 2 | 1..8 | 80 |
| `test521` | 4-7、9 | Method #2（v199b11） | `--algo=m2 --m2Increase=1.618 --m2Decrease=0.618` | 4..20，間隔 4 | 1..15 | 75 |
| `test522` | 9 | Method #2（v199b12） | `--algo=m2 --m2Increase=2.618 --m2Decrease=0.618` | 4..20，間隔 4 | 1..15 | 75 |
| `test523` | 9 | Method #2（v199b13） | `--algo=m2 --m2Increase=1.618 --m2Decrease=0.381` | 4..20，間隔 4 | 1..15 | 75 |
| `test524` | 9 | Method #2（v199b14） | `--algo=m2 --m2Increase=2.618 --m2Decrease=0.381` | 4..20，間隔 4 | 1..15 | 75 |
| `test525` | 9 | Method #2（v199b15） | `--algo=m2 --m2Increase=1.618 --m2Decrease=0.236` | 4..20，間隔 4 | 1..15 | 75 |
| `test526` | 9 | Method #2（v199b16） | `--algo=m2 --m2Increase=2.618 --m2Decrease=0.236` | 4..20，間隔 4 | 1..15 | 75 |

- 論文 Fig. 4-7 的 Method #2 是 `test521`（係數 1.618 / 0.618），不是 `test433`。
- 環境變數：`USERS`（N 值）、`SEEDS`（RngRun 值）只跑其中一部分；`JOBS` 是同時跑幾個模擬（預設 4）。
- 輸出檔名和原始腳本相同，寫在 ns-3 根目錄下的 `out/wifi-sweet-spot/exp2/`：`<test>_average.txt`（每次模擬追加一行，畫圖時依 N 平均）、
  `<test>_TcpDownUsers-<N>_seed-<S>_*.txt`；每次模擬的終端機輸出在 `<test>_logs/`。
- `<test>_average.txt` 已經存在時腳本會直接停下，要先移走或刪掉舊的 `<test>_*`。
- 和原始腳本唯一的差別：不寫 mobility 軌跡（`--writeMobility=0`），因為檔案很大又沒有用到。
- 其他參數（兩個實驗共通）和原始腳本相同：`--rateModel=Ideal --channelWidth=20 --propagationLossModel=2
  --powerLevel=-3 --prioritiesEnabled=0 --RtsCtsThreshold=0 --arpAliveTimeout=1.0
  --timeMonitorKPIs=0.25 --latencyBudget=0.004`。

## 新舊程式的參數對照

v199 用三個參數組合出演算法，新程式改用 `--algo`：

| `--algo` | v199 的參數 |
|---|---|
| `noagg` | `--rateAPsWithAMPDUenabled=0.0` |
| `always` | `--rateAPsWithAMPDUenabled=1.0 --aggregationDynamicAlgorithm=0` |
| `m1` | `--rateAPsWithAMPDUenabled=1.0 --aggregationDynamicAlgorithm=1 --methodAdjustAmpdu=0` |
| `m2` | `--rateAPsWithAMPDUenabled=1.0 --aggregationDynamicAlgorithm=1 --methodAdjustAmpdu=3` |

v199b11～b16 只差 Method #2 寫死在程式裡的係數，新程式用 `--m2Increase`、`--m2Decrease` 指定。
同一個 RngRun 下，新程式和 v199 / v199b11 的輸出檔完全相同（`legacy/verify.sh` 驗證過，
包含 16 個 AP 的實驗 B 設定）。
