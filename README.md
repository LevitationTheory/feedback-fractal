# Feedback Fractal Slit — FFGL 2.1 effect for Resolume (Windows 11, x64)

Real-time GPU effect: video feedback (ping-pong RGBA16F buffers) + Mandelbrot/Julia fractal
re-sampling of the incoming frame + a moving slit scanner that injects live video into the
accumulated feedback.

## Build (Windows 11, Visual Studio 2022)
1. Clone https://github.com/resolume/ffgl (this was written against FFGL SDK 2.2, commit 5b6e078).
2. Copy into the clone, keeping the paths:
   - `source/plugins/FeedbackFractalSlit/`
   - `build/windows/FeedbackFractalSlit.vcxproj` and `.vcxproj.filters`
3. Open a "x64 Native Tools Command Prompt for VS 2022" in the repo root and run:
   `msbuild build\windows\FeedbackFractalSlit.vcxproj /p:Configuration=Release /p:Platform=x64`
   (or open the .vcxproj in Visual Studio, set Release / x64, Build).
4. Output: `binaries\x64\Release\FeedbackFractalSlit.dll`
5. Copy the DLL to `Documents\Resolume Arena\Extra Effects\` (or add its folder under
   Preferences > Video > Extra Effects Folder) and restart Resolume. It shows up under
   Effects > FFGL as "Feedback Fractal Slit".

## Controls
| Control | Function |
|---|---|
| Feedback | Amount of the previous frame retained (1.0 = hold forever, only the slit refreshes) |
| Zoom | Feedback magnification per frame. Centre (0.5) = none, up = zoom in, down = zoom out |
| Rotation | Feedback rotation per frame, centre = none |
| X Offset / Y Offset | Feedback drift per frame, centre = none |
| Decay | How fast the feedback fades to transparent |
| Color Persist | 1.0 keeps colors in the trails; lower values let trails drift to grey |
| Fractal Depth | Orbit iterations (0 = fractal off, up to 16) |
| Fractal Zoom | 0.5x to 16x into the set |
| Fractal Mode | Mandelbrot or Julia |
| Julia X / Julia Y | Julia constant c (only has an effect in Julia mode) |
| Slit Width | 0 = slit off |
| Scan Direction | Horizontal (slit sweeps left/right) or Vertical (sweeps up/down) |
| Scan Speed | Centre = stopped, left of centre reverses |
| Time Offset | Shifts the slit position (scrub it, or offset it between layers) |
| Blend | Original input (0) to processed output (1) |
| Freeze | Holds the current feedback image (buffer stops updating) |
| Clear | Button, wipes the feedback buffers |

Feedback, zoom, rotation, offset, decay and scan are scaled by measured frame time, so the
look stays the same at 30, 60 or 144 fps.

## Notes
- Needs OpenGL 4.1 (shaders are `#version 410 core`), which Resolume on any Windows 11 GPU driver provides.
- Cost scales with Fractal Depth: up to 16 texture reads per pixel in the update pass.
  If you are GPU-bound at high resolution, keep depth lower.
- Feedback buffers are RGBA16F, so long trails and slow decays do not band or stick like 8-bit.
- The feedback buffer is reallocated and cleared whenever the composition/output size changes.
