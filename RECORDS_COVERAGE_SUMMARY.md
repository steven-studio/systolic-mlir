# Records-only 涵蓋率摘要

日期：2026-12-02　分支：`feat/p4b-coordinates`（兩個 repo 皆是，未 push）

| Repo | Commit | 內容 |
|---|---|---|
| gemm-opt-mlir | `f7772ab` | P6：以迴圈計數器補齊順序、計數器作為 batch family、record 的兩種新讀法 |
| gemm-opt-mlir | `ae33be1` | element-wise 的 hand-off 改為預設關閉的開關 |
| systolic-mlir | `181e594` | P6：record 的第二種讀法（全 batch、tiling 上的依序 output batch） |
| systolic-mlir | `3e506d5` | element-wise 的 lowering 改為預設關閉的開關 |

證據分類沿用 CLAUDE.md：VERIFIED（直接檢視原始碼或 git）、MEASURED（實際執行結果）、DERIVED（推導）、UNKNOWN。

> **第 1–11 節是雙軌並存時的快照**（`feat/p4b-coordinates`，舊前端與由 record 降階兩條管線並存）。舊前端
> `MLIRSystolicLegacyFrontend` 之後在分支 `feat/cut-legacy-frontend` 刪除，刪除後的量測、失去的能力與待決事項在**第 12 節**。

## 1. 結論

`systolic-cc --records-only` 對 12 支 SystolicCC 測試程式的涵蓋率（分母是 legacy flow offload 的 107 個函式）：

| 模式 | legacy 內涵蓋 | 總 offload 數 |
|---|---|---|
| 預設 | **97 / 107（90.7%）** | 98 |
| 加 `--allow-scalar-elementwise-offload` | **98 / 107（91.6%）** | 99 |

- 預設未涵蓋的 10 個：9 個是執行期偏移參數（P3，決定不改 `systolic-cfront` 的動態 shape ABI），1 個是 element-wise 的 `sv_test2_box`（由開關控制）。
- 多出的 1 個 offload 是 legacy 不 offload 的 `affine_rank1/k_outer_j11`。
- 所有 offload 的呼叫都以 `--verify` 與 CPU 參考逐位元比對：預設模式 99 條驗證行、0 mismatch；12 支程式全部案例相等、全部 exit 0（MEASURED）。

## 2. 涵蓋率歷程

| 階段 | legacy 內涵蓋 | 新增的函式 |
|---|---|---|
| P4c（tiling） | 81 / 107（75.7%） | — |
| P5（單值座標、GEMM 內的 batch 迴圈、tile 8） | 94 / 107（87.9%） | `k1_const`、`k1_loop`、`k1_rect`、`k1_batched`、`sv_case087`、`sv_case127`、`sv_test3`、`m1_t4`、`m17_t8`、`ng_skew`、`ng_matvec4`、`bat_mid`、`tt_batch` |
| P6（本輪） | 98 / 107（91.6%） | `d8`、`sv_once_const`、`r1_adjacent`、`sv_test2_box` |
| P6 + 開關（預設） | 97 / 107（90.7%） | `sv_test2_box` 改由開關控制 |

## 3. 各程式涵蓋率（MEASURED，最終 commit）

| 程式 | Legacy | 預設 | 加開關 | 結果（預設） |
|---|---|---|---|---|
| program | 2 | 2 | 2 | 輸出與 host 編譯相同，exit 0 |
| affine_k1 | 4 | 4 | 4 | 5/5 相等，exit 0 |
| affine_mapping | 5 | 5 | 5 | 5/5 相等，exit 0 |
| affine_transpose_ab | 11 | 11 | 11 | 11/11 相等，exit 0 |
| affine_rank1 | 13 | 14 | 14 | 18/18 相等，exit 0 |
| downward | 9 | 9 | 9 | 10/10 相等，exit 0 |
| depth | 11 | 11 | 11 | 13/13 相等，exit 0 |
| dynoffset | 4 | 0 | 0 | 輸出與 host 編譯相同，exit 0 |
| negoffset | 5 | 0 | 0 | 輸出與 host 編譯相同，exit 0 |
| affine_skewed_views | 18 | 17 | 18 | 18/18 相等，exit 0 |
| affine_batched | 9 | 9 | 9 | 9/9 相等，exit 0 |
| affine_tiled_min | 16 | 16 | 16 | 21/21 相等，exit 0 |
| **合計** | **107** | **98** | **99** | |

「加開關」一欄：加入開關後只重跑了 `affine_skewed_views`（18/18 相等，`sv_test2_box` 96 次 invocation）。其餘 11 支不受開關影響：12 支程式的 129 個 nest record 中，只有 `sv_test2_box`（3 層 batch）與 `ng_ewise5`（5 層，超過上限，開或關都拒絕）是「只有 batch 層級」的 record（VERIFIED，掃描最終回歸的 record）。

## 4. 本輪四個案例

| 函式 | 根因 | 修法 | 結果 |
|---|---|---|---|
| `depth/d8` | 搜尋保留的 family 只有合併座標 `4*j0+j1`、`4*k0+k1`；nest 順序是 `r0,i0,j0,r1,k0,i1,j1,k1`，沒有 `j0`、`k0` 當層級就排不出字典序，四個候選都得不到順序 | 研究端：family 沒有順序時，補上「是該軸標籤的函數」的迴圈計數器，取能產生順序的最小集合（`completeFamilyForOrder`） | 8×8×8 GEMM，重複 4 次（與 legacy 相同） |
| `affine_skewed_views/sv_once_const` | 兩個迴圈各跑一次，只有一個 event，搜尋留下的 family 沒有任何座標；零層級的 domain 請求被 `adoptGuardedOrder` 拒絕 | 同一機制：補上內層迴圈的計數器當唯一座標（I，一個值） | 1×1×1 GEMM，1 次 |
| `affine_tiled_min/r1_adjacent` | record 是合格的 box（7×6×6、座標 SYMBOLIC_EXACT），唯一的拒絕是「兩個輸出可能共用 C 的 cell」；gate 把它讀成 scatter-add，而 scatter-add 只讀常數上下界、步長 1 的迴圈 | lowering：把 record 的最外層層級讀成 batch 層級（依序 output batch）；tile 迴圈與其 window 逐 tile 驗證後視為一個迴圈 | 1×6×6 GEMM × 7 個 i = 14 次（與 legacy、測試寫死的次數相同） |
| `affine_skewed_views/sv_test2_box` | CEGIS 兩個 grammar level 各 300 輪都沒有 proposal。這個 nest 在 box 上唯一的分解是全 batch（element-wise；`docs/AFFINE_GEMM_MAPPING.md` §19.6） | 研究端：搜尋沒有任何 family 時提出「所有會動的計數器都放 batch 軸」的 family（`counterBatchFamily`）；lowering：每次迭代一個 1×1×1 GEMM | **預設不 offload**；加開關後 96 次 invocation（legacy 的 general-affine 後備路徑是 87 次） |

`d8` 與 `sv_once_const` 只改了研究端，既有的 gate／lowering 直接接得住新 record。

## 5. `--allow-scalar-elementwise-offload` 開關

**管什麼**：record 的層級全是 batch 層級、I/J/K 三軸都沒有層級的 nest（element-wise 乘加）。lowering 它在正確性上沒有問題（迴圈留在原位，每次迭代一個乘加），但沒有任何 reduction 可以交給陣列，每次迭代都要一次 invocation，所以預設不做。

**預設（關）**：

- systolic-mlir：nest 保持原樣，remark 說明原因與選項名稱：
  `... every loop of the nest is a batch loop and each of its iterations is one multiply-accumulate (an element-wise nest: a GEMM of 1 x 1 x 1 per iteration), which is lowered only with scalar-elementwise=true`
- gemm-opt（`--target=systolic`）：hand-off 被拒絕，訊息指出 `--allow-scalar-elementwise-offload`。
- 研究端照常寫出 record（pointwise、VERIFIED_NOT_MAPPED）：nest 是什麼照實說，由 target 決定要不要做。

**開啟方式**：

| 層 | 寫法 |
|---|---|
| `systolic-cc` | `--records-only --allow-scalar-elementwise-offload`（沒有 `--records-only` 時是用法錯誤，exit 2） |
| `systolic-opt` pass | `--systolic-lower-from-records="nest-records=FILE scalar-elementwise=true"` |
| `gemm-opt` | `--target=systolic --allow-scalar-elementwise-offload`（其他 target 會被拒絕）；hand-off 的 `command:` 行會帶上 `scalar-elementwise=true` |
| C++ | `RecordDrivenOptions::allowScalarElementwise`、`BackendOptions::allowScalarElementwise` |

**不受開關影響**：`d8`、`sv_once_const`、`r1_adjacent` 以及先前所有涵蓋的函式。legacy pass 的 records 模式不設定這個選項。

batch 迴圈上限是 3，所以 `ng_ewise5`（5 層）即使開啟也不 lowering。

## 6. Soundness

- **Checker 沒有動**（VERIFIED，`git diff`）：
  - gemm-opt-mlir：`DomainChecker`、`GuardedOrbit`、`SymbolicCandidateChecker`、`CoverageSimulation`、`ComputationChecker`、`CandidateChecker`、`SymbolicDomain`、`FiniteDomain` diff 0 行。研究端只新增兩個 proposer 與搜尋流程的兩個掛點（預設關閉，由 nest record 開啟）。
  - systolic-mlir：`lib/Systolic/Exact`（含 `IntegerSearch.cpp`）diff 0 行。
- **新 record 由原本的 checker 證出**（MEASURED）：`d8`、`sv_once_const`、`sv_test2_box` 皆為座標 SYMBOLIC_EXACT、Theorem 13 VERIFIED at SYMBOLIC（logical tier SYMBOLIC）、domain exact 且 UNIT。
- **既有 record 不變**（MEASURED）：126 個函式的 record 中 123 個與上一輪逐欄相同，變動的正是上述三個。
- **第二種讀法只在第一種讀法拒絕之後嘗試**，gate 以 batched GEMM 的標準重新審 record（Theorem 13、ordered fold、無 scope、無其他寫入）。兩種讀法都不接受時，拒絕訊息同時列出兩個原因。
- **Tiling 從 nest 讀，不採信 record**：tile 迴圈必須緊包它的 window，window 的上下界只讀 tile 計數器，tile 計數器不被其他運算讀取；逐 tile 求值，每個 window 非空且從前一個結束處開始。重疊、缺口、空 window 都拒絕。
- **順序**：
  - 依序 output batch 保留的是 nest 最外層的迴圈，迭代順序不變；另外檢查 C 的 view 在每個 batch 迭代內一對一。
  - 全 batch 時迴圈留在原位。
- **順序的實測**（`test/SystolicCC/records_only_batches.c`，MEASURED）：
  - `ewise`（開關開啟）：offload 結果與原迴圈逐位元相同；迴圈反向執行時 315 個 cell 中有 9 個不同（正是有兩個貢獻的 9 個 cell）。
  - `tiled`：offload 結果與「i 遞增、逐 batch 從零加總」的 CPU 寫法逐位元相同；i 遞減時 12 個 cell 中有 2 個不同。
- **兩層檢查**：gemm-opt 的 contract 層（`SystolicBackend`）用 record 的 C view 逐點檢查「同一個最外層迭代內輸出不共用 cell」；systolic-mlir 的 lowering 再用 nest 本身的 index 運算檢查一次。
- **浮點政策不變**：records-only 的每個 offload 都需要 `reassoc`（tile 從零加總後加回 C）。

## 7. 測試結果（MEASURED）

| 項目 | 結果 | 所在 commit |
|---|---|---|
| systolic-mlir lit（`build-work/test`） | 242 / 242 | `3e506d5` |
| gemm-opt-mlir lit（5 個目錄） | 77 / 77 | `ae33be1` |
| gemm-opt Backend 單元測試 | 124 項檢查，0 失敗 | `ae33be1` |
| gemm-opt CTest | 43 / 43（synthesis 單獨跑 693 秒／上限 900；其餘 42 項 `-j 3`，`domain-programs` 2484 秒／上限 3600） | `f7772ab` |
| 12 支程式端到端（預設） | 全部相等、全部 exit 0、99 條驗證行、0 mismatch | `3e506d5` + `ae33be1` |
| `affine_skewed_views` 端到端（加開關） | 18/18 相等、18 條驗證行、0 mismatch | 同上 |

CTest 沒有在加開關之後重跑：`ae33be1` 相對 `f7772ab` 沒有動 `lib/GeneralizedGemm`、`include/GeneralizedGemm`、`research/`（VERIFIED，`git diff --stat` 為空），研究工具的二進位檔逐位元相同。

新增的測試：

- gemm-opt-mlir
  - `research/generalized-gemm/test/unit/SynthesisTest.cpp`：`testCompleteOrders`（56 項檢查）
  - `lib/Backend/BackendTest.cpp`：全 batch、依序 output batch、開關
  - `test/gemm-opt/batch_readings_records.test`（`Inputs/output_batches.mlir`、`Inputs/element_wise.mlir`）
- systolic-mlir
  - `test/Systolic/lower_from_records_batches.mlir`（`Inputs/lower_from_records_batches.json`）
  - `test/SystolicCC/records_only_batches.c`（`Inputs/records_only_batches.json`）

負面測試涵蓋：window 重疊、缺口、空 window；tile 迴圈未緊包 window；tile 計數器被 index 讀取；同一 batch 迭代內 C 被寫兩次；4 層 batch；record 多一條拒絕、不是 box、座標未驗證、view 與 nest 不符；開關關閉時的 element-wise；開關用在錯誤的模式。

## 8. 研究工具耗時（MEASURED，各跑一次、逐一執行，機器當時 load average 約 3）

| 函式 | 上一輪工具 | 本輪工具 |
|---|---|---|
| `d8` | 33.8 s | 47.8 s |
| `sv_test2_box` | 91.6 s | 95.2 s |
| `sv_once_const` | 2.2 s | 3.8 s |
| `r1_adjacent` | 43.4 s | 43.3 s |
| `m10_t4` | 32.6 s | 32.3 s |
| `sv_test1` | 14.9 s | 14.8 s |

只有三個 record 會改變的函式變慢；`systolic-cc` 對每個函式的上限是 300 秒。樣本數是 1，不足以做統計結論。

## 9. 已知限制與注意事項

- **剩下的 9 個需要 P3**（見第 10 節）。
- **Contract 層與 lowering 對 `C[i+j]` 這類 box 的機制不同**：gemm-opt 的 contract 層把它接受為依序 output batch（`affine_rank1` 接受 13 個，正好是 legacy 的 13 個，`k_outer_j11` 被拒）；systolic 的 lowering 對沒有 tiling 的 nest 仍先走既有的 scatter-add（實驗性路徑），invocation 次數與 legacy 不同。兩層在接受與否上一致，做法不同。
- **空 tile 會被保守拒絕**：tile 迴圈多跑一個空 window 的 nest 語意與沒有它相同，但不 lowering。
- **拒絕訊息有變動**：
  - gemm-opt 的 `the record is VERIFIED_NOT_MAPPED, and not only for ...` 多列了一種原因（`stride_records.test`、`tiled_records.test`、`unit_axis_records.test` 的期望值已更新）。
  - systolic 的 lowering 在有第二種讀法時，拒絕訊息後面會多接 `; and read as a batched GEMM: ...`。
  - batch 迴圈上限的文字由 `one or two` 改為 `one to three`。
- **沒有測試覆蓋的路徑**：步長 1 的 tile 迴圈、K 軸上的 tiling、`completeFamilyForOrder` 一次補三個計數器（`d8` 用到兩個）、全 batch nest 內含只跑一次的迴圈。是否有實際 nest 會走到是 UNKNOWN。
- **`--verify` 的逐位元比對只適用於整數值資料**：tile 從零加總不是 nest 自己的結合順序。`records_only_batches.c` 因此不用 `--verify`，自己做比對。
- **FPGA 流程沒有執行**：所有結果都來自軟體 runtime model（`--runtime=soft`）。
- **k_outer_j11** 是 records-only 有、legacy 沒有的 offload（scatter-add，需要 `reassoc`）。

## 10. 未涵蓋的函式

P3（執行期偏移參數，9 個）。record 的狀態都是
`NOT_VERIFIED: no candidate for the nest: the search is UNKNOWN (no sampled point has events for this group)`：

- `dynoffset`：`gemm_block`、`gemm_rowoff`、`gemm_stride`、`gemm_two`
- `negoffset`：`gemm_arows`、`gemm_back`、`gemm_mixed`、`gemm_rows`、`gemm_two`

預設另有 `affine_skewed_views/sv_test2_box`（element-wise，見第 5 節）。

## 11. 如何重現

（本節的指令是雙軌快照的：`--records-only`、`--no-admit-gather`、`--nest-report` 與「不帶 `--records-only` 的 legacy」只在
`feat/p4b-coordinates` 上有效。腰斬後的指令見 12.7。）

Legacy 的 107 個函式：對 12 支程式各跑一次不帶 `--records-only` 的 `systolic-cc --explain`，數 `is offloaded` 的 note。

端到端（每支程式一次；研究工具會為每個函式產生 record，單支程式約 2 到 16 分鐘）：

```sh
cd ~/work/systolic-mlir
p=affine_skewed_views
build-work/bin/systolic-cc --runtime=soft --clang ~/work/clang24-build/bin/clang \
  --build-dir $PWD/build-work --llvm-build ~/work/llvm-project/build \
  --fp-reassociation --verify --explain --records-only --no-admit-gather \
  --nest-report ~/work/gemm-opt-mlir/build-work/research/generalized-gemm/generalized-gemm-nest-report \
  test/SystolicCC/$p.c -o /tmp/$p > /tmp/$p.log 2>&1
grep -c 'is offloaded' /tmp/$p.log          # offload 的函式數
/tmp/$p > /tmp/$p.out 2> /tmp/$p.err        # [case] 行在 stdout，verified 行在 stderr
```

加上 `--allow-scalar-elementwise-offload` 即為開關開啟的結果。12 支程式：`program affine_k1 affine_mapping affine_transpose_ab affine_rank1 downward depth dynoffset negoffset affine_skewed_views affine_batched affine_tiled_min`。

Lit：

```sh
cd ~/work/systolic-mlir/build-work && ~/work/llvm-project/build/bin/llvm-lit test -j 7
cd ~/work/gemm-opt-mlir/build-work && ~/work/llvm-project/build/bin/llvm-lit test \
  research/polynomial-summation-mlir/p2a-lit research/polynomial-summation-mlir/lit \
  research/polynomial-termination/lit research/generalized-gemm/lit -j 7
```

CTest（gemm-opt-mlir）：`generalized-gemm-synthesis` 單獨跑（貼近 900 秒上限），其餘用 `ctest -j 3 -E '^generalized-gemm-synthesis$'`，期間不要有其他重負載。

## 12. 腰斬之後（分支 `feat/cut-legacy-frontend`，2026-12-02）

第 1–11 節是雙軌並存時的狀態（分支 `feat/p4b-coordinates`，其中第 11 節的指令只在那個分支上有效）。
本節記錄 Stage 2c：刪除舊前端 `MLIRSystolicLegacyFrontend`、`systolic-cc` 只剩由 record 降階這一條管線之後的量測。
本節所有執行結果都來自軟體 Runtime 模型或 RTL 共模擬，**沒有任何一項是 FPGA 實板**。gemm-opt-mlir 沒有改動
（`ae33be1`，工作樹乾淨，VERIFIED）。

### 12.1 管線

`systolic-cc`：C 前端 → `gemm-opt`（每個可轉譯的函式一次，寫出 `10-nest-records.json`）→
`gemm-opt --target=systolic`（交接結果 `15-handoff.txt`）→
`systolic-opt --systolic-lower-from-records="nest-records=… handoff=…"` → FPGA 降階 → LLVM → 連結。

- 兩層都只能拒絕：`gemm-opt` 的 systolic target 沒有接受的巢狀，降階不處理；被接受的巢狀仍要通過降階自己對 record 與巢狀的檢查
  （binding 的 SHA-256 與 index 寬度都要相符）。
- `--allow-scalar-elementwise-offload` 保留、預設關閉，同時傳給 `gemm-opt` 與 pass。
- `--records-only` 仍可寫，不改變任何行為（`--explain` 會說明）。舊前端的選項（`--no-generalized-gemm`、`--no-reduction-batches`、
  `--fp-distribute`、`--no-admit-gather`、`--nest-report` 及其正向寫法）會被點名拒絕，結束碼 2。
- 找不到 `gemm-opt`（`--gemm-opt`、`SYSTOLIC_GEMM_OPT`、建置時的 `-DSYSTOLIC_GEMM_OPT`、driver 旁、build 的 `bin/`、`PATH`）時，
  含有可交接函式的程式不會被編譯（結束碼 2），不會退回任何內建辨識。
- `handoff=` 在 pass 層是選項：直接執行 `systolic-opt` 而不給它時，只有降階自己的檢查。driver 一律會給。

### 12.2 十二支程式（與第 3 節同一個分母；MEASURED，從頭建置、不使用任何預先產生的 record）

| 程式 | 舊前端 offload | 腰斬後 offload | 舊前端有而未 offload | 程式的比對 | `--verify` | 編譯步驟 |
|---|---|---|---|---|---|---|
| program | 2 | 2 | — | 輸出與 clang 單獨編譯相同 | 3 行、0 mismatch | 17 |
| depth | 11 | 11 | — | 13/13 個案例相等 | 11 行、0 mismatch | 25 |
| downward | 9 | 9 | — | 10/10 個案例相等 | 9 行、0 mismatch | 22 |
| affine_batched | 9 | 9 | — | 9/9 個案例相等 | 9 行、0 mismatch | 21 |
| affine_k1 | 4 | 4 | — | 5/5 個案例相等 | 4 行、0 mismatch | 18 |
| affine_mapping | 5 | 5 | — | 5/5 個案例相等 | 5 行、0 mismatch | 17 |
| affine_rank1 | 13 | 13 | — | 18/18 個案例相等 | 13 行、0 mismatch | 30 |
| affine_skewed_views | 18 | 17 | `sv_test2_box` | 18/18 個案例相等 | 17 行、0 mismatch | 30 |
| affine_tiled_min | 16 | 16 | — | 21/21 個案例相等 | 16 行、0 mismatch | 33 |
| affine_transpose_ab | 11 | 11 | — | 11/11 個案例相等 | 11 行、0 mismatch | 23 |
| dynoffset | 4 | 0 | `gemm_block`、`gemm_rowoff`、`gemm_stride`、`gemm_two` | 輸出與 clang 單獨編譯相同 | 0 行、0 mismatch | 10 |
| negoffset | 5 | 0 | `gemm_arows`、`gemm_back`、`gemm_mixed`、`gemm_rows`、`gemm_two` | 輸出與 clang 單獨編譯相同 | 0 行、0 mismatch | 10 |
| **合計** | **107** | **97** | | 110/110 個案例相等 | 98 行、0 mismatch | |

- 與第 1 節的差別只有 `affine_rank1/k_outer_j11`：它不在舊前端的 107 個之內，雙軌時由降階以 scatter-add 多做；
  `gemm-opt` 的 systolic target 不接受這個合約（`two outputs of one iteration of level 0 of the contract share a cell of C`），
  而 driver 現在要求兩層都接受。同一個模組不給 `handoff=` 時 pass 降階 14 個巢狀（含它），給了是 13 個（MEASURED）。
- `affine_skewed_views` 加 `--allow-scalar-elementwise-offload`：offload 18 個、留在主機 0 個、18/18 個案例相等、18 行驗證、0 mismatch，即 **98 / 107**。
- 未涵蓋的 10 個與第 10 節相同：9 個執行期位移（P3）加上 element-wise 的 `sv_test2_box`。

### 12.3 全部 44 支 C 測試程式（MEASURED，於腰斬當下）

「97/107」只涵蓋上面十二支。舊前端另有許多測試程式是針對它自己的能力寫的，由 record 降階對這些能力的涵蓋率低得多：
舊前端 offload 279 個函式，現在 offload 162 個，其中 **160 個在那 279 個之內（57.3%）**，另 2 個只有由 record 才 offload。
量測方式：以雙軌快照（`feat/p4b-coordinates`）的舊 driver（預設模式）與新 driver
各跑一次腰斬前 `test/SystolicCC` 的 43 支程式加 `test/reproducibility/gemm_example.c`（另外三支不經 driver 或由 Python
產生器驅動：`async_refusal_stats.c`、`async_seal.c`、`general_affine.c`），數 `is offloaded` 的 note。新 driver 的這次量測
用的是本分支當時的開發建置；其中十二支已在從頭建置上重跑（12.2），結果相同。

| 程式 | 舊前端 offload | records 管線 offload | 測試的處置 | 不再 offload 的函式 |
|---|---|---|---|---|
| affine_assignment | 24 | 3 | 遷移 | `batched_assign`、`bcast_assign`、`big_assign`、`c_stride_assign`、`flat_assign`、`k1_assign` …等 21 個 |
| affine_assignment_signzero | 1 | 0 | 刪除 | `signzero_assign` |
| affine_batch_views | 10 | 7 | 遷移 | `bv_i_in_k`、`bv_j_in_k`、`bv_two` |
| **affine_batched** | 9 | 9 | 遷移 | — |
| affine_condition | 1 | 1 | 遷移 | — |
| affine_dimension_partition | 27 | 6 | 遷移 | `a_only`、`ab_extra`、`c_only`、`ca_assign`、`ca_extra`、`ca_extra_two` …等 21 個 |
| affine_domain_normalization | 6 | 0 | 刪除 | `dn_chain`、`dn_down`、`dn_shift_j`、`dn_shift_k`、`dn_skew_c`、`dn_step2` |
| affine_exact_domains | 11 | 0 | 刪除 | `ex_axa_same`、`ex_axa_views`、`ex_cond_flipped`、`ex_cond_minus`、`ex_degenerate`、`ex_det2` …等 11 個 |
| **affine_k1** | 4 | 4 | 遷移 | — |
| affine_last_write_wins | 9 | 0 | 刪除 | `k_inner`、`k_middle`、`k_outer`、`lower_bound`、`one_and_cut`、`stepped` …等 9 個 |
| **affine_mapping** | 5 | 5 | 遷移 | — |
| affine_p0 | 13 | 12 | 遷移 | `const_row` |
| affine_pre_reduction | 9 | 0 | 刪除 | `a_only`、`assign_t5`、`b_only`、`b_only_ik`、`neg_const`、`ob` …等 9 個 |
| **affine_rank1** | 13 | 13 | 遷移 | — |
| affine_reduction_batches | 18 | 2 | 遷移 | `a_only`、`assign_k1`、`assign_outer_batched`、`assign_t5`、`b_only`、`case1` …等 16 個 |
| affine_shared_factor | 7 | 7 | 遷移 | — |
| **affine_skewed_views** | 18 | 17 | 遷移 | `sv_test2_box` |
| **affine_tiled_min** | 16 | 16 | 遷移 | — |
| **affine_transpose_ab** | 11 | 11 | 遷移 | — |
| async | 2 | 2 | 遷移 | — |
| async_views | 5 | 4 | 遷移 | `batch_rev` |
| certified_offload | 7 | 6 | 遷移（更名 records_shapes.c） | `triangular` |
| common_fiber_offload | 0 | 0 | 刪除 | — |
| common_fiber_remainder | 0 | 0 | 刪除 | — |
| **depth** | 11 | 11 | 遷移 | — |
| **downward** | 9 | 9 | 遷移 | — |
| **dynoffset** | 4 | 0 | 改寫為 Refusal-only | `gemm_block`、`gemm_rowoff`、`gemm_stride`、`gemm_two` |
| fallback | 2 | 2 | 遷移 | — |
| faults | 1 | 1 | 遷移 | — |
| gemm_example | 1 | 1 | 遷移 | — |
| generalized_fallback | 1 | 2 | 遷移（更名 records_tables.c） | —；新增：`gemm_perm` |
| generalized_gather | 0 | 0 | 刪除 | — |
| generalized_k_scatter | 0 | 0 | 刪除 | — |
| generalized_non_affine_scatter | 0 | 1 | 遷移（更名 records_inverse.c） | —；新增：`scatter_perm` |
| host_only | 0 | 0 | 遷移 | — |
| masked_offload | 7 | 0 | 刪除 | `anti`、`k_equals_i`、`lower_strict`、`offsets`、`skew_dynamic`、`two_nests` …等 7 個 |
| **negoffset** | 5 | 0 | 改寫為 Refusal-only | `gemm_arows`、`gemm_back`、`gemm_mixed`、`gemm_rows`、`gemm_two` |
| **program** | 2 | 2 | 遷移 | — |
| records_only | 2 | 2 | 遷移 | — |
| records_only_batches | 2 | 1 | 遷移 | `ewise` |
| records_only_order | 1 | 1 | 遷移 | — |
| records_only_reversed | 2 | 2 | 遷移 | — |
| shim_names | 1 | 0 | 刪除 | `gemm_named` |
| site_identity | 2 | 2 | 遷移 | — |
| 合計（44 支） | 279 | 162 | | |

粗體是第 3 節的十二支。「測試的處置」欄的「刪除」表示該程式測的是已不存在的能力，測試檔已刪（程式仍在 `feat/p4b-coordinates`）。

舊前端 offload 而現在不 offload 的函式共 119 個（另有 2 個只有由 record 才 offload：`generalized_fallback.c`
（現名 `records_tables.c`）的 `gemm_perm`、`generalized_non_affine_scatter.c`（現名 `records_inverse.c`）的 `scatter_perm`）。
每一個都留在主機端執行。這 44 支程式在新管線上的自我比對（都以 `--fp-reassociation --verify` 編譯）：

- 42 支 exit 0。21 支會印 `[case]` 行，共 265 個案例：255 個是 `equal`；其餘 10 個是 `affine_pre_reduction` 的 9 個
  （`max_abs_err=0 … within_tol=yes, NOT OFFLOADED`）與 `affine_assignment_signzero` 的 1 個（`0 differ in value`）。
- `affine_assignment_signzero` exit 1：程式自己斷言該函式要被 offload（它測的是 offload 才有的 ±0 差異），數值沒有不同。測試已刪。
- `records_only_batches` 在 `--verify` 下 exit 4：`tiled` 的 12 個元素有 6 個與 CPU 參考逐位元不同。這是第 9 節已記錄的限制
  （非整數資料時 tile 從零加總不是 nest 自己的結合順序），該測試本來就不用 `--verify`、自己做比對；lit 上通過。
- `--verify` 共 165 行 `verified`，除上述一行外沒有 mismatch。

依「哪一層拒絕、理由是什麼」分類不再 offload 的函式（理由是 driver 的 note 原文的摘要）：

| 拒絕的層 | 量測到的理由 | 個數 | 程式（個數） |
|---|---|---|---|
| gemm-opt (hand-off) | record `NO_GEMM`: the nest has no multiply-accumulate site | 37 | affine_assignment(21)、affine_last_write_wins(9)、affine_reduction_batches(4)、affine_assignment_signzero(1)、affine_dimension_partition(1)、affine_pre_reduction(1) |
| lowering | lowering: an index of A, B or C is not read as an affine form of the loops | 20 | affine_dimension_partition(15)、affine_reduction_batches(4)、async_views(1) |
| gemm-opt (hand-off) | record `VERIFIED_NOT_MAPPED` (not only for views without a closed form) | 16 | masked_offload(5)、affine_dimension_partition(4)、affine_batch_views(2)、affine_exact_domains(1)、affine_p0(1)、affine_pre_reduction(1)、affine_reduction_batches(1)、certified_offload(1) |
| gemm-opt (hand-off) | record `NOT_VERIFIED`: no candidate, no sampled point has events for this group | 10 | negoffset(5)、dynoffset(4)、shim_names(1) |
| lowering | lowering: the record does not prove that no two logical outputs share a cell of C | 10 | affine_pre_reduction(5)、affine_reduction_batches(5) |
| lowering | lowering: a loop has no constant bounds, a step other than 1, or results | 9 | affine_domain_normalization(5)、affine_exact_domains(3)、masked_offload(1) |
| gemm-opt (hand-off) | record `NOT_VERIFIED`: the ordered fold is verified at POINT only | 5 | affine_exact_domains(5) |
| gemm-opt (hand-off) | element-wise nest: handed off only with --allow-scalar-elementwise-offload | 3 | affine_batch_views(1)、affine_skewed_views(1)、records_only_batches(1) |
| gemm-opt (hand-off) | contract: a batch level is not outermost and two of its iterations write one cell | 2 | affine_reduction_batches(2) |
| gemm-opt (hand-off) | contract: the windows of a level overlap | 2 | affine_exact_domains(2) |
| lowering | lowering: a view has the element stride 0 along K | 2 | affine_pre_reduction(2) |
| gemm-opt (hand-off) | contract: Theorem 13 VERIFIED at SYMBOLIC, logical tier PROPOSED | 1 | affine_domain_normalization(1) |
| gemm-opt (hand-off) | record `NOT_VERIFIED`: other | 1 | masked_offload(1) |
| lowering | lowering: two cells of C share an address | 1 | affine_dimension_partition(1) |
| 合計 | | 119 | |

對應到能力：

- **賦值巢狀 `C = A * B`**（`affine_assignment`、`affine_last_write_wins` 等，37 個）：record 是 `NO_GEMM`，
  gemm-opt 只把 multiply-accumulate 認作 GEMM。
- **維度分割、reduction batch、pre-reduction 的程式**（`affine_dimension_partition`、`affine_reduction_batches`、
  `affine_pre_reduction`）：降階無法把索引讀成迴圈的仿射式、record 不能證明兩個邏輯輸出是不同的 cell，或合約的 batch 層不在最外層。
- **迭代域不是常數 box 的程式**（`affine_exact_domains`、`masked_offload`、`affine_domain_normalization`）：`NOT_VERIFIED`、
  `VERIFIED_NOT_MAPPED`、window 重疊，或迴圈邊界不是常數、步長不是 1。
- **執行期位移**（P3，10 個：`dynoffset` 4、`negoffset` 5、`shim_names` 1）：`NOT_VERIFIED`，沒有取樣點。
- **element-wise**（3 個）：開關預設關閉。
- 另外，舊 fallback 的實驗性路徑（gather `A[dp[i]][k]`、scatter-add、輸出位址讀 K）原本靠本 repo 自己的研究工具加
  `--admit-gather` 產生 record；`gemm-opt` 沒有這個 admission，driver 也不再給前端 `--gather-subscripts`，這些函式不再被轉譯
  （留在 C）。pass 層的測試（`nest_records_gather.mlir`、`nest_records_scatter.mlir`）仍以研究工具的 record 測這些路徑。

### 12.4 驗證（MEASURED）

驗證分兩批匯出的樹，都是從頭建置（`git checkout-index` 匯出 index → 新目錄 → cmake → ninja），LLVM 用 gemm-opt-mlir 的 shim、
clang 24、`-DSYSTOLIC_GEMM_OPT` 指向 gemm-opt-mlir `ae33be1` 的 `gemm-opt`：

- **T1**（tree `67d3310b`）：程式碼已定案。長時間的執行（端到端、共模擬）在這棵樹的建置上跑。
- **T2**（tree `27ef7de5`，即提交的內容扣掉本節）：相對 T1 只多了重新產生的預存 record（見下）、record 產生器、註解與文件；
  **沒有任何被編譯的原始檔不同**（VERIFIED，`git diff --stat 67d3310b 27ef7de5`：47 個檔案，即 43 個預存 record、`gemm_opt_records.py`、`regen_records.sh` 與 `test/SystolicCC/Inputs/README.md` 的說明、`lower_from_records_handoff.mlir` 的一段註解）。短的檢查在 T2 上重跑。

| 項目 | 結果 | 樹 |
|---|---|---|
| 從頭建置 | cmake 0、ninja 0，91 個步驟；本專案原始碼的警告 39 個，都不在本次新增或改動的程式行上（36 個是既有 pass 與 Runtime 的 `-Wdeprecated-declarations`，另 3 個在 cfront、`ExactRationalTest.cpp`、`runtime_async_test.cpp`） | T1、T2 |
| lit 全套（`llvm-lit test`） | **144 / 144**（Systolic 85、SystolicCC 36、CFront 19、Exact 3、reproducibility 1） | T1、T2 |
| `check_layering.py`（三組規則，`--require-deps` 要求編譯器的相依清單） | exit 0，0 違規 | T1、T2 |
| `check-dpti-coalesce`（Runtime 傳輸層，mock libftdi） | PASS，0 failure | T1、T2 |
| `check-e2e-config`（主機端設定檢查） | 109 passed、0 failed、3 skipped；給它共模擬之後 **120 passed、0 failed、0 skipped** | T1、T2；有共模擬的那次用 T1 的建置與共模擬 |
| driver 結束碼 | 舊前端選項 2、找不到 gemm-opt 2、`--records-only` 0 | T1、T2 |
| `systolic-opt` | 13 個自己的 pass、0 個舊 pass、`nm` 中 0 個舊前端或 Simplex 符號 | T1、T2 |
| 十二支程式端到端（12.2；真實的 gemm-opt 分析、`--verify`） | 97 個函式 offload、110/110 個案例相等、98 行驗證、0 mismatch、全部 exit 0 | T1 |
| 同上，另一次獨立執行（前一版匯出） | 相同的 97 個；兩次寫出的 record 十二支全部逐位元相同 | — |
| `affine_skewed_views` 加開關 | offload 18、18/18 相等、18 行驗證、0 mismatch | T1 |
| RTL 共模擬回歸，經過 driver 的四節（negoffset、kmax、views、header） | 13 PASS、0 FAIL、1 SKIP | T1，共模擬由 T1 的 RTL 以 Verilator 5.032 建出 |
| RTL 共模擬回歸，全部七節 | 30 passed、0 failed、1 skipped | 前一版匯出（與 T1 只差註解、文件、測試與 research 腳本） |
| research CTest：五個端到端（affine、memref、scf.for、scf.while、carried） | **5 / 5 通過**（各 431 到 960 秒，`-j 2`） | research build 由 T2 的內容設定，`GG_SYSTOLIC_OPT` 指向 T1 的 `systolic-opt` |
| research CTest：`nest-gate-records`（預存 record 與研究工具今天的輸出逐位元比對） | **通過**（965 秒；19 個檔案逐位元相同） | T2 的內容 |
| mutation 抽樣（`nest_gate_mutation.py --only` 9 個） | BASELINE PASSED、9/9 KILLED（另列 7 個 EQUIVALENT） | 工作樹（抽樣當時） |
| gemm-opt 的 Backend 單元測試（`gemm-opt-backend-test`） | `passed: 0 failures` | gemm-opt-mlir `ae33be1` |
| `lib/Systolic/Exact`、`include/Systolic/Exact` | 相對 `feat/p4b-coordinates` 0 行差異 | VERIFIED，`git diff` |

共模擬的 SKIP 是「不含 completion record 的舊 RTL」那一項，需要另外建一份舊版 RTL 的共模擬（`--prerecord-cosim-dir`）。

**預存 record 的位置欄位。** 遷移測試時改了測試檔的 RUN 行與註解，行號位移，但當時沒有重新產生預存的 record：record 的
`line`／`location`（巢狀在原始檔的位置）因此落在舊行號上。降階以 binding 的雜湊綁定巢狀、不讀位置，所以 lit 一直是綠的；
但 research 的 `nest-gate-records` 是逐位元比對，會因此失敗。處理方式是用工具本身重新產生，不手改：

- `test/Systolic/Inputs/nest_records*.json`（研究工具，19 個）：`nest_gate_records.py --write`。13 個檔案改變，逐欄比對後
  **全部只有位置欄位不同**；6 個不變。其中 `nest_records_driven_refusals.json` 在腰斬前的快照上就已經落後
  （MEASURED：快照上它記的行號是註解行）。
- 管線測試的 8 個 record（`gemm_opt_records.py`）：原本的產生器把暫存檔名寫進 `location`，重跑不會得到相同的位元組。
  產生器已改成以測試檔自己的相對路徑與行號交給 `gemm-opt`；重新產生後 8 個檔案都只有位置欄位不同。
- driver 測試的 35 個 record（`gemm-opt`，經 `systolic-cc`）：全部以真實的 driver 與 `gemm-opt` 重新產生（十二支大的直接取 12.2 那次
  端到端寫出的 record，其餘 23 個用 `regen_records.sh`）。15 個與預存檔逐位元相同，20 個只有位置欄位不同、已換成新的；
  沒有任何其他欄位不同。原本有 3 個檔案的位置還記著改名前的檔名，現在每個檔案記的都是自己的測試檔。
- `test/Systolic/Inputs/nest_records.handoff`：以重新產生的 record 重跑 `gemm-opt --target=systolic`，與預存檔逐位元相同。
- `lower_from_records_levels.json`、`lower_from_records_batched.json`（`gemm-opt`，較早的階段產生）：位置在快照上就已落後 9 行
  （以 `gemm-opt … --timeout-ms=1 --rlimit=1` 取得今天的位置逐一比對；另外五個 `lower_from_records_*.json` 完全一致）。
  以同一個產生器重新產生（後者要 `--candidates 1`），兩個都只有位置欄位不同，已換成新的。

**research 腳本。** 五個端到端腳本原本經過舊 pass 的 records mode，現在改呼叫 `--systolic-lower-from-records`；各自兩個屬於舊
辨識器的變體（`records`、`off`）移除。C 前端只產生 `affine.for`（44 支程式的前端輸出 1,155 個迴圈全是，MEASURED），
所以 scf.for、scf.while 與 carried 下標的降階只有這些腳本實際執行並比對數值。直接執行（前一版匯出的建置）的結果：
`nest_e2e` 108 次函式執行、`nest_driven_e2e` 108、`nest_scf_e2e` 156、`nest_while_e2e` 300、`nest_carried_e2e` 224，全部 0 failures。
快照上的對照只跑了 `nest_driven_e2e`（原腳本 + 舊 pass）：5 個變體、180 次、0 failures。`board_records_e2e.py` 只改了說明文字，
需要實板，沒有執行。`nest_affine_compare.py`（拿 record 與舊辨識器的報告逐欄比對）刪除。

### 12.5 程式碼規模（VERIFIED，`git`）

`git diff --stat feat/p4b-coordinates..feat/cut-legacy-frontend` 的最後一行（本節寫入之前）：

> **768 files changed, 4034 insertions(+), 378096 deletions(-)**

其中 `lib`、`include`、`tools`（產品程式碼）：**88 files changed, 623 insertions(+), 33396 deletions(-)**。
刪除 476 個檔案、新增 142 個、修改 147 個、改名 3 個。刪除的行數有 75% 是舊辨識器測試台 `test/gemm_recognition` 的資料。

| 區域 | 檔案數 | 新增行 | 刪除行 | 內容 |
|---|---|---|---|---|
| `test/gemm_recognition` | 265 | 0 | 284,910 | 舊辨識器的測試台（showcase、failures、regression 與資料） |
| `test/Systolic` | 275 | 1,584 | 24,268 | 舊前端的 lit 測試與輸入；分層檢查與新測試 |
| `test/unit` | 9 | 3 | 22,431 | rank partition 與 tensor space 的單元測試 |
| `lib/Systolic/Transforms` | 23 | 225 | 17,504 | 舊前端的 14 個原始檔；新增 `FrontendHandoff.cpp` |
| `include/Systolic` | 57 | 137 | 15,535 | 舊前端的 47 個標頭；新增 `FrontendHandoff.h` |
| `test/SystolicCC`、`test/reproducibility` | 94 | 1,742 | 12,749 | driver 測試改讀 gemm-opt 的 record（JSON 每個函式一行） |
| `research` | 11 | 121 | 483 | 端到端與 mutation 腳本改指後端 pass |
| `tools` | 8 | 261 | 357 | `systolic-cc` 改為單一管線、`systolic-opt` 的註冊、刪除 `systolic-backend-link` |
| `test` 其他（CFront、Exact、e2e、建置檔） | 17 | 183 | 181 |  |
| 文件（`docs`、`*.md`） | 9 | 98 | 41 | 本節尚未計入 |
| `scripts` | 3 | 51 | 8 |  |
| **合計**（不偵測改名） | 771 | 4,405 | 378,467 | |

架構對照（腰斬前 = `593991da`，即 `feat/p4b-coordinates`；兩邊的建置都是 Release、同一個編譯器與 LLVM shim）：

| 項目 | 腰斬前 | 腰斬後 | 證據 |
|---|---|---|---|
| 函式庫 | `MLIRSystolicTransforms` + `MLIRSystolicLegacyFrontend` | `MLIRSystolicTransforms` | VERIFIED |
| `lib/Systolic/Transforms` 的 `.cpp` | 39 個、29,795 行 | 26 個、12,561 行 | VERIFIED |
| `include/Systolic` 的標頭（不含 `Exact/`） | 68 個、18,241 行 | 22 個、2,843 行 | VERIFIED |
| `systolic-opt` 自己的 pass | 16 | 13（少了 `--affine-matmul-to-systolic`、`--test-affine-matmul-discovery`、`--test-integer-lattice`） | MEASURED，`--help` |
| `systolic-opt` 的大小 | 30,227,456 bytes | 28,089,776 bytes | MEASURED |
| `systolic-opt` 內的 `Simplex` 符號 | 115 | 0 | MEASURED，`nm -C` |
| `systolic-opt` 內舊前端的符號（`LogicalMatmul`、`RankPartition`、`AffineMatmul`） | 195 | 0 | MEASURED，`nm -C` |
| 工具（`tools/systolic-*`） | 7 | 6（少了 `systolic-backend-link`） | VERIFIED |
| 完整建置的 ninja 步驟 | 112 | 91 | MEASURED |
| `systolic-cc.c` | 2,150 行 | 2,090 行 | VERIFIED |
| lit 測試 | 242（Systolic 161、SystolicCC 46、CFront 19、gemm_recognition 12、Exact 3、reproducibility 1） | 144（Systolic 85、SystolicCC 36、CFront 19、Exact 3、reproducibility 1） | MEASURED |
| 追蹤的檔案 | 5,508 | 5,174 | VERIFIED |
| driver 的管線 | 前端 → `--affine-matmul-to-systolic`（本 repo 自己的辨識與分割）；找得到研究工具時，剩下的巢狀再由 record 降階（fallback）；加 `--records-only` 才只由 record → FPGA 降階 | 前端 → `gemm-opt` 的 record → `gemm-opt --target=systolic` 的交接 → `--systolic-lower-from-records` → FPGA 降階 | VERIFIED（兩版 `systolic-cc.c` 的檔頭） |

lit 測試的去向：`test/Systolic` 刪 78、新增 2（`backend_passes.mlir`、`lower_from_records_handoff.mlir`）、改名 1；
`test/SystolicCC` 刪 12、改寫更名 3（`records_tables.c`、`records_inverse.c`、`records_shapes.c`）、新增 2（`pipeline.c`、`driver_options.c`）；
`test/gemm_recognition` 的 12 個隨目錄刪除。留下的測試中，原本經過舊 pass 或舊 driver 選項的，都改走後端 pass 與新的 driver。

### 12.6 未驗證與待決事項

- **FPGA 實板沒有執行。** 12.2–12.4 的結果來自軟體 Runtime 模型與 RTL 共模擬。`REPRODUCE.md` 第 18 節的實板紀錄是以舊入口量得的，
  新入口尚未上板（腳本已改用新入口，見該節註記）。
- **失去的能力**（12.3）：賦值巢狀、維度分割／reduction batch／pre-reduction、非 box 迭代域、執行期位移、driver 上的
  gather／scatter-add。這些函式現在留在主機端，結果正確，但不再 offload。要找回來，得在 gemm-opt-mlir 的 record 與合約層做，
  不在本 repo。
- **精確求解器沒有使用者。** `lib/Systolic/Exact` 依約定未改動。它的 provenance 仍把 production 的求解器記為 LLVM upstream
  （`include/Systolic/Exact/Provenance.h:16`、`:51–52`，`lib/Systolic/Exact/Provenance.cpp:168–169`），但舊前端移除後
  `systolic-opt` 已不連結任何 Simplex（MEASURED，`nm`）。`SystolicExact` 只被 `test/unit` 的三個測試連結
  （VERIFIED，`test/unit/CMakeLists.txt:9,14,19`）。這個宣告要不要改、求解器要不要留，需要決定。
- **執行期位移與 gather 的 shim 路徑目前走不到。** `systolic-cc` 產生 shim 的程式碼仍有執行期位移的列檢查與 gather 的範圍檢查
  （`tools/systolic-cc/systolic-cc.c:684–691`、`:943`、`:1078–1084`）。量到的 10 個執行期位移函式 record 都是 `NOT_VERIFIED`、不會 offload，
  driver 也不再給前端 `--gather-subscripts`，所以這些路徑在量到的程式裡沒有被執行；`shim_names.c`（測這條路徑上的命名）已刪除。
- **研究副本仍在，且與 gemm-opt-mlir 的版本不同。** `lib/GeneralizedGemm`、`include/GeneralizedGemm` 沒有動；
  `lib/GeneralizedGemm` 的 47 個檔案有 21 個與 gemm-opt-mlir 的不同（MEASURED，`diff -rq`）。pass 層測試讀的 `nest_records*.json`
  由本 repo 的研究工具產生，driver 測試讀的 record 由 `gemm-opt` 產生。
- **mutation 測試沒有完整重跑。** `nest_gate_mutation.py` 原有 167 個 mutant，在快照 `593991da` 上已有 37 個的樣式不是恰好出現一次
  （MEASURED），腳本在腰斬前就已落後。這次的處理：19 個跟著程式碼改指到 `NestRecordChecks.cpp`／`RecordDrivenLowering.cpp`
  （它們正是因為程式碼早已搬家而失效的）；24 個隨舊前端的程式碼移除（record 與舊辨識器的比對 19、舊 pass 的入口 2、
  舊 records mode 3）；5 個是降階已有 mutant 的重複；8 個早已失效且檢查在後端的寫法已不同，移除後這 8 個檢查目前沒有 mutant。
  剩 130 個，其中 `NestRecordLowering.cpp` 的 10 個樣式仍然對不上（腰斬前就如此，未修）。只跑了 9 個的抽樣，沒有跑完整的 campaign。
- **沒有測試擋住「改了測試檔的行數卻沒重新產生 record」。** 這次的落後是事後比對才發現的（12.4）。研究工具的 record 有
  `nest-gate-records` 逐位元比對（research CTest，不在 lit 裡）；`gemm-opt` 的 record 沒有對應的檢查。
  `gemm-opt … --timeout-ms=1 --rlimit=1` 可以在一秒內取得位置來比對（`test/SystolicCC/Inputs/README.md`），要不要做成 lit 測試可以再決定。
- **`check_layering.py` 的 `project` 規則不掃文件與紀錄檔。** 掃的是 `lib`、`include`、`tools`、`runtime`、`research`、`scripts`、
  `eval`、`test` 與頂層的建置檔。`docs/`、`README.md`、`REPRODUCE.md`、本檔是設計與歷史紀錄，仍會提到舊前端（已加註）；
  `artifacts/` 與頂層的 `cosmic_test.systolic/`、`main.systolic/`（早先編譯留下、已被追蹤的 keep 目錄）記錄著當時的指令列，沒有動。
- **`build/`（原本的建置目錄）是腰斬前設定的。** `scripts/reproducibility/check_env.sh cosim` 在它上面只剩一項不滿足：
  `SYSTOLIC_GEMM_OPT unknown`（MEASURED）。要用它，得以 `scripts/reproducibility/build.sh --gemm-opt PATH` 或
  `-DSYSTOLIC_GEMM_OPT=PATH` 重新設定並重建。`build.sh` 本身這次沒有執行。
- **標準 LLVM build 目錄無法從頭建置本專案。** 以 `-DLLVM_DIR=~/work/llvm-project/build/lib/cmake/llvm` 設定時，第一個 MLIR 標頭就失敗
  （`mlir/Dialect/LLVMIR/LLVMAggregateOps.h.inc: No such file or directory`，MEASURED）；驗證用的是 gemm-opt-mlir 的 LLVM shim
  （`build-work` 也是）。執行期工具（`llvm-lit`、`mlir-translate`、`llc`）仍取自該目錄。
- **`systolic-cc` 是 C 程式**（`tools/systolic-cc/systolic-cc.c`），不是 C++；本次沒有改變它的語言。整條管線沒有 Python
  （`check_layering.py --rules no-python`，205 個原始檔）。
- **gemm-opt 的分析佔編譯時間的大部分。** 不使用預存 record 時，十二支程式每支約 1 到 18 分鐘（多支同時跑、機器上另有長時間工作；
  樣本數少，不足以做統計結論）。lit 的 driver 測試因此讀預存的 record，只有 `pipeline.c` 實際跑分析。

### 12.7 如何重現

`BUILD`、`OUT`、`RB` 是絕對路徑的新目錄。

```sh
# 建置（-DSYSTOLIC_GEMM_OPT 指向 gemm-opt-mlir 建出的 gemm-opt）
cmake -G Ninja -S ~/work/systolic-mlir -B BUILD -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=/usr/bin/gcc -DCMAKE_CXX_COMPILER=/usr/bin/g++ \
  -DLLVM_DIR=$HOME/work/gemm-opt-mlir/build-llvm-shim/release/llvm \
  -DMLIR_DIR=$HOME/work/gemm-opt-mlir/build-llvm-shim/release/mlir \
  -DSYSTOLIC_CFRONT_CLANG=$HOME/work/clang24-build/bin/clang \
  -DSYSTOLIC_GEMM_OPT=$HOME/work/gemm-opt-mlir/build-work/bin/gemm-opt
ninja -C BUILD

# lit 全套、分層檢查（含編譯器的相依清單）、主機端的檢查
cd BUILD && ~/work/llvm-project/build/bin/llvm-lit test -j 6
python3 ~/work/systolic-mlir/test/Systolic/Inputs/check_layering.py \
  --source-root ~/work/systolic-mlir --build-root BUILD --require-deps
ninja -C BUILD check-dpti-coalesce check-e2e-config

# 端到端（不使用預存 record；每支程式由 gemm-opt 現場分析）
cd ~/work/systolic-mlir && p=affine_skewed_views
BUILD/bin/systolic-cc --runtime=soft --clang ~/work/clang24-build/bin/clang --build-dir BUILD \
  --llvm-build ~/work/llvm-project/build --fp-reassociation --verify --explain \
  test/SystolicCC/$p.c -o OUT/$p > OUT/$p.log 2>&1
grep -c 'is offloaded' OUT/$p.log           # offload 的函式數
OUT/$p > OUT/$p.out 2> OUT/$p.err           # [case] 行在 stdout，verified 行在 stderr

# research 的測試（研究工具自己建；systolic-opt 用上面建的）
cmake -G Ninja -S ~/work/systolic-mlir/research/generalized-gemm -B RB -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=/usr/bin/gcc -DCMAKE_CXX_COMPILER=/usr/bin/g++ \
  -DLLVM_DIR=$HOME/work/gemm-opt-mlir/build-llvm-shim/release/llvm \
  -DMLIR_DIR=$HOME/work/gemm-opt-mlir/build-llvm-shim/release/mlir \
  -DGG_SYSTOLIC_OPT=BUILD/bin/systolic-opt
ninja -C RB generalized-gemm-nest-report
cd RB && ctest -R 'nest-.*e2e' -j 2          # 五個端到端
cd RB && ctest -R nest-gate-records          # 預存 record 的逐位元比對：一次起 19 個分析，機器要空
```

加上 `--allow-scalar-elementwise-offload` 即為開關開啟的結果。預存的 record 重新產生：driver 測試用
`test/SystolicCC/Inputs/regen_records.sh`，管線測試用 `test/Systolic/Inputs/gemm_opt_records.py`，pass 層測試用
`research/generalized-gemm/test/fuzz/nest_gate_records.py --write`。舊前端的 107／279 個函式要在 `feat/p4b-coordinates` 上以
當時的 driver（不帶 `--records-only`）量。
