use gpui::*;
use gpui_platform_windows::{D3D11HeadlessRenderer, text_system};
use std::{cell::Cell, rc::Rc, sync::Arc, time::Instant};
struct Probe(Rc<Cell<usize>>, Rc<Vec<usize>>);
impl Render for Probe {
    fn render(&mut self, _: &mut Window, _: &mut Context<Self>) -> impl IntoElement {
        let block = |y: f32, h: f32, s: String| {
            div()
                .absolute()
                .left(px(16.))
                .top(px(y))
                .w(px(608.))
                .h(px(h))
                .rounded(px(6.))
                .bg(rgb(0x1c2c3c))
                .flex()
                .items_center()
                .pl(px(6.))
                .child(s)
        };
        let mut list = div()
            .absolute()
            .top(px(164.))
            .left(px(0.))
            .w(px(640.))
            .h(px(336.))
            .overflow_hidden();
        let scroll = self.0.get();
        let mut i = self.1.partition_point(|x| *x <= scroll) - 1;
        while i < 10000 && self.1[i] < scroll + 336 {
            list = list.child(block(
                self.1[i] as f32 - scroll as f32,
                (self.1[i + 1] - self.1[i] - 6) as f32,
                format!("Task {}", i + 1),
            ));
            i += 1;
        }
        div()
            .relative()
            .size_full()
            .bg(rgb(0x101923))
            .font_family("Segoe UI")
            .text_size(px(16.))
            .text_color(rgb(0xf3f7fb))
            .child(
                block(
                    16.,
                    36.,
                    "GPUIC   /   TASKS     10000 results     F5 refresh   0    Ctrl+O  /  Files 0"
                        .into(),
                )
                .bg(rgb(0x101923)),
            )
            .child(block(64., 36., "+   Counter     0".into()).bg(rgb(0x006d65)))
            .child(block(112., 36., "".into()).bg(rgb(0x304458)))
            .child(list)
    }
}
fn main() {
    let mut app = HeadlessAppContext::with_platform(text_system().unwrap(), Arc::new(()), || {
        Ok(Some(Box::new(D3D11HeadlessRenderer::new()?)))
    });
    let mut heights = vec![0usize];
    for i in 0..10000 {
        heights.push(heights[i] + if i % 10 == 9 { 52 } else { 42 });
    }
    let offsets = Rc::new(heights);
    let scroll = Rc::new(Cell::new(0));
    let mut wins = vec![];
    for _ in 0..2 {
        let win = app
            .open_window(size(px(640.), px(500.)), |_, cx| {
                cx.new(|_| Probe(scroll.clone(), offsets.clone()))
            })
            .unwrap();
        app.simulate_window_scale_factor_change(win.into(), 1.);
        app.run_until_parked();
        app.capture_screenshot(win.into()).unwrap();
        wins.push(win);
    }
    let mut samples = vec![];
    let mut hash = 0u64;
    for i in 1..=930 {
        let start = Instant::now();
        scroll.set(i * 126);
        app.update_window(wins[0].into(), |_, window, cx| {
            window.refresh();
            window.draw(cx).clear(cx);
        })
        .unwrap();
        let img = app.capture_screenshot(wins[0].into()).unwrap();
        if i > 30 {
            samples.push(start.elapsed().as_secs_f64() * 1000.);
        }
        assert_eq!(img.as_bytes().len(), 640 * 500 * 4);
        for y in 164..500 {
            hash = hash
                .wrapping_mul(31)
                .wrapping_add((img.as_bytes()[(y * 640 + 600) * 4] == 0x3c) as u64);
        }
    }
    samples.sort_by(f64::total_cmp);
    println!(
        "rows={} p50={} p95={} p99={} max={}",
        hash, samples[449], samples[854], samples[890], samples[899]
    );
}
