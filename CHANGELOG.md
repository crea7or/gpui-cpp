# gpui-cpp releases

## 0.0.1

First developer preview for Windows x64. Build the static library from source
with Visual Studio 2022 and the dynamic CRT (`/MD`) for Release.
The public API, binary layout and serialized data formats may change.

This release replaces the earlier v0.0.1 preview. Rebuild from a clean prefix,
including any custom text systems. The two builds are not binary compatible.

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
