# Updating GPUI Kit and GPUIcn

The GPUI 0.0.1 preview keeps existing C++ call sites and CMake targets. Rebuild all three libraries and their applications together. Object layouts changed, including text selection state and cache bookkeeping. Mixing old object files with the new headers is unsafe even when the version string matches.

If Kit currently requests GPUI 0.0.2, change both the minimum in `find_package(gpui ...)` in Kit's `CMakeLists.txt` and the minimum in `find_dependency(gpui ...)` in `cmake/gpui_kitConfig.cmake.in` to 0.0.1 before using the package provider. Use a clean prefix containing the recreated release. CMake cannot distinguish it from the older build with the same version. Alternatively, supply the updated GPUI source checkout via Kit's source provider.

1. Install GPUI into a clean prefix. For a source build, update Kit's GPUI checkout to the same revision used by the application.
2. Configure GPUI Kit with `GPUI_KIT_PROVIDER=PACKAGE` and the new prefix on `CMAKE_PREFIX_PATH`, or provide one matching `gpui::gpui` target. Install Kit into the same prefix.
3. Configure GPUIcn against that installation of `gpui_kit::gpui_kit`. Rebuild its consumers and exercise focus, styled text, edits and capture. Avoid introducing a second GPUI target.

## Shared control behavior

- Give each interactive element a unique nonzero ID. A decorative label may
  share its control's ID. Attach handlers, cursor styles, key contexts,
  tooltips and accessibility actions to the control.
- Editors that calculate their own pointer, word or visual movement can use
  `client.select_with_anchor(fixed, pos)` instead of sorting the two offsets
  before calling `select`. Both arguments are UTF-8 byte offsets at caret stops.
  Read `selection_anchor()` and `selection_head()` for movement. The ordinary
  `selection()` still returns a sorted range. Undo and composition cancellation
  restore direction, and IME placement follows the active end.
- For custom paragraph and password controls, call `system.checked_shape(...)`
  or `system.checked_shape_styled(request)` wherever the result will be
  dereferenced or cached. These wrappers use the existing virtual providers
  and throw `std::logic_error` on a missing layout. Publish replacement state
  only after shaping succeeds.
- Avoid publishing the same cache key inside its loader. Nested loads of other
  keys are supported. An inner publication of the same key survives, while the
  outer request throws before it can evict another entry.
- For virtual rows, use `VirtualList::anchor` and `restore` with logical
  coordinates. Preserve fractional offsets through measurement and reordering.

## Optional adoption

- GPUI Kit can keep using `SceneCache::draw`. For a long-lived scratch scene, use `cache.draw_into(destination, mount, context, paint)`. Each call replaces the destination. Copy it before another call if a previous snapshot must survive. Existing `AnyView::cached` calls track entity revisions automatically. External state still requires explicit invalidation.
- On Windows, `renderer.render_into(scene, bgra, scale)` reuses a caller-owned byte vector and writes tightly packed BGRA. Existing `render_to_image` still returns an independent vector. GPUIcn code that expects RGBA should continue using `NativeCapture::draw`.
- Keep renderer access on the owner thread. Trimming releases the target's cached text, sprites and readback surface. It preserves caller-owned images, published scene state and the public sprite atlas. A later draw recreates internal resources. A device change still requires recreation.
