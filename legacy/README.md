# Legacy files (not built)

- `cc/*.cc`: the original programs (ns-3.48 port).
  - `v199`: the main program of the paper, the reference of `cc/sweet-spot-paper.cc`.
  - `v199b`: v199 with other log messages.
  - `v199b11`-`v199b16`: v199b with other Method #2 factors (Fig. 9); in the
    new program, `--m2Increase` / `--m2Decrease`.
  - `v215`: adds Method #4 (`methodAdjustAmpdu=5`, Fig. 4-7) and dual-band
    STAs; not ported.
- `sh/*.sh`: the authors' scripts for the figures of the paper. They call v199
  and are kept for their parameters only; they do not run from this folder.
  See ../docs/PAPER_TESTS.md for how to run each of them with `sweet-spot-paper`.
- `verify.sh`: runs v199 (and v199b11) and `sweet-spot-paper` with the same
  parameters and RngRun and compares their outputs, in three scenarios: smoke
  (4 APs), fig2 (1 AP) and exp2 (16 APs, 1 VoIP + 1 TCP user). See its header
  for how to run it. Result: all output files identical for noagg, always, m1
  and m2 in the three scenarios, and for v199b11 in exp2.
