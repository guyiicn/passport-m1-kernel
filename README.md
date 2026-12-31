# passport-m1-kernel — fb19 kernel sources for Passport-M1 (unofficial)

[简体中文](README.zh-CN.md)

Kernel **4.19.321+ (“fb19”)** for the new Passport-shaped M1 handset, with KernelSU kernel-side
support. This repository publishes the corresponding source for the kernel binary used by the
`r12-test-newm1` build (`boot_a` `5917c6c8…`). Any binary built from it is GPL-2.0; this source
tree is its corresponding source.

## Status

- **Reproducibility: not verified.** The fb19 build was performed by hand; the build script
  (`build-g0-gnu-fb19.sh`) is being reconstructed and must re-produce `Image.gz`
  `c86120c8…` from a fresh checkout before “reproducible” can be claimed.
- Base: Xiaomi/mediatek mt6877 `lineage-21` kernel (`e01b96d7…`) at 4.19.321, plus local changes
  (panel, Synaptics DSX touch, sensors, charger, panic/probe framebuffer hooks, watchdog compat,
  KernelSU).
- KernelSU kernel side is the **rsuntk/KernelSU** fork (`078583be…`, UAPI 6). The userspace manager
  comes from a different project — the official tiann/KernelSU CI build
  (`v3.3.1-64-g6e2a78db`, versionCode 32744) — precisely because the official release does not
  speak UAPI 6 yet. The pairing is intentional and was tested together; see the ROM repository
  (`prebuilt/FETCH.md`) for manager hashes and fetch instructions.

## Layout

- `source/` — kernel source snapshot (this file's repository branch contains it; the stock
  ramdisk and any prebuilt binary are **not** included).
- Build script for fb19: **TODO** (the original build was manual; see Status). The ROM repository's `build/` will reference it once written.
- `ARTIFACTS.md` — hashes of the tested build.

## Files intentionally not distributed

- `dtbo.img` is the **stock vendor binary**; only its SHA-256 is recorded. DTS sources are published
  here instead.
- The boot ramdisk, any device-specific NV/backup partition, and signing keys are not in this
  repository.

## License

GPL-2.0 — see [LICENSE](LICENSE). KernelSU kernel code keeps its own GPL-2.0 notices.
