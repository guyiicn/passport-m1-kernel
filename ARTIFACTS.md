# Tested build artifacts (fb19)

| File | SHA-256 |
|---|---|
| `out/.config` | `06216e3fb27d71705abd4877173e42a16fa8e0a31b9dbb83f40cefd2c777e6e3` |
| `Image.gz` | `c86120c87cfd68306198437e688e670f82df040cd1ac4c9ead862a6fc1a90197` |
| `boot_a` (r12-test-newm1) | `5917c6c8c8313d4dc36498ee9adee8d88aa7efc12b71b08ee56c5e82aeed5610` |

Toolchain: Android clang 12.0.5 (r416183b) + LLD 12.0.5, `aarch64-linux-android-` prefix,
`defconfig`: k6877v1_64_k419 + local fragments. Reproducibility: **not verified** until
`scripts/build-g0-gnu-fb19.sh` (TODO) re-produces the `Image.gz` hash above from a fresh checkout.
