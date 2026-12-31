# Platform and rendering backends

Follow a frame from input through layout, caches and drawing to presentation or capture in the [Mermaid architecture diagram](architecture.mmd). Cylinders show retained state. Dotted arrows indicate reuse or feedback.

Link `gpui::gpui` and include `<gpui/application.h>`. The same [view](../examples/portable.cpp) opens a native window on the Windows backend and records a frame on the headless backend. Use `gpui::platform_capabilities()` to decide whether to offer native clipboard, pixel capture or other platform features. `gpui::operating_system()` identifies the OS independently of that choice.

## Selection

| GPUI_BACKEND | GPUI_RENDERER | Services |
| --- | --- | --- |
| WINDOWS | D3D11 | Win32, DirectWrite, WIC, hardware rendering and WARP |
| HEADLESS | RECORDING | In-memory windows, private clipboard per App, recorded scenes, no GPU |

Both options default to AUTO. Explicit platform selection takes precedence over the legacy `GPUI_WINDOWS` option, which defaults to ON for Windows and OFF elsewhere. Explicit unsupported platforms and mismatched renderers fail at configure time. Use the same settings when testing an installed SDK.

```sh
cmake -S . -B build/record -DGPUI_BACKEND=HEADLESS -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build/record --parallel 4
ctest --test-dir build/record --output-on-failure
```

The headless host drains queued windows, application work and requested frames until idle, then closes each view. It has a finite iteration limit. It does not wait for future timers, advance a simulated clock or receive OS input. The text system is a placeholder. Inject a text system for metric-sensitive tests. Recording supports scene inspection, resizing and trim. Pixel readback, native codecs and process launch are unavailable. Portable PNM and BC1 decoding and custom image decoders remain available. The Windows `gpui::headless()` runtime option still uses the Windows backend.

## Boundaries

- Core, layout, interaction, text and graphics code build for all backends. Logical coordinates, shortcut modifiers, scroll units and UTF-16 composition decoding are shared. Native event translation belongs to the host.
- `src/platform/common` owns window notifications, input filters, close handling and frame requests. Each platform supplies a private window state and implements the native operations. A copied DesktopWindow becomes invalid when its host closes the window.
- `PlatformBackend` supplies host, display, text and renderer factories and system operations. Each build links one definition of `default_backend()`. The factories create independently owned resources. Applications can still inject a Host or TextSystem.
- `SurfaceRenderer` extends Renderer with resize, adapter information and readback. Scene coordinates are logical. Target sizes are pixels. Keep native resources on their creating thread. The Windows host shares a private D3D11 device and presentation target with the D3D11 session implementation. Hardware and WARP use the same shaders.
- Existing Windows entry points remain available in Windows builds. Include the portable headers in shared code and isolate native calls behind `GPUI_HAS_WINDOWS`.

## Adding a native backend

1. Add a platform module under `src/platform`, including the host loop, window state, native handles, desktop services, text, image codecs and accessibility. Translate OS events into shared GPUI events and preserve window invalidation and callback ordering.
2. Add the renderer under `src/renderer`. Linux and Android target Vulkan. macOS and iOS target Metal. Keep SDK includes, shader compilation and platform libraries private to that selection.
3. Register the pair in `cmake/platform.cmake` and add a target source module. Export the same package target and declare actual capabilities. Keep unimplemented native backends unavailable.
4. Run the shared contracts and portable G4 cases. Extend the native fixtures with pixel, input, lifecycle and service checks. Build and run the installed consumer separately.

Linux and macOS currently use scene recording. They have no native windowing or GPU backend in this release.
