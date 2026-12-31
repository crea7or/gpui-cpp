# Updating GPUI Kit and GPUIcn

The GPUI 0.0.1 preview keeps existing C++ call sites and CMake targets. Rebuild all three libraries and their applications together. The object layouts of `App` and `RowOffsets` changed. Mixing old object files with the new headers is unsafe even when the version string matches.

If Kit currently requests GPUI 0.0.2, change both the minimum in `find_package(gpui ...)` in Kit's `CMakeLists.txt` and the minimum in `find_dependency(gpui ...)` in `cmake/gpui_kitConfig.cmake.in` to 0.0.1 before using the package provider. Use a clean prefix containing the recreated release. CMake cannot distinguish it from the older build with the same version. Alternatively, supply the updated GPUI source checkout via Kit's source provider.

1. Install GPUI into a clean prefix. For a source build, update Kit's GPUI checkout to the same revision used by the application.
2. Configure GPUI Kit with `GPUI_KIT_PROVIDER=PACKAGE` and the new prefix on `CMAKE_PREFIX_PATH`, or provide one matching `gpui::gpui` target. Install Kit into the same prefix.
3. Configure GPUIcn against that installation of `gpui_kit::gpui_kit`. Rebuild its consumers and exercise focus, styled text, edits and capture. Avoid introducing a second GPUI target.

## Optional adoption

- GPUI Kit can keep using `SceneCache::draw`. For a long-lived scratch scene, use `cache.draw_into(destination, mount, context, paint)`. Each call replaces the destination. Copy it before another call if a previous snapshot must survive. Existing `AnyView::cached` calls track entity revisions automatically. External state still requires explicit invalidation.
- On Windows, `renderer.render_into(scene, bgra, scale)` reuses a caller-owned byte vector and writes tightly packed BGRA. Existing `render_to_image` still returns an independent vector. GPUIcn code that expects RGBA should continue using `NativeCapture::draw`.
- Keep renderer access on the owner thread. Trimming releases the target's cached text, sprites and readback surface. It preserves caller-owned images, published scene state and the public sprite atlas. A later draw recreates internal resources. A device change still requires recreation.
