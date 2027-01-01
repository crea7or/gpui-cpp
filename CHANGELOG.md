# gpui-cpp releases

## 0.0.2 (unreleased)

Not binary compatible with 0.0.1. Rebuild the library and its consumers, and
request this version in `find_package(gpui 0.0.2 CONFIG REQUIRED)`.

- CMake now accepts only the exact package version requested, because patch
  releases of this preview are not binary compatible.
- A project that embeds gpui-cpp with `add_subdirectory` or `FetchContent` gets
  the library alone. Set `GPUI_BUILD_EXAMPLES`, `GPUI_BUILD_TESTS` or
  `GPUI_WARNINGS_AS_ERRORS` to ON to restore the previous behavior.
- Dropping a file whose name is not valid UTF-16 no longer ends the
  application. The host skips that file and delivers the others.
- Reading the clipboard no longer throws on malformed text or file names.
  Invalid characters in text become U+FFFD and unusable paths are omitted.
- Cancelling a Windows HTTP request returns without waiting for the server.
  `HttpRequest::timeout` now bounds the whole request. By default a request
  fails after 5 seconds without progress or 60 seconds in total. Set `limit` and
  the new `deadline` field to change them separately.
- `UniformRows` and `ListViewport` now place a requested row by the same rules.
  `ListViewport::scroll_to_item` and `scroll_to_top_of_item` leave a row that is
  already visible where it is; use `scroll_to_item_strict` to move it anyway. An
  offset keeps the row clear of the edge it aligns to, where an `end` or
  `nearest` request could previously scroll it out of view.
- `TreeTable` draws only the rows in view and limits the offset to its rows. To
  keep that list current, `roots` and `collapsed` are now read through methods.
  Replace `table.roots = nodes` with `table.set_roots(nodes)`, in-place edits
  with `update_roots` and changes to `collapsed` with `toggle` or
  `set_collapsed`.
- Add `Element::translate` and `Scene::translate`, which move bounds and clips.
- Windows accessibility providers report `E_POINTER` for every missing result
  pointer and clear the result when the element is gone.
- Windows HTTP requests share one session for each proxy setting, so a request no
  longer leaves a system handle open. GET requests can reuse a connection.
- Read SVG numbers the same way under every application locale.
- Preserve a nested loader's published value in `WrapCache` and live image in
  `FrameImages`. An outer load that tries to publish the same key now throws
  `std::logic_error`. Loads for other keys remain valid. Rebuild consumers
  with the updated headers because these caches gained private state.
- Share Windows text conversion and font-name handling while retaining
  strict validation for shaping and replacement characters for display.

## 0.0.1

First developer preview for Windows x64. Build the static library from source
with Visual Studio 2022 and the dynamic CRT (`/MD`) for Release.
The public API, binary layout and serialized data formats may change.

This release replaces the earlier v0.0.1 preview. Rebuild from a clean prefix,
including any custom text systems. The two builds are not binary compatible.

### Changes in this preview

- Bound default decoded image and pinned layout retention. Explicit image budgets and `ImageCache::retain_all()` preserve caller-controlled retention. Layout handles survive eviction, though a later lookup may create a new layout.
- Share the Windows SVG icon budget across variable working sets, reclaim oversized shortcut indexes and bound zoom metrics. Raster eviction follows insertion order instead of numeric key order.
- Add the optional Windows `cache_cost` benchmark for CPU, D3D11 hardware and WARP.

- Replay text from interrupted key sequences, match grouped shortcut contexts
  and deliver the Windows modifier on events the OS forwards to the app.
- Preserve a nearby list anchor after deletion. Include fixed tracks and gaps
  in intrinsic grid widths and pass allocated height to nested flex containers.
- Use the requested native edit font size, support LF and CRLF, and place the
  caret at the end on first focus. Apply title-bar appearance before showing
  a window and retry brief clipboard contention.
- Schedule animation and inertial scrolling against the current display rate.
  Keep live atlas tiles on overflow, support 4K images and allow SVG references
  to local geometry. Rebuild consumers after the appended Event field.
- Use iterative intrinsic sizing, arrangement, bounds validation and painting.
  Layout no longer rejects paths deeper than 96 levels.
- Keep stack checks active with Windows Clang AddressSanitizer during C++
  exception handling.
- Enable AddressSanitizer with the GNU-style Clang and GCC drivers.

- Route input, focus, actions, tooltips and accessibility to the interactive
  control when a decorative label shares its ID. Position IME candidates at
  the active end of a backwards selection. Custom editors can use
  `TextClient::select_with_anchor`, `selection_anchor` and `selection_head`.
- Use `TextSystem::checked_shape` or `checked_shape_styled` when a layout is
  required. Both throw `std::logic_error` if a provider returns no layout.
- Preserve nested cache entries when a loader publishes its own key. The outer
  image, sprite, layout, text frame or raster request throws `std::logic_error`.
- Schedule observer notifications even if an in-place global or entity update
  throws. The original exception still propagates.
- Keep late scene invalidations and fractional scroll anchors across frames.
- Preserve the previous layout on a failed text resize and track the active end
  of keyboard selections through undo and composition.
- Notify observers when clearing globals.
- `flex_basis`, `flex_1`, `flex_auto`, `flex_initial` and `flex_none` set the new
  `Layout::flexBasis` and leave the width alone. The basis is a height in a
  column. Code that read `style.width` after these calls must read `flexBasis`.
- Share row space from the flex bases, so `flex_1` children are equally wide unless
  one needs more for its minimum width.
- Deliver dropped files to the element under the drop.
- Draw inner shadows on square, opaque elements with the software renderer.
- Highlights and font overrides without a size keep the size of their text.
  Their runs have `size` 0, which custom text systems must treat as the
  requested size.
- Apply weight, style and every Direct2D color to SVG text. Text with
  `fill="none"` is skipped.
- Notify observers of changes made before an application update throws, on the
  next pump.
- Resolve percentage widths of absolutely positioned children in `Layout`,
  accept distant clip rectangles and packed P1 bitmaps, and keep the reads of
  nested views when their parent is reused from a `SceneCache`.
- Size the GPU caches for labels, large text and images from the content on
  screen instead of fixed limits. Dense text in 4K and larger windows no longer
  repeats its layout on every frame. Hidden content is kept for about one window
  and then released. Images use at most half of the graphics memory that is
  available to the process.
- Destroy a `Timer` callback as soon as the timer is cancelled, restarted or
  destroyed. Reclaim ended `on_release` subscriptions while the entity lives.
- Limit the memory of atlas tiles that do not fit on the page with
  `SpriteAtlas::set_overflow_limit`. There is no limit by default.
- Store only the changed text for each undo and redo step in `TextClient`.
- Existing source calls remain compatible. Rebuild the library and its
  consumers together because private fields in public classes changed.

### Rendering and interaction

- Invalidate cached views when a secondary entity changes or expires.
- Reuse offscreen drawing caches across resizes and release them on explicit trim.
- Add optional caller-owned scene and BGRA outputs. Rebuild all C++ consumers
  together because runtime and list object layouts changed. See the
  [GPUI Kit and GPUIcn integration notes](docs/component-integration.md).
- Compose scenes from externally computed bounds and request focus on commit.
- Measure styled DirectWrite text and group edits through public interfaces.
- Reuse Windows renderer resources and capture successive frames in RGBA.

### Testing and benchmarks

- Compare scrolling, changing text and flex layout with Rust GPUI using the optional Windows benchmarks.
- Inspect the upstream test mapping, including known gaps, under `tests/g4`.
- Use the fixture helper for the pinned upstream fonts, image files and Noto CJK test font.

### Updating an existing checkout

- Rebuild consumers after the compact element and layout changes. Rare text,
  optional ranges and callbacks use pointer-sized holders. Use `.str()` for
  read-only string access and `.value()` for checked range access.
- Task replacement and destruction now detach by default. For borrowed
  inputs, use `Task::Shutdown::join` or call `cancel_and_wait()` before
  replacement or destruction.
- Prefer `Keymap::bind`, `add_bindings` and `unbind` for fast revision checks.
  Direct binding edits remain supported through a vector-like collection.
  Taking a mutable reference or iterator enables snapshot comparisons.

### Try it

After installing the SDK locally with `cmake --install`, open an x64 Visual Studio
developer shell in the install directory containing `include`, `lib` and `share`. Build the included consumer
in a separate directory. This smoke test requires both hardware D3D11 and WARP.

```powershell
cmake -S share/gpui/consumer -B build/smoke -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$PWD"
cmake --build build/smoke
.\build\smoke\consumer.exe
```

For an interactive example, build the gallery or the two-window task browser
from the repository. The SDK includes no application executable.

### Included

- Win32 windows, Direct3D 11 rendering with automatic WARP fallback, DirectWrite
  text, images, clipping and SVG icons.
- Views, shared entities, focus and input routing, shortcuts, virtual lists,
  asynchronous work and Windows accessibility integration.
- CMake package `gpui`, imported target `gpui::gpui` and generated version header.
  No Cargo, Rust runtime or Vulkan SDK is required.

### Preview limits

- Windows x64 is the release target. Build from source for Debug, another
  compiler or a different CRT. Rebuild consumers when upgrading.
- Some upstream GPUI behaviors have partial coverage. Exercise IME, assistive
  technology, device recovery and display changes on your target systems.
- Use trusted, self-contained SVG assets. Some image formats require optional
  Windows codecs. Performance and GPU timing have not been qualified.
- The SDK does not bundle the Visual C++ runtime, Windows components or fonts.
  See `share/doc/gpui/windows-package.md` in the SDK for deployment details.
