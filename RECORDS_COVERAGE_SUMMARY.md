# Records-only 涵蓋率摘要

日期：2026-12-02　分支：`feat/p4b-coordinates`（兩個 repo 皆是，未 push）

| Repo | Commit | 內容 |
|---|---|---|
| gemm-opt-mlir | `f7772ab` | P6：以迴圈計數器補齊順序、計數器作為 batch family、record 的兩種新讀法 |
| gemm-opt-mlir | `ae33be1` | element-wise 的 hand-off 改為預設關閉的開關 |
| systolic-mlir | `181e594` | P6：record 的第二種讀法（全 batch、tiling 上的依序 output batch） |
| systolic-mlir | `3e506d5` | element-wise 的 lowering 改為預設關閉的開關 |

證據分類沿用 CLAUDE.md：VERIFIED（直接檢視原始碼或 git）、MEASURED（實際執行結果）、DERIVED（推導）、UNKNOWN。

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
