# GPUI comparison fixtures

The baseline was run from a separate checkout of [b3503fcd](https://github.com/zed-industries/gpui/tree/b3503fcd910f715554969a4750b737d0d81e1654). The reference program below is independent of the C++ port. The C++ build reads the captured data and requires no Rust tools.

## Reading the fixtures

[Fixture manifest](reference.json) version 1 records each source, input, clock, scale, constraints and expected results. File paths are relative to the manifest. Column numbers start at one. Rectangles use x, y, width and height in logical pixels. A null field is unmeasured or inapplicable and must never count as a pass. In particular the upstream pointer trace supplies counts only. Focus and semantics require additional captures.

The four click records in [clicks.txt](clicks.txt) encode down x/y, up x/y and the cumulative activation count. The image in [overlap.bgra](overlap.bgra) is raw top-down BGRA8, 256 by 128 device pixels for a logical 128 by 64 window at 2x. SHA256 is C9DA25424C64A331763FFBBC75C5C9235B660D1F967EB644282506C9174A1269. The C++ comparison tests every channel, including alpha. Allow one code value for hardware rounding when compositing the translucent second quad. The comparison does not cover glyph shapes or imply full visual parity.

## Regenerating captures on Windows

Use an isolated working directory with build/upstream at that commit and a sibling build/oracle Cargo package. Seed its lockfile from the checkout. Use edition 2024 with gpui and gpui_platform_windows as path dependencies under upstream/crates, both with default features off. Enable test-support on both and d3d11 on gpui_platform_windows. Run from the isolated working directory with seed 0. Only regenerate the data after reviewing differences.

~~~rust
use gpui::*;
use gpui_platform_windows::{D3D11HeadlessRenderer,text_system};
use std::sync::Arc;
struct Probe(usize);
impl Render for Probe {
 fn render(&mut self,_:&mut Window,cx:&mut Context<Self>)->impl IntoElement {
 div().relative().size_full().bg(rgb(0x101923))
 .child(div().absolute().left(px(8.)).top(px(8.)).w(px(64.)).h(px(40.)).bg(rgb(0x226688)).id("target")
 .on_click(cx.listener(|s,_,_,cx|{s.0+=1;cx.notify();})))
 .child(div().absolute().left(px(48.)).top(px(24.)).w(px(32.)).h(px(24.)).overflow_hidden().child(div().absolute().left(px(0.)).top(px(0.)).w(px(48.)).h(px(32.)).bg(rgba(0xbb553380))))
 }
}
fn main(){
 let mut a=TestApp::with_text_system(text_system().unwrap());
 let mut w=a.open_window(|_,_|Probe(0));
 a.run_until_parked();
 for (x,y,u,v) in [(16.,16.,16.,16.),(16.,16.,110.,60.),(110.,60.,16.,16.),(22.,12.,22.,12.)]{
 w.simulate_mouse_down(point(px(x),px(y)),MouseButton::Left);
 w.simulate_mouse_up(point(px(u),px(v)),MouseButton::Left);
 a.run_until_parked();
 println!("click {x} {y} {u} {v} {}",w.read(|s,_|s.0));
 }
 drop(w);drop(a);
 let mut app=HeadlessAppContext::with_platform(text_system().unwrap(),Arc::new(()),||Ok(Some(Box::new(D3D11HeadlessRenderer::new()?))));
 let win=app.open_window(size(px(128.),px(64.)),|_,cx|cx.new(|_|Probe(0))).unwrap();
 app.run_until_parked();
 let img=app.capture_screenshot(win.into()).unwrap();
 println!("image {:?}",img.size());
 std::fs::write("build/oracle/frame.bgra",img.as_bytes()).unwrap();
}
~~~

For the C++ replay run `tools\build.cmd cl Release diagnostics` from the `gpui-cpp` repository root with Windows Graphics Tools installed. The diagnostic tests require the D3D11 debug layer, unlike the default build.
