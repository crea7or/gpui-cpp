# Windows development package

This is a static C++20 Windows preview. Its C++ ABI is not frozen. Match architecture, compiler, Visual C++ runtime and configuration between the installed library and the consuming application. Use an STA UI thread. The Windows host initializes COM and requests per-monitor V2 DPI awareness. A host application setting its own DPI context must do so before creating windows.

## Build and consume

To build from source, use the scripts in the repository root. Run `tools\build.cmd cl Release diagnostics` for the diagnostic suite or omit diagnostics for ordinary builds. The generated package is under `build/cl-Release/package`. Point CMAKE_PREFIX_PATH at this directory. The installed target carries the C++20 requirement and platform libraries. The SDK includes a minimal application in `share/gpui/consumer`.

~~~cmake
find_package(gpui 0.0.1 CONFIG REQUIRED)
target_link_libraries(my_application PRIVATE gpui::gpui)
~~~

## Package version

CMake generates the public header `<gpui/version.h>` from the project version and optional SemVer identifiers. The installed SDK stores the complete string in `share/doc/gpui/gpui-version.txt`. For a numeric version request, CMake accepts the same major and minor with a patch at least as new as requested. Use `EXACT` to require a specific numeric version.

## Rendering and fallback

Automatic selection enumerates hardware adapters and checks D3D feature level 10.0 or newer, BGRA8 blending, rendering and shader loads. WARP is the Windows software fallback. The host attempts local recovery from device loss before switching to WARP. Forced modes never silently switch. Standard error reports the attempted device, feature level, vendor and HRESULTs. The candidate OS floor is Windows 10 version 1703 x64. Minimum-build qualification and a clean-machine runtime check remain open.

## Windows APIs

Use `gpui/layout.h` for responsive layout. A container query receives the available inner width in logical units and returns a display mode and optional Grid tracks. Child spans participate in row-major placement. Use `gpui/interaction.h` for clocks, gestures, scoped key chords, popover placement, hit inspection and custom pixel surfaces. `PixelSurface::paint` publishes premultiplied BGRA only after a successful callback. Retain the immutable bitmap in the scene.

An animating View receives monotonic millisecond ticks. Set `animating()` to false to stop scheduling. A key callback returning true consumes the key before translation. Composition and focused native editors retain input priority. Use `WindowOptions` for initial screen position and track limits in native pixels. Drag height is logical. A nonempty notification requests a shell balloon. Clear it to remove the tray icon.

Label runs use ordered, nonoverlapping UTF-8 byte ranges. For a multiline native EDIT use `Role::edit` with `wrap=true`. Both LF and CRLF are accepted. EDIT and UI Automation expose native CRLF text and UTF-16 positions. Unedited lines retain their model endings when the user types. Both editor modes expose UI Automation Value and Text ranges. Multiline snapshots combine EDIT positions with DirectWrite caret geometry. Switching editor modes recreates the native control and resets native undo history. GIF decoding accepts up to 512 frames and 16,777,216 total canvas pixels. The source byte limit is 16 MiB.

The Windows build resolves grapheme breaks from system ICU at runtime. Backspace, Delete and replacement of partial selections in the single-line EDIT use these boundaries and preserve native undo. Without ICU, native deletion protects surrogate pairs only. DirectWrite still supplies shaping clusters. Complex emoji editing needs verification on older builds.

Set `Scene::vertical` to the logical position, viewport and content extent. Handle `Kind::scroll_to` and return the clamped position on the next render. The host provides a vertical scrollbar and Page Up/Down. A disabled scrollbar keeps the client width stable when filtering shortens a list. Omit the descriptor to remove the bar.

The file picker and Unicode file drops use Comdlg32 and Shell32. Override `View::accepts_files` and `files_received` to opt in. The host supplies UTF-8 paths and never opens file contents.

## Fonts and window lifetime

FontCatalog keeps resolved faces alive and assigns local IDs within one catalog. WindowsFont::info reports DirectWrite color format support, weight and spacing. FontFeature::code validates the tag before creating a DirectWrite typography run.

Use Host::open from the active UI thread to queue another view. QuitMode::explicitRequest keeps the queue alive when all windows close. Call Host::quit on the UI thread to end the session. The default quits on last close. Keep captures and model owners alive through View::closed. A frame waker created with DesktopWindow::frame_waker can post from a worker and expires with the window.

Layout grid positions start at zero. Explicit positions take precedence over automatic placement. Use ListViewport::invalidate when measurement inputs other than width change. TextClient methods ending in utf16 take Windows code units. TextLayout lines and shaped clusters use UTF-8 byte offsets. Invalid surrogate splits and incomplete cluster selections fail. Use TestSession for deterministic in-process layout and input checks. The WIC decoder selects known container signatures. Limits may reduce the existing dimension and byte ceilings. SpriteAtlas publishes CPU pixel snapshots. Tiles that do not fit on its page own their pixels until they are removed. Use set_overflow_limit to drop the least recently requested ones above a byte limit, and check valid before reusing a tile.

## Custom views and lifetime

The Windows host subscribes to WTS notifications for its own session through Wtsapi32. Registration failure is logged and normal rendering remains available. A disconnect pauses drawing until a reconnect or unlock. Each window unregisters on destruction. The optional file menu and Ctrl+O invoke the native picker. Selected UTF-8 paths are delivered through the app queue while the same owner is alive. File drops are delivered directly.

Implement View::render to construct a fresh Scene in logical pixels. Supply a nonzero, window-unique key per interactive item. Parents must exist in the scene and must not form cycles. Reusing a key for a different role or parent path discards retained input state. Window::state<T> provides a default-constructed, copyable value for a committed key. Do not hold references across frame publication. Use Layout::compose for nested containers and measured leaves. Subscribe through View::on_route for capture, target and bubble. Return true to consume an event. Handle final activation through View::event.

Include `gpui/graphics.h` for color, motion, image, matrix, path and cascade APIs. Include `gpui/desktop.h` on Windows. Copy the DesktopWindow supplied to View::opened and check valid() on the UI thread. Window bounds use native screen pixels. The handle expires at WM_DESTROY. Use IDs 1 through 24575 for menu leaves. Clipboard reads can be deferred on the app queue. Do not block the UI thread waiting for a deferred read. CredentialStore uses Windows generic credential targets under `GPUI/<appId>/`. Credentials written under an earlier prefix remain in Windows Credential Manager and require separate migration. It does not isolate processes running as the same Windows user. Conditional writes are not atomic across processes. Use fetch_image on a worker with an explicit HTTPS URL. Redirects and automatic authentication are disabled and the response limit is 16 MiB. WindowsFont memory faces require DirectWrite factory version 5.

Entity handles are UI-thread objects. The last strong handle releases the value. on_release callbacks must be nonthrowing and should not capture a strong handle to their owner. Retain subscription tokens for the desired lifetime.

Use `Task::start_for` for a cooperative worker with a completion operating on a live entity. Keep the task and its completion on the UI thread. Cancel view-owned tasks from `closed()`. By default, replacement and destruction request cancellation and detach the worker. It may continue running alongside its replacement. Capture owned input and return owned output.

When a worker borrows data, declare `Task task(Task::Shutdown::join);` after the borrowed objects so replacement and destruction wait for it. Alternatively, call `task.cancel_and_wait()` before replacing the current worker or releasing its inputs. Both forms can block. The worker must be able to finish without a UI callback. Plain `cancel()` suppresses completion and requests a stop without joining.

Windows editing defaults to a native single-line control while focused. Enable wrapping on an edit element for a multiline control. The composition hook mirrors the selection and provisional IME text into a shared TextClient when the range is valid. Windows remains responsible for candidate placement, insertion and native undo. The client uses shaping-cluster stops, which can differ from Unicode grapheme boundaries. UI Automation exposes visible interactive fragments and vertical scrolling. Scroll to a new viewport before querying its visible children. Individual virtual item providers, text ranges and Narrator qualification remain open.

## Textures and rendering

Layout uses explicit traversal stacks for intrinsic sizing, arrangement and scene composition. There is no fixed layout depth limit. Working memory grows with the number of active containers. This does not change the stack requirements of user callbacks or recursive copies and destruction of deeply nested value trees.

Use `rasterize_path` with pixel coordinates, an RGB color and a sequence of move, line, quadratic, cubic and close commands. A positive stroke width accepts open contours. Zero fills closed contours with the alternating fill rule. Commands are limited to 65,536. The worker returns immutable premultiplied BGRA pixels. Use `masked_image` for the alpha of a same-size bitmap.

Use decode_png for PNG bytes and rasterize_svg for trusted, self-contained SVG icons. The latter uses a private WARP device and Direct2D device context 5. It requires Windows SVG support even when the final frame is rendered by hardware. The task browser retains its selection color if the icon is unavailable. Local `use` references to paths, rectangles, circles, ellipses, lines, polygons and polylines are supported. External references and document type declarations are unsupported. This interface is for bundled artwork and does not sanitize untrusted XML.

The PNG input limit is 16 MiB and the SVG source limit is 1 MiB. Both return immutable premultiplied BGRA8 data with at most 16,777,216 pixels and at most 8,192 pixels per dimension. Use Task::start_for to decode owned bytes away from the UI thread. Cancellation discards stale results. The codec itself may run to completion.

Set Element::image on a dedicated element. Make fillOpacity zero to expose the layers below transparent pixels. The texture scales to the element bounds with nearest-neighbor sampling. Rounded corners and rectangular clipping apply to the result. The GPU texture cache keeps every image that is on screen. It uses at most half of the graphics memory that is available to the process, as reported by Windows, and evicts the least recently used images above that. It keeps up to 128 images that left the screen, in 16 MiB or the size of the window, whichever is larger. These amounts exclude application-owned pixel data, the text atlas and upload surfaces. Device loss and memory pressure clear the GPU cache. Resizing retains device-owned resources.

### Additional Windows interfaces

Include `gpui/windows_graphics.h` for native D3D11 textures and parsed SVG. NativeTexture retains a COM reference and reads single-sample premultiplied BGRA. The caller synchronizes shared surfaces before snapshot. Keep ParsedSvg on the thread that created it. Use `gpui/collections.h` for tree tables and typed animation. Keep resource caches on the owning thread. Loaders execute on worker threads and should honor the supplied stop token. Remote image reads require HTTPS. The separate local transport targets only 127.0.0.1 at the supplied port. Optional WebP decoding requires a compatible WIC codec.

The sample manifest in examples/windows.manifest selects per-monitor v2 awareness. Applications own their manifest. The public types changed in this revision, so recompile consumers and link the matching configuration.

### Image support

Use ImageDecoder::supports_webp before offering WebP. Applications may register their own decoder by MIME type. PNG, JPEG, GIF, TIFF, BMP and ICO use Windows codecs. Netpbm supports P1 through P6. DDS, EXR, farbfeld, HDR, QOI and TGA are outside the default Windows decoder. ParsedSvg uses XmlLite for standalone text labels and DirectWrite for supplied faces. It paints labels after the Direct2D artwork. Nested text spans, stylesheets and transformed text are outside this profile.

## Deployment checks

Run `tools\stage-package.cmd Release cl` from the repository root to build and verify an isolated SDK. Substitute `clang-cl` for `cl` or `Debug` for `Release` to check another configuration. Each run prints a new staging directory. Its `package` folder contains the SDK and its `consumer` folder contains the smoke test.

The script clears `VULKAN_SDK`, disables D3D diagnostics and builds the consumer using the installed SDK. It checks the license, public headers, version, shader bytecode and imported libraries before running hardware and WARP checks. The restricted PATH smoke test still uses the build machine's runtime, fonts and graphics driver. To verify a deployment, run the consumer on a separate Windows machine with the matching runtime.

Staging checks the installed static library and the linked Release consumer for embedded checkout and staging paths in UTF-8 and UTF-16LE. Check your own final executable too, especially when using profiling, source locations or debug symbols.

`Element::source_location()` borrows from an lvalue element and copies the metadata from a temporary. Save the result by value before keeping it past the lifetime of an element. The pointer returned by `file_name()` belongs to that saved object. Names use the last 43 bytes of the basename, dropping any partial UTF-8 character at the beginning.

For an isolated Debug check, run `tools\stage-debug.cmd`. The staged library retains the Debug CRT and runtime checks. The script strips build paths from the static library. Ordinary developer builds retain their symbols.

## Dependency and notice inventory

| Component | Requirement | Distributed by this build |
|---|---|---|
| gpui-cpp | C++20, CMake 3.25 or newer, Windows x64 | Public headers, static library, CMake import scripts |
| MSVC or clang-cl | Visual Studio C++ tools and matching CRT | No runtime redistributable is included |
| Windows SDK | Win32, D3D11, DXGI, Direct2D, DirectWrite, XmlLite, WIC, Shlwapi, WinHTTP, BCrypt, WinMM, DWM, Advapi32, Propsys, UUID, UI Automation, COM and OLE Automation | Uses Windows system libraries at runtime |
| FXC | Build-time shader compiler, shader model 4.0 | Compiled vertex and pixel shader bytecode embedded in the library |
| Segoe UI and system fallback fonts | Installed Windows fonts | No font files |
| DWM and PSAPI | Windows test utilities | No separate library binaries |
| Graphics Tools | Debug-layer tests only | No debug components |
| Upstream GPUI, Taffy and Yoga | Reference investigation only | No upstream code or runtime dependency in the C++ package |

gpui-cpp uses the MIT License. The installed copy is in share/doc/gpui/LICENSE. Preserve it with redistributions. The Windows runtime binaries, fonts and tools remain supplied by their respective vendors.

The project adapts APIs and test behavior from [GPUI](https://github.com/zed-industries/gpui), copyright 2022–2025 Zed Industries, Inc. The C++ implementation, Windows integration and test harness differ from the original Rust implementation. The [upstream Apache 2.0 license](licenses/GPUI-APACHE-2.0.txt) accompanies the source and SDK. The source fixtures include generated comparison data. The upstream checkout, reference fonts and sample images used by optional tests are not distributed.

## Building a component library

Use the same gpui::gpui target for the application and all components. GPUI
builds independently. A component can compute its own layout and pass bounds
to compose_bounds (see examples/supplied_bounds.cpp). Supply one rectangle per
element in traversal order. Keep focus handles alive through frame submission.

Use TextSystem::shape_styled for styled measurements. Custom systems must
implement styled runs explicitly. A run whose size is zero uses the requested
size. Keep font_revision current when font data
changes. A prepared insertion must leave the live layout untouched until
publish, which cannot throw. Bracket related changes with begin_edit_group
and end_edit_group to undo them together.

On Windows, include <gpui/capture.h> and construct gpui::NativeCapture with
physical pixel dimensions and a device mode. Use draw(view, bytes, scale)
for successive RGBA8 frames and frame() for input routing. Keep capture and
all its operations, including destruction, on one thread. Use Mode::warp for
repeatable software rendering and Mode::hardware to require a GPU.
