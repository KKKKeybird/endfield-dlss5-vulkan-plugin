# Endfield AMD Vulkan development build

Target: RX 9060 XT (gfx1200), SDR, native Vulkan FSR 4.1.2 and FSR-FG 4.0.2 at 2×. The SDK 2.4 swapchain is supported as an alternative to the driver's optional provider. In-game DLSS and DLSS-G select the input tags OptiScaler consumes. Set `VulkanUpscaler=ffx`, `FGInput=DLSSG` and `FGOutput=FSRFG`. On first use, enable NR from either overlay after entering the scene.

## Build and test

- OptiScaler base: `f20aa6b9a068a9f6f90598baa02cd251297446b4`. Initialize its submodules, apply `tools/unified-20261011/optiscaler-endfield-amd.patch` with `git apply`, then build Release x64 with MSVC v143 and a Windows SDK. The patch contains the GPL-covered OptiScaler changes and a copy of the MIT bridge ABI header.
- MochiNR base: `c538883e79d0b13601f7ddd0d5e6e231bb619aa9` (`v0.1.0-hotfix`). Run `tools/unified-20261011/build-amd.ps1` with the OptiScaler checkout, the MochiNR checkout, LLVM-MinGW clang++, glslang and a build output directory. It builds only the three MochiNR core units needed by the AMD Bridge and uses the pinned RDNA4 package's host–shader compiler settings.
- To run the standalone smoke test, place the matching MochiNR hotfix `dlssnr-amd/shaders` directory and your local `dlssnr-amd/CC_SILVER_AARDWOLD.bin` under the output directory. Use actual directories inside the build output because MochiNR checks canonical shader paths. Run `endfield-amd-smoke.exe` from the output directory. It runs real inference at two sizes, reads back the result and checks that a simulated HUD pixel stays intact.
- Open **DLSS5 (NR) - AMD Vulkan** in ReShade or **Frame Gen → FSR FG Settings → Endfield Neural Rendering** in OptiScaler. Both use `endfield-amd-nr.ini` beside the Bridge ASI. A/B reverts to the NR view at each launch. The first-run settings are NR off, Cinematic, Performance (50%), intensity 2.00, local tone 1.50, local structure 2.00 and Character mask enabled.
- Style, Independent skin, Character / skin and Detail stability use the original RenoDX INI keys. The defaults are Cinematic, Independent skin on, Character / skin 0 and Detail stability Auto. The bridge clears the accumulated look history when any of these settings changes.
- The Bridge first checks for model data beside the ASI and then next to the game executable. MochiNR reads `[Network] Motion Without Depth` under `dlssnr-amd.ini` at the model root. The default 1 keeps motion history active and uses the current pixel's motion vector. The same-frame depth resource still reaches the NR input contract and FSR-FG.
- The timeout investigation build defaults to the FSR-only baseline even when the ASI is present. To test NR, create an empty `endfield-amd-nr-test.enabled` file beside the loaded Bridge ASI and restart Endfield from the usual launcher. To return to baseline mode, remove the marker and restart. The marker is read once per process after ASI load because NR-specific Vulkan capabilities are set when creating the device and swapchain. Use the overlay to enable inference after entering the game.

## FSR-FG handoff

OptiScaler calls the hook after selecting the current frame's HUD-less image and before configuring FSR-FG. The Bridge restores the borrowed image layouts, returns an enhanced HUD-less image and writes protected scene pixels back into the real frame. The development build drains outstanding FFX presents before reusing the shared output. This serializes the development path and may reduce frame rate. Measure GPU reuse and latency before optimizing this gate.

OptiScaler enumerates FSR-FG versions with the real Vulkan device identity only during the SDK query. On Adrenalin 26.11.2 this exposed 4.0.2 in Endfield with the official SDK 2.4 DLLs. The SDK 4.0.2 creation path also supplies its frame-generation API version descriptor. The Bridge checks for the built-in SDK 2.x or driver backend, effect version 4.0.2, SDR input and valid transfer-capable images before touching a frame.

The standalone test does not exercise AMD's driver swapchain, game image identities or ReShade coexistence. Cold creation of the native pipelines can take over a minute and currently runs synchronously on the host path when NR is first enabled. Treat this build as a development artifact until those issues and the full in-game test matrix are verified.

## Staging and rollback

Stage in the regular game installation after closing the game. Retain its confirmed FSR settings and AMD SDK binaries. Back up only the proxy or configuration files being replaced and keep the existing MochiNR crash dump. Disable the old `dlssnr-amd.asi`. Place the AMD Bridge and its SPIR-V in the OptiScaler ASI directory. Install Vulkan support for `Endfield.exe` with ReShade 6.8.0 with full add-on support. Place `endfield-amd-panel.addon64` next to `Endfield.exe` with the default ReShade add-on discovery path. Use the existing game safety configuration.

Rollback restores the previous proxy and INI and removes the files added by this build. Restore the old ASI only if intentionally reproducing the old crash. Keep this install in the test profile until the game produces both enhanced real frames and corresponding FSR-FG frames, and passes the one-hour regression run. Include the OptiScaler source at the pinned revision with its patch and license when distributing the patched binary. Keep model weights local.
