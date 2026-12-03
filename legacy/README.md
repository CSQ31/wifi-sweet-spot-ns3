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
  See the main README for the equivalent `sweet-spot-paper` options.
- `verify.sh`: runs v199 and `sweet-spot-paper` with the same parameters and
  RngRun and compares their outputs (see its header for how to run it).
  Result at commit time: all output files identical for noagg, always, m1 and
  m2 in both test scenarios.
