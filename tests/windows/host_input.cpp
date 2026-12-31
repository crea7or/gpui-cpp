// Regressions for the native host: model updates and key delivery while a
// native EDIT has focus, Alt combinations, and work due during nested loops.
#include <array>
#include <span>
#define NOMINMAX
#include <gpui/ui.h>
#include <windows.h>

#include <iostream>
#include <thread>
using namespace gpui;
namespace {
void require(bool ok, const std::string& message) {
  if (!ok)
    throw std::runtime_error(message);
}
struct Pixels {
  std::vector<unsigned char> data;
  unsigned width;
  std::array<int, 3> rgb(unsigned x, unsigned y) const {
    auto at = 4 * (size_t(y) * width + x);
    return {data.at(at + 2), data.at(at + 1), data.at(at)};
  }
};
Pixels capture(const Scene& scene, unsigned w, unsigned h, float scale = 1) {
  return {render_bgra(scene, w, h, scale, Mode::warp), w};
}
void border() {
  constexpr std::array red{255, 0, 0}, green{0, 255, 0};
  auto draw = [](float fill, BorderStyle style) {
    Scene scene;
    Element e{1, {10, 10, 60, 40}, "", Role::button, 0x00ff00, 0};
    e.borderWidth = 4;
    e.borderColor = 0xff0000;
    e.borderStyle = style;
    e.fillOpacity = fill;
    scene.add(e);
    return capture(scene, 80, 60);
  };
  auto background = draw(0, BorderStyle::solid).rgb(1, 1);
  auto outline = draw(0, BorderStyle::solid);
  for (auto [x, y] : {std::pair{11u, 30u}, {68u, 30u}, {40u, 11u}, {40u, 48u}})
    require(outline.rgb(x, y) == red, "outline without a fill");
  require(outline.rgb(40, 30) == background, "transparent interior");
  auto filled = draw(1, BorderStyle::solid);
  require(filled.rgb(11, 30) == red && filled.rgb(40, 30) == green, "filled box");
  auto half = draw(.5f, BorderStyle::solid);
  require(half.rgb(11, 30) == red && half.rgb(40, 30) != green && half.rgb(40, 30) != background,
          "border over a translucent fill");
  auto dashed = draw(0, BorderStyle::dashed);
  bool ink = false, gap = false;
  for (unsigned x = 16; x < 64; ++x) {
    ink |= dashed.rgb(x, 11) == red;
    gap |= dashed.rgb(x, 11) == background;
  }
  require(ink && gap, "dashes without a fill");
}
void longtext() {
  std::string words;
  for (int i = 0; i < 4000; ++i)
    words += "lorem ipsum ";
  auto scene = [&](float y, float height, std::optional<Rect> clip = {}) {
    Scene s;
    Element e{1, {0, y, 1000, height}, words, Role::label};
    e.wrap = true;
    e.fillOpacity = 0;
    e.clip = clip;
    s.add(e);
    return s;
  };
  auto ink = [](const Pixels& p, unsigned top, unsigned bottom) {
    size_t count = 0;
    for (unsigned y = top; y < bottom; ++y)
      for (unsigned x = 0; x < p.width; ++x)
        if (p.rgb(x, y) != std::array{16, 25, 35})
          ++count;
    return count;
  };
  for (float scale : {1.f, 1.5f, 2.f})
    for (float height : {1200.f, 4400.f, 20000.f}) {
      // Text is centered vertically. Show the middle of the label.
      auto image = capture(scene(300 / scale - height / 2, height), 1000, 600, scale);
      require(ink(image, 0, 300) > 1000 && ink(image, 300, 600) > 1000, "long label visible");
    }
  // Only the visible part is rasterized. It must match the same pixels of the
  // label captured whole, at any scroll position and clip.
  auto whole = capture(scene(0, 4400), 1000, 4400);
  for (float y : {0.f, -700.f, -1801.f, -3900.f}) {
    auto part = capture(scene(y, 4400), 1000, 500);
    for (unsigned row = 0; row < 500; ++row)
      for (unsigned x = 0; x < 1000; ++x)
        require(part.rgb(x, row) == whole.rgb(x, row + unsigned(-y)), "scrolled long label");
  }
  require(ink(whole, 100, 150) > 100, "clip fixture");
  auto clipped = capture(scene(0, 4400, Rect{100, 100, 300, 50}), 1000, 500);
  for (unsigned y = 0; y < 500; ++y)
    for (unsigned x = 0; x < 1000; ++x) {
      bool inside = x >= 100 && x < 400 && y >= 100 && y < 150;
      require(clipped.rgb(x, y) == (inside ? whole.rgb(x, y) : std::array{16, 25, 35}), "clipped long label");
    }
}

struct Field : View {
  std::string text = "start";
  std::vector<std::string> log;
  std::function<std::string(std::string)> accept = [](std::string s) {
    return s;
  };
  bool multiline = false, edit = true;
  unsigned consume = 0;
  std::string heading = "Field", caption;
  std::string title() const override { return heading; }
  Scene render(float w, float, Id) override {
    Scene scene;
    Element e{1, {8, 8, w - 16, multiline ? 120.f : 40.f}, text, Role::edit};
    e.wrap = multiline;
    if (edit)
      scene.add(e);
    if (!caption.empty()) {
      Element button{2, {8, 140, 200, 30}, caption, Role::button};
      button.accessibleName = button.help = button.ariaValue = caption;
      scene.add(button);
    }
    return scene;
  }
  bool intercept_key(const Event& e) override {
    record("intercept", e);
    return consume && e.code == consume;
  }
  void event(const Event& e, Id id) override {
    if (e.kind == Kind::replace_text)
      text = accept(e.text);
    if (e.kind == Kind::key_down)
      record("down", e, id);
    if (e.kind == Kind::key_up)
      record("up", e, id);
  }
  void record(std::string kind, const Event& e, Id id = 0) {
    if (e.alt)
      kind += "+alt";
    log.push_back(kind + ":" + std::to_string(e.code) + (id ? "@" + std::to_string(id) : ""));
  }
  size_t count(std::string_view entry) const { return size_t(std::count(log.begin(), log.end(), entry)); }
};
HWND host() {
  HWND result = nullptr;
  EnumThreadWindows(
      GetCurrentThreadId(),
      [](HWND h, LPARAM out) {
        std::array<wchar_t, 64> name{};
        GetClassNameW(h, name.data(), int(name.size()));
        if (std::wstring_view(name.data()) != L"GPUI.Host")
          return TRUE;
        *reinterpret_cast<HWND*>(out) = h;
        return FALSE;
      },
      reinterpret_cast<LPARAM>(&result));
  require(result != nullptr, "missing host");
  return result;
}
HWND field() {
  return FindWindowExW(host(), nullptr, L"Edit", nullptr);
}
std::wstring shown() {
  std::array<wchar_t, 256> text{};
  GetWindowTextW(field(), text.data(), int(text.size()));
  return text.data();
}
void paint() {
  SendMessageW(host(), WM_PAINT, 0, 0);
}

// WM_TIMER is delivered only once posted input has been drained, so each step
// observes the complete effect of the messages posted by the previous one.
class Script {
  static inline Script* active = nullptr;
  std::vector<std::function<void()>> steps;
  size_t next = 0;
  std::exception_ptr failure;
  static void CALLBACK tick(HWND, UINT, UINT_PTR id, DWORD) {
    auto& self = *active;
    KillTimer(nullptr, id);
    try {
      if (self.next < self.steps.size()) {
        self.steps[self.next++]();
        SetTimer(nullptr, 0, USER_TIMER_MINIMUM, tick);
        return;
      }
    } catch (...) {
      self.failure = std::current_exception();
    }
    PostMessageW(host(), WM_CLOSE, 0, 0);
  }

 public:
  App app;
  std::shared_ptr<Field> view = std::make_shared<Field>();
  Script& then(std::function<void()> step) {
    steps.push_back(std::move(step));
    return *this;
  }
  void run() {
    active = this;
    app.defer([] {
      SetTimer(nullptr, 0, USER_TIMER_MINIMUM, tick);
    });
    auto status = windows(false, true)->run(app, {view}, Mode::warp);
    active = nullptr;
    if (failure)
      std::rethrow_exception(failure);
    require(!status && next == steps.size(), "script incomplete");
  }
};
void focusField() {
  SendMessageW(host(), WM_KEYDOWN, VK_TAB, 0);
  paint();
  require(field() != nullptr, "native EDIT not created");
}
void press(HWND h, unsigned key) {
  auto detail = LPARAM(MapVirtualKeyW(key, MAPVK_VK_TO_VSC)) << 16 | 1;
  PostMessageW(h, WM_KEYDOWN, key, detail);
  PostMessageW(h, WM_KEYUP, key, detail | LPARAM(0xC0000000));
}
LRESULT selection() {
  return SendMessageW(field(), EM_GETSEL, 0, 0);
}

void sync() {
  Script s;
  auto& v = *s.view;
  auto type = [](wchar_t c) {
    SendMessageW(field(), WM_CHAR, c, 1);
  };
  s.then([&] {
     focusField();
     SendMessageW(field(), EM_SETSEL, 5, 5);
     // Clear on submit.
     v.accept = [](std::string t) {
       return t.ends_with('!') ? std::string{} : t;
     };
     type('!');
     require(v.text.empty(), "model cleared");
     paint();
     require(shown().empty(), "EDIT follows a cleared model");
     type('a');
     paint();
     require(v.text == "a" && shown() == L"a", "typing after a clear");
   })
      .then([&] {
        // Rejected input restores the model and the caret before it.
        v.accept = [](std::string t) {
          std::erase_if(t, [](char c) {
            return c >= '0' && c <= '9';
          });
          return t;
        };
        v.text = "abcd";
        paint();
        require(shown() == L"abcd", "application replaces text");
        SendMessageW(field(), EM_SETSEL, 2, 2);
        type('7');
        paint();
        require(shown() == L"abcd" && selection() == MAKELONG(2, 2), "rejected input");
        type('x');
        paint();
        require(shown() == L"abxcd" && selection() == MAKELONG(3, 3), "accepted input keeps caret");
      })
      .then([&] {
        // An unchanged model must not disturb selection or undo.
        v.accept = [](std::string t) {
          return t;
        };
        SendMessageW(field(), EM_SETSEL, 1, 3);
        paint();
        paint();
        require(selection() == MAKELONG(1, 3), "selection survives repaint");
        type('z');
        paint();
        require(v.text == "azcd" && SendMessageW(field(), EM_UNDO, 0, 0) && v.text == "abxcd", "undo survives repaint");
        v.text = "a";
        paint();
        require(shown() == L"a", "shorter model");
        auto end = selection();
        require(LOWORD(end) <= 1 && HIWORD(end) <= 1, "caret in range");
      })
      .then([&] {
        // A model that stores bare newlines equals the EDIT's CRLF text.
        v.multiline = true;
        v.text = "one";
        paint();
        v.accept = [](std::string t) {
          std::erase(t, '\r');
          return t;
        };
        SendMessageW(field(), EM_SETSEL, 3, 3);
        type('\r');
        paint();
        type('b');
        paint();
        require(v.text == "one\nb" && shown() == L"one\r\nb", "normalized newline");
      });
  s.run();
}
void keys() {
  Script s;
  auto& v = *s.view;
  s.then([&] {
     focusField();
     v.log.clear();
     press(field(), VK_ESCAPE);
     press(field(), VK_RETURN);
   })
      .then([&] {
        for (auto key : {"27", "13"}) {
          auto code = std::string(key);
          require(v.count("intercept:" + code) == 1 && v.count("down:" + code + "@1") == 1 &&
                      v.count("up:" + code + "@1") == 1,
                  "EDIT key " + code + " reaches the view once");
        }
        SendMessageW(field(), EM_SETSEL, 0, -1);
        v.consume = 'Q';
        press(field(), 'Q');
      })
      .then([&] {
        require(v.count("intercept:81") == 1 && !v.count("down:81@1") && v.text == "start",
                "consumed key is not typed");
        press(field(), 'W');
      })
      .then([&] {
        // The character depends on the active keyboard layout.
        require(!v.text.empty() && v.text != "start" && v.count("down:87@1") == 1, "other keys still type");
        // The IME owns this key.
        v.log.clear();
        press(field(), VK_PROCESSKEY);
      })
      .then([&] {
        require(!v.count("intercept:229") && !v.count("down:229@1"), "IME key stays with EDIT");
        v.log.clear();
        press(field(), VK_TAB);
      })
      .then([&] {
        require(v.count("intercept:9") == 1 && v.count("down:9@1") == 1, "Tab is not delivered twice");
      });
  s.run();
}
void alt() {
  Script s;
  auto& v = *s.view;
  constexpr LPARAM context = LPARAM(1) << 29;
  auto chord = [=](HWND h, unsigned key) {
    PostMessageW(h, WM_SYSKEYDOWN, key, 1 | context);
    PostMessageW(h, WM_SYSKEYUP, key, 1 | context | LPARAM(0xC0000000));
  };
  s.then([&] {
     v.edit = false;
     paint();
     v.consume = 'P';
     chord(host(), 'P');
   })
      .then([&] {
        require(v.count("intercept+alt:80") == 1 && !v.count("down+alt:80"), "Alt shortcut intercepted");
        v.consume = 'O';
        v.log.clear();
        // Not consumed: also routed as an ordinary key event.
        PostMessageW(host(), WM_SYSKEYDOWN, VK_LEFT, 1 | context);
        PostMessageW(host(), WM_SYSKEYDOWN, VK_F6, 1 | context);
      })
      .then([&] {
        require(v.count("intercept+alt:37") == 1 && v.count("down+alt:37") == 1 && v.count("down+alt:117") == 1,
                "Alt key event");
        v.log.clear();
        PostMessageW(host(), WM_SYSKEYDOWN, VK_MENU, 1 | context);
        PostMessageW(host(), WM_SYSKEYUP, VK_MENU, 1 | LPARAM(0xC0000000));
        // Leave any menu mode started by the bare Alt key.
        PostMessageW(host(), WM_CANCELMODE, 0, 0);
      })
      .then([&] {
        require(!v.count("down+alt:18") && !v.count("intercept+alt:18"), "bare Alt is a modifier change");
        v.edit = true;
        paint();
        focusField();
        v.log.clear();
        v.consume = 'P';
        chord(field(), 'P');
      })
      .then([&] {
        require(v.count("intercept+alt:80") == 1 && v.text == "start", "Alt shortcut in a text field");
      });
  s.run();
}
void pumpFor(DWORD duration) {
  bool done = false;
  auto stop = GetTickCount64() + duration;
  auto timer = SetTimer(nullptr, 0, USER_TIMER_MINIMUM, nullptr);
  MSG m{};
  while (!done && GetMessageW(&m, nullptr, 0, 0) > 0) {
    TranslateMessage(&m);
    DispatchMessageW(&m);
    done = GetTickCount64() >= stop;
  }
  KillTimer(nullptr, timer);
}
void loops() {
  Script s;
  int ticks = 0, posted = 0, afterBorrow = 0;
  Entity<int> model(s.app, 0);
  std::function<void()> repeat = [&] {
    if (++ticks < 1000)
      s.app.defer(
          [&] {
            repeat();
          },
          Tick(GetTickCount64() + 20));
  };
  std::jthread worker;
  s.then([&] {
     repeat();
     int before = ticks;
     worker = std::jthread([&, queue = s.app.token()] {
       Sleep(50);
       queue.lock()->post({}, [&] {
         ++posted;
       });
     });
     pumpFor(400);
     require(ticks - before >= 5, "timers run in a nested loop");
     require(posted == 1, "background completion runs in a nested loop");
   })
      .then([&] {
        // A dialog opened while an entity is borrowed must not run callbacks
        // that could touch the same entity. They resume when it is released.
        model.update(s.app, [&](int& value) {
          s.app.defer([&] {
            model.update(s.app, [](int& inner) {
              ++inner;
            });
            ++afterBorrow;
          });
          pumpFor(100);
          require(!afterBorrow, "no reentry while an entity is borrowed");
          value = 10;
        });
      })
      .then([&] {
        require(afterBorrow == 1, "deferred work resumes");
        model.read(s.app, [](int value) {
          require(value == 11, "entity value");
        });
      });
  s.run();
}
void utf8() {
  Script s;
  auto& v = *s.view;
  v.text = "one \xff two";
  v.heading = "title \xff";
  v.caption = "caf\xe9.txt";
  s.then([&] {
     std::array<wchar_t, 64> title{};
     GetWindowTextW(host(), title.data(), int(title.size()));
     require(std::wstring_view(title.data()) == L"title \xfffd", "title");
     // Publishes every name and value to accessibility clients.
     constexpr LPARAM uiaRoot = -25;
     require(SendMessageW(host(), WM_GETOBJECT, 0, uiaRoot) != 0, "accessibility provider");
     paint();
     focusField();
     require(shown() == L"one \xfffd two", "damaged text in an editor");
     // Repaints keep the caret and do not report a change.
     SendMessageW(field(), EM_SETSEL, 3, 3);
     paint();
     require(LOWORD(selection()) == 3 && v.text == "one \xff two", "damaged text is left alone");
     v.text = "\xc3";
     paint();
     require(shown() == L"\xfffd", "model update with damaged text");
   }).then([&] {
    SendMessageW(field(), EM_SETSEL, 1, 1);
    SendMessageW(field(), WM_CHAR, L'x', 1);
    require(v.text == "\xef\xbf\xbdx", "typing repairs the text");
  });
  s.run();
}
// Real modal loops need an interactive window. A private desktop keeps it away
// from the user's screen, pointer and focus.
void moving() {
  auto desk = CreateDesktopW((L"gpui-host-input-" + std::to_wstring(GetCurrentProcessId())).c_str(),
                             nullptr,
                             nullptr,
                             0,
                             GENERIC_ALL,
                             nullptr);
  require(desk != nullptr, "private desktop");
  std::exception_ptr failure;
  std::thread([&] {
    try {
      require(SetThreadDesktop(desk) != FALSE, "test desktop");
      Script s;
      int ticks = 0;
      bool finished = false;
      std::function<void()> repeat = [&] {
        if (finished)
          return;
        if (++ticks == 5) {
          finished = true;
          PostMessageW(host(), WM_KEYDOWN, VK_ESCAPE, 1);
        } else
          s.app.defer(
              [&] {
                repeat();
              },
              Tick(GetTickCount64() + 20));
      };
      s.then([&] {
        ShowWindow(host(), SW_SHOW);
        s.app.defer(
            [&] {
              repeat();
            },
            Tick(GetTickCount64() + 20));
        static bool expired;
        expired = false;
        auto guard = SetTimer(nullptr, 0, 2000, [](HWND, UINT, UINT_PTR id, DWORD) {
          expired = true;
          KillTimer(nullptr, id);
          PostMessageW(host(), WM_KEYDOWN, VK_ESCAPE, 1);
        });
        SendMessageW(host(), WM_SYSCOMMAND, SC_SIZE, 0);
        KillTimer(nullptr, guard);
        bool stalled = expired;
        finished = true;
        require(!stalled && ticks == 5, "timers run while resizing");
      });
      s.run();
    } catch (...) {
      failure = std::current_exception();
    }
  }).join();
  CloseDesktop(desk);
  if (failure)
    std::rethrow_exception(failure);
}
}  // namespace
int main(int argc, char** argv) try {
  const std::span args(argv, size_t(argc));
  const std::pair<std::string_view, void (*)()> sections[] = {{"border", border},
                                                              {"longtext", longtext},
                                                              {"sync", sync},
                                                              {"keys", keys},
                                                              {"alt", alt},
                                                              {"loops", loops},
                                                              {"moving", moving},
                                                              {"utf8", utf8}};
  if (argc == 2)
    for (auto [name, run] : sections)
      if (name == args[1]) {
        run();
        return 0;
      }
  return 2;
} catch (const std::exception& e) {
  std::cerr << "FAILED " << e.what() << "\n";
  return 1;
}
