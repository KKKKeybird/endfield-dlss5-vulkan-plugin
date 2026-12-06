# Endfield AMD Vulkan development build

Target: RX 9060 XT (gfx1200), SDR, driver Vulkan FSR 4.1.2 and FSR-FG 4.0.2 at 2×. In-game DLSS and DLSS-G select the input tags OptiScaler consumes. Set `VulkanUpscaler=ffx`, `FGInput=DLSSG` and `FGOutput=FSRFG`. AMD NR defaults to off and is enabled for the session in the ReShade overlay.

## Build and test

- OptiScaler base: `f20aa6b9a068a9f6f90598baa02cd251297446b4`. Initialize its submodules, apply `tools/unified-20261011/optiscaler-endfield-amd.patch` with `git apply`, then build Release x64 with MSVC v143 and a Windows SDK. The patch contains the GPL-covered OptiScaler changes and a copy of the MIT bridge ABI header.
- MochiNR base: `c538883e79d0b13601f7ddd0d5e6e231bb619aa9` (`v0.1.0-hotfix`). Run `tools/unified-20261011/build-amd.ps1` with the OptiScaler checkout, the MochiNR checkout, LLVM-MinGW clang++, glslang and a build output directory. It builds only the three MochiNR core units needed by the AMD Bridge and uses the pinned RDNA4 package's host–shader compiler settings.
- To run the standalone smoke test, place the matching MochiNR hotfix `dlssnr-amd/shaders` directory and your local `dlssnr-amd/CC_SILVER_AARDWOLD.bin` under the output directory. Use actual directories inside the build output because MochiNR checks canonical shader paths. Run `endfield-amd-smoke.exe` from the output directory. It runs real inference at two sizes, reads back the result and checks that a simulated HUD pixel stays intact.

## FSR-FG handoff

OptiScaler calls the hook after selecting the current frame's HUD-less image and before configuring FSR-FG. The Bridge restores the borrowed image layouts, returns an enhanced HUD-less image and writes protected scene pixels back into the real frame. The development build drains outstanding FFX presents before reusing the shared output. This serializes the development path and may reduce frame rate. Measure GPU reuse and latency before optimizing this gate.

The standalone test does not exercise AMD's driver swapchain, game image identities or ReShade coexistence. Cold creation of the native pipelines can take over a minute and currently runs synchronously on the host path when NR is first enabled. Treat this build as a development artifact until those issues and the full in-game test matrix are verified.

## Staging and rollback

Stage with a copy of the working OptiScaler profile. Retain its AMD driver binaries and confirmed FSR settings. Back up the test directory's existing OptiScaler proxy and configuration before changing them, and keep the existing MochiNR crash dump. Move the old `dlssnr-amd.asi` out of the test profile's plugin directories. Place the AMD Bridge, its SPIR-V and matching local data directory together in the OptiScaler ASI directory. The AMD panel is the only AMD release add-on to place beside the active Vulkan ReShade installation. Use the existing game safety configuration.

Rollback restores the previous proxy and INI and removes the files added by this build. Restore the old ASI only if intentionally reproducing the old crash. Keep this install in the test profile until the game produces both enhanced real frames and corresponding FSR-FG frames, and passes the one-hour regression run. Include the OptiScaler source at the pinned revision with its patch and license when distributing the patched binary. Keep model weights local.
