# 專題組員實驗執行與彙整指南（5 人分工版）

這份指南給 5 位組員照步驟執行，確保大家的**環境、版本、控制變因完全一致**，跑完的資料可以直接無痛合併畫圖。

> 如果你有使用 AI 輔助工具（Cursor、Claude Code、Antigravity 等），請先叫它閱讀 [`docs/AGENT_GUIDE.md`](AGENT_GUIDE.md)。

---

## 一、開跑前環境檢核表

本分工已將「**需要在同一張圖互相比較的實驗**」全部指派給**同一位組員**執行，因此**不強制全員使用 Docker，也允許部分組員使用 ns-3.48、部分使用 ns-3.49**（只要每個人自己負責的區塊都在同一台電腦、同一個 ns-3 版本與同一個 git commit 下跑完即可！）。

開跑前請確認以下 4 件事（若你自己是用 Docker 容器，在下方 `./ns3` 或 `bash` 指令前加上 `docker compose exec ns3` 即可）：

1. **確認 ns-3 版本（3.48 或 3.49 皆可）**
   - 將本專題 repo 放在 `ns-3.4x/scratch/wifi-sweet-spot/`，並記下你的版本（3.48 或 3.49）以便最後回報。
   - 以下所有指令預設在 **ns-3 根目錄**（含 `./ns3` 的資料夾）下執行。
2. **鎖定同一個 Git Branch 與 Commit**
   - 切到 `exp-improve` 分支並拉取最新版本，全員核對 `git rev-parse --short HEAD` 的前 7 碼完全相同：
     ```bash
     cd scratch/wifi-sweet-spot
     git checkout exp-improve
     git pull
     git rev-parse --short HEAD
     cd ../..
     ```
3. **確認編譯模式為 `optimized`（Release）**
   - 若尚未 configure 或不是 optimized，先設定一次：
     ```bash
     ./ns3 configure --build-profile=optimized
     ```
   - 驗證方式（輸出應顯示 `CMAKE_BUILD_TYPE:STRING=release`）：
     ```bash
     grep CMAKE_BUILD_TYPE cmake-cache/CMakeCache.txt
     ```
4. **先編譯你負責階段所需的執行檔**
   ```bash
   # 成員 1、5（階段一）：
   ./ns3 build scratch/wifi-sweet-spot/cc/sweet-spot-paper.cc
   # 成員 2、3、4（階段二）：
   ./ns3 build scratch/wifi-sweet-spot/cc/wifi-realistic-scenarios.cc
   ```

---

## 二、5 人分工總覽（依「同圖同環境」原則切分）

| 組員 | 負責實驗區塊 | 對應圖表（組內 100% 同環境） | ns-3 版本要求 |
| --- | --- | --- | --- |
| **成員 1** | **階段一：原論文實驗 B（全部演算法）** | Fig. 2、Table 1 | 單一版本即可（建議 3.49） |
| **成員 2** | **階段二：場景 1 (`s1`) + 場景 4 (`s4`)** | Fig. 4、Fig. 5、Fig. 8（`s1` vs `s4` 跨場景對比） | 3.48 或 3.49 皆可 |
| **成員 3** | **階段二：場景 2a (`s2a`) + 場景 2b (`s2b`)** | Fig. 6（`s2a` vs `s2b` CDF 對比） | 3.48 或 3.49 皆可 |
| **成員 4** | **階段二：場景 3 (`s3`，120 s 漫遊)** | Fig. 7（換手瞬間恢復對比） | 3.48 或 3.49 皆可 |
| **成員 5** | **階段一實驗 A (`exp1.sh`) + 統整合併與繪圖** | Fig. 1、匯整產出 Table 1–2 與 Fig. 2–8 | 3.48 或 3.49 皆可（需裝 `matplotlib`、`numpy`） |

> *註：若成員 1 與成員 5 **確定是完全相同的 ns-3 版本**，也可選擇由兩人平分實驗 B（例如成員 1 跑 `test411 test412`、成員 5 跑 `test431 test521`）；若版本不同，則維持由成員 1 單獨跑完實驗 B。*

---

## 三、各組員執行指令

### 成員 1：階段一（原論文實驗 B — 全部演算法）

> `test521` 的預設參數與其他 test 不同，請務必顯式帶入統一的 `USERS` 與 `SEEDS`。若重跑同一個 test，請先刪除 `out/wifi-sweet-spot/exp2/<test>_*`。

- **快速精簡版（推薦先跑，每演算法 15 runs，4 演算法共 60 runs）**：
  ```bash
  USERS="4 8 12 16 20" SEEDS="1 2 3" JOBS=4 \
    bash scratch/wifi-sweet-spot/sh/exp2.sh test411 test412 test431 test521
  ```
- **完整版（若時間充裕，每演算法 50 runs，4 演算法共 200 runs）**：
  ```bash
  USERS="2 4 6 8 10 12 14 16 18 20" SEEDS="1 2 3 4 5" JOBS=4 \
    bash scratch/wifi-sweet-spot/sh/exp2.sh test411 test412 test431 test521
  ```
- **完成檢查**（每個檔案行數應為精簡版 **15 行** 或完整版 **50 行**）：
  ```bash
  wc -l out/wifi-sweet-spot/exp2/test*_average.txt
  ```

### 成員 2、3、4：階段二（生活化四場景）

目前先跑原本 4 種演算法（`noagg`、`always`、`m1`、`m2`）；等自研演算法 `ours` 加入後，只需補跑 `ALGOS="ours"` 即可（一 run 一檔，不會覆蓋既有檔案）。

- **步驟 1（選用）：先跑 1 次快速 Pilot 確認環境正常（~10 秒）**：
  ```bash
  PILOT=1 SEEDS="1" SIM_TIME=20 JOBS=2 bash scratch/wifi-sweet-spot/sh/exp_realistic.sh <你的場景>
  ```
- **步驟 2：跑正式批次（5 seeds，預設完整模擬時間）**：

| 組員 | 執行指令（於 ns-3 根目錄執行） | 預期 `_summary.json` 數量（4 演算法） |
| --- | --- | --- |
| **成員 2** (`s1` + `s4`) | `ALGOS="noagg always m1 m2" SEEDS="1 2 3 4 5" JOBS=4 bash scratch/wifi-sweet-spot/sh/exp_realistic.sh s1 s4` | `s1` **30 個** + `s4` **20 個** = **50 個** |
| **成員 3** (`s2a` + `s2b`) | `ALGOS="noagg always m1 m2" SEEDS="1 2 3 4 5" JOBS=4 bash scratch/wifi-sweet-spot/sh/exp_realistic.sh s2a s2b` | `s2a` **20 個** + `s2b` **20 個** = **40 個** |
| **成員 4** (`s3`, 120 s) | `ALGOS="noagg always m1 m2" SEEDS="1 2 3 4 5" JOBS=4 bash scratch/wifi-sweet-spot/sh/exp_realistic.sh s3` | `s3` **20 個**（`ours` 加入後多 10 個） |

- **完成檢查**：
  ```bash
  # 確認 JSON 數量
  ls out/wifi-sweet-spot/realistic/<你的場景>/*_summary.json | wc -l
  # 成員 4 額外檢查：每個 run 的 handoff_count 應 >= 5
  grep '"handoff_count"' out/wifi-sweet-spot/realistic/s3/*_summary.json
  ```

### 成員 5：實驗 A 驗證 + 統整畫圖
- 執行實驗 A（Fig. 2，若尚未有最新圖或補跑自研演算法）：
  ```bash
  bash scratch/wifi-sweet-spot/sh/exp1.sh
  ```
- 收集成員 1～4 的壓縮檔後，執行第五節的一鍵繪圖流程。

---

## 四、最後要繳交哪些檔案給成員 5 統整？

**不要把模擬輸出 `out/` commit 進 git！** 請將自己負責的輸出打包成壓縮檔上傳至群組／雲端：

| 組員 | 要繳交的檔案 / 資料夾 | 打包指令範例（於 ns-3 根目錄） |
| --- | --- | --- |
| **成員 1** | `out/wifi-sweet-spot/exp2/test*_average.txt` | `tar -czf member1_exp2.tar.gz -C out/wifi-sweet-spot exp2/test411_average.txt exp2/test412_average.txt exp2/test431_average.txt exp2/test521_average.txt` |
| **成員 2** | `out/wifi-sweet-spot/realistic/s1/` 與 `s4/`（排除 `logs/`） | `tar -czf member2_s1_s4.tar.gz -C out/wifi-sweet-spot --exclude='*/logs' realistic/s1 realistic/s4` |
| **成員 3** | `out/wifi-sweet-spot/realistic/s2a/` 與 `s2b/`（排除 `logs/`） | `tar -czf member3_s2.tar.gz -C out/wifi-sweet-spot --exclude='*/logs' realistic/s2a realistic/s2b` |
| **成員 4** | `out/wifi-sweet-spot/realistic/s3/`（排除 `logs/`） | `tar -czf member4_s3.tar.gz -C out/wifi-sweet-spot --exclude='*/logs' realistic/s3` |

並同時在群組回報 3 項紀錄：
1. git commit hash（`git rev-parse --short HEAD`）
2. 你使用的 **ns-3 版本**（3.48 或 3.49）
3. 電腦機型與大概跑了多久（回填實驗設計書耗時）

---

## 五、統整負責人：合併資料與一鍵產出全部圖表

統整負責人收到 5 位組員的壓縮檔後，全部解壓縮放回 `out/wifi-sweet-spot/`（資料夾結構會自動對齊，完全不衝突）：

```text
out/wifi-sweet-spot/
├── exp2/
│   ├── test411_average.txt
│   ├── test412_average.txt
│   ├── test431_average.txt
│   ├── test521_average.txt
│   └── test_ours_average.txt        # 自研演算法加入後
└── realistic/
    ├── s1/
    ├── s2a/
    ├── s2b/
    ├── s3/
    └── s4/
```

接著用已安裝 `matplotlib` 與 `numpy` 的 Python 環境執行兩支繪圖腳本（於 ns-3.49 根目錄），就會自動產出 `docs/experiment_design.md` 規劃的 **Table 1–2 與 Fig. 2–8** 到 `out/wifi-sweet-spot/figures/`：

```bash
python3 scratch/wifi-sweet-spot/plot_exp2.py
python3 scratch/wifi-sweet-spot/plot_realistic.py
```
