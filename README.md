# NativeMetal

Mainline native **Metal -> Adreno 732/735/740/750** GPU driver for UniXNU on macOS 27 and iOS/iPadOS 27, with zero `metal2vulkan`, Vulkan/Turnip, or `libLLVM` dependency.

- **Supported GPUs**: Adreno 732/735 (`0x43030b00`, Mesa FD735, SM7675/SM8635, 1.5 MiB GMEM / 3 CCUs), Adreno 740 (`0x43050a01`, SM8550, 3 MiB GMEM), and Adreno 750 (`0x43051401`, SM8650, 3 MiB GMEM).
- **Pipeline**: `objc/NativeAdrenoMetalV2` -> `cpp/air-to-nir` (direct AIR 2.9 -> NIR -> IR3 + unified persistent `air-v3 + pso-v1` disk cache) -> `rust/metal-plan` -> `cpp/pm4-a740` -> `rust/backend-xnu-adreno` -> `UniXNU/Adreno740`.
- **Capabilities**: Hybrid 16 KiB/4 KiB CPU + 4 KiB GPU IOVA (2 MiB / 64 KiB aligned), Method 21 `SubmitManifestFlex`, UBWC 4.0 direct/companion DPU scanout, pure-GPU Turnip YCbCr CSC, HW-VSC + Binning VS + 8×1 MiB LRZ on A732/A735, 120 Hz async WindowServer/backboardd pacing, and `tools/rust_arm64e_pac.cpp` for arm64e builds.

Build and interface details: [documentation](https://unixnu.com/drivers/native-metal). Component sources and dependencies: [catalog](https://unixnu.com/reference/components).
