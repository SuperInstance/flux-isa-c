# Changelog

## 0.2.0

- New `flux_envelope_seal` and `flux_envelope_open`: an envelope that says which FLUX version a program is for. A sealed program for another version, or a damaged one, is refused.

## 0.1.1

- The decoder and VM reject malformed programs.
- New step limit, `vm.max_steps` (default 1,000,000). `flux_vm_execute` returns -6 when it is reached.
  `flux_vm_t` has a new field, so rebuild code that uses it.
- **ASSERT and CHECK fail on "not a number".** They used to pass, because nan != 0.
- PUSH on a full stack returns -7. It used to drop the value in silence.
- Jump targets must be between 0 and the program length.
- `make test` links the static library and now runs.
- Added `make sanitize`, a fuzzer (`test/fuzz.c`) and CI.
- Build outputs are no longer tracked.
