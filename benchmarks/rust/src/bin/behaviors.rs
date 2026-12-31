use gpui::*;
use gpui_platform_windows::{D3D11HeadlessRenderer, text_system};
use std::{cell::Cell, rc::Rc, sync::Arc, time::Instant};

struct Panels {
    dashboard: bool,
    frame: Rc<Cell<usize>>,
}

impl Render for Panels {
    fn render(&mut self, _: &mut Window, _: &mut Context<Self>) -> impl IntoElement {
        let mut root = div()
            .size_full()
            .flex()
            .flex_col()
            .bg(rgb(0x101923))
            .font_family("Segoe UI")
            .text_size(px(16.))
            .text_color(rgb(0xf3f7fb));
        let frame = self.frame.get();
        for r in 0..if self.dashboard { 12 } else { 20 } {
            let mut row = div().w_full().flex().flex_row().flex_none();
            if self.dashboard {
                for col in 0..2 {
                    let i = 2 * r + col;
                    let step = (frame + 1 - col) / 2;
                    row = row.child(
                        div()
                            .flex_1()
                            .h(px(40.))
                            .bg(rgb(0x203042))
                            .flex()
                            .items_center()
                            .pl(px(6.))
                            .child(format!(
                                "Sensor {}    {}",
                                10 + i,
                                10000 + 137 * i + 13 * step
                            )),
                    );
                }
            } else {
                let phase = frame % 96;
                for col in 0..5 {
                    let fill = if (r + col) % 2 == 1 {
                        0xe0e0e0
                    } else {
                        0x202020
                    };
                    let cell = div().h(px(25.)).bg(rgb(fill));
                    row = row.child(if col == 0 {
                        cell.flex_none()
                            .w(px((96 + 4 * phase.min(96 - phase)) as f32))
                    } else {
                        cell.flex_1()
                    });
                }
            }
            root = root.child(row);
        }
        root
    }
}

#[derive(Default)]
struct Check {
    prior: [u64; 24],
    signature: u64,
}

impl Check {
    fn inspect(&mut self, dashboard: bool, frame: usize, pixels: &[u8]) {
        assert_eq!(pixels.len(), 640 * 500 * 4);
        let channel = |x: usize, y: usize| pixels[(y * 640 + x) * 4];
        if dashboard {
            for i in 0..24 {
                let (x0, y0) = ((i % 2) * 320, (i / 2) * 40);
                let mut ink = 0;
                let mut hash = 0u64;
                for y in y0..y0 + 40 {
                    for x in x0..x0 + 320 {
                        let v = channel(x, y);
                        hash = hash.wrapping_mul(31).wrapping_add(v as u64);
                        ink += (v > 160) as usize;
                    }
                }
                assert!((50..=2500).contains(&ink), "label {i} ink {ink}");
                let changed = std::mem::replace(&mut self.prior[i], hash) != hash;
                if frame > 0 {
                    assert_eq!(changed, (frame + i) % 2 == 1, "label {i} frame {frame}");
                    self.signature = self.signature.wrapping_mul(31).wrapping_add(changed as u64);
                }
            }
        } else {
            let edge = 288 - 4 * (frame % 96).abs_diff(48);
            for r in 0..20 {
                for x in 0..640 {
                    let col = if x < edge {
                        0
                    } else {
                        1 + (x - edge) * 4 / (640 - edge)
                    };
                    let value = channel(x, 25 * r + 12);
                    assert_eq!(
                        value,
                        if (r + col) % 2 == 1 { 224 } else { 32 },
                        "frame {frame} row {r} x {x}"
                    );
                    if frame > 0 {
                        self.signature = self
                            .signature
                            .wrapping_mul(31)
                            .wrapping_add((value == 224) as u64);
                    }
                }
            }
        }
    }
}

fn main() {
    let dashboard = match std::env::args().nth(1).as_deref() {
        Some("--reference-dashboard") => true,
        Some("--reference-split") => false,
        _ => panic!("expected --reference-dashboard or --reference-split"),
    };
    let mut app = HeadlessAppContext::with_platform(text_system().unwrap(), Arc::new(()), || {
        Ok(Some(Box::new(D3D11HeadlessRenderer::new()?)))
    });
    let mut wins = vec![];
    let mut check = Check::default();
    for i in 0..2 {
        let frame = Rc::new(Cell::new(0));
        let win = app
            .open_window(size(px(640.), px(500.)), |_, cx| {
                cx.new(|_| Panels {
                    dashboard,
                    frame: frame.clone(),
                })
            })
            .unwrap();
        app.simulate_window_scale_factor_change(win.into(), 1.);
        app.run_until_parked();
        let img = app.capture_screenshot(win.into()).unwrap();
        if i == 0 {
            check.inspect(dashboard, 0, img.as_bytes());
        } else {
            Check::default().inspect(dashboard, 0, img.as_bytes());
        }
        wins.push((win, frame));
    }
    let mut samples = Vec::with_capacity(900);
    for i in 1..=930 {
        let start = Instant::now();
        wins[0].1.set(i);
        app.update_window(wins[0].0.into(), |_, window, cx| {
            window.refresh();
            window.draw(cx).clear(cx);
        })
        .unwrap();
        let img = app.capture_screenshot(wins[0].0.into()).unwrap();
        let elapsed = start.elapsed().as_secs_f64() * 1000.;
        if i > 30 {
            samples.push(elapsed);
        }
        check.inspect(dashboard, i, img.as_bytes());
    }
    samples.sort_by(f64::total_cmp);
    println!(
        "signature={} p50={} p95={} p99={} max={}",
        check.signature, samples[449], samples[854], samples[890], samples[899]
    );
}
