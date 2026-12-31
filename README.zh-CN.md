# passport-m1-kernel — Passport-M1 的 fb19 内核源码（非官方）

[English](README.md)

面向新型号 Passport 形态 M1 手机的内核 **4.19.321+（“fb19”）**，含 KernelSU 内核侧支持。本仓库发布 `r12-test-newm1` 构建所用内核二进制（`boot_a` `5917c6c8…`）的对应源码。由它构建的任何二进制遵循 GPL-2.0；本源码树即其对应源码。

## 状态

- **可复现性：未验证。** fb19 当时为手工编译；构建脚本（`build-g0-gnu-fb19.sh`）正在补写，必须在全新检出的源码上重新产出 `Image.gz` `c86120c8…` 之后才能宣称“可复现”。
- 基线：小米/mediatek mt6877 `lineage-21` 内核（`e01b96d7…`），版本 4.19.321，外加本地改动（屏幕面板、Synaptics DSX 触摸、传感器、充电、panic/probe 帧缓冲钩子、看门狗兼容、KernelSU）。
- KernelSU 内核侧是 **rsuntk/KernelSU** 分支（`078583be…`，UAPI 6）。用户态 manager 来自另一个项目——tiann/KernelSU 官方 CI 构建（`v3.3.1-64-g6e2a78db`，versionCode 32744）——因为官方 release 尚不支持 UAPI 6。这一搭配是有意的，并且一起测试过；manager 的哈希与获取方式见 ROM 仓库的 `prebuilt/FETCH.md`。

## 目录

- `source/` — 内核源码快照（原厂 ramdisk 与任何预编译二进制**不**包含在内）。
- fb19 构建脚本：**待补**（原构建为手工执行；完成后 ROM 仓库 `build/` 将引用它）。
- `ARTIFACTS.md` — 已测构建的哈希。

## 有意不分发的内容

- `dtbo.img` 是**原厂二进制**，只记录 SHA-256；这里发布的是 DTS 源码。
- boot ramdisk、任何设备 NV/备份分区、签名密钥都不在本仓库。

## 许可

GPL-2.0 — 见 [LICENSE](LICENSE)。KernelSU 内核代码保留其自身的 GPL-2.0 声明。
