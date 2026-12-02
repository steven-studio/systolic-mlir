# The records the driver tests read

`NAME.json` is the file of records of `test/SystolicCC/NAME.c`: what `gemm-opt` (of
gemm-opt-mlir) verified of each loop nest of each function the C front end translates, in
the interchange format `generalized-gemm-nest/2`. It is what `systolic-cc` writes as
`PROGRAM.systolic/10-nest-records.json` when it runs `gemm-opt` itself; a test gives it back
with `--nest-records %S/Inputs/NAME.json`, so that a test run needs no solver.

What still runs at test time, on every compile: `gemm-opt --target=systolic` on those
records (the hand-off: each nest `accepted` or refused, `15-handoff.txt`), then the lowering
from the records and the hand-off, then the program. So a test needs the configured
`gemm-opt` (`REQUIRES: gemm-opt`, `-DSYSTOLIC_GEMM_OPT=...`), and a change of its systolic
target shows in these tests.

Two tests have no file here: `pipeline.c`, where `gemm-opt` makes the records of one small
GEMM during the test, and `driver_options.c`, which is about the driver without it.

`site_identity_macro.json` and `site_identity_single.json` are the records of
`site_identity.c` compiled with `-DMACRO_COLLISION` and with `-DMACRO_COLLISION
-DSINGLE_MACRO`. The records of `test/reproducibility/gemm_example.c` are in
`test/reproducibility/Inputs`.

A record binds to the text of its nest as the front end writes it, not to line numbers.
When a function of a test changes, or the front end's translation of it, the record no
longer binds, the nest is refused, and the test that expected an offload fails:
`regen_records.sh [NAME ...]` makes the records again, by compiling the program with
`systolic-cc` as the test does.

A record also says where its nest is in the source (`line`, `location`, as `NAME.c:L:C`).
Nothing reads that: the lowering finds the nest by its binding. But a line added to or taken
from a test above a nest leaves the stored position behind, and the file is then no longer
what `gemm-opt` writes of the test: make the records again after such an edit too, so that a
later `regen_records.sh` changes nothing. To see only whether a file is behind:
`gemm-opt PROGRAM.systolic/10-frontend.mlir --timeout-ms=1 --rlimit=1` verifies nothing and
writes every nest's position within a second (both limits are needed for that).
