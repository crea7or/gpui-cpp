#include <gpui/key_dispatch.h>
#include <gpui/shortcut_scope.h>

#include "suite.h"
namespace g4 {
struct Editor : KeyDispatch {
  std::string typed;
  std::vector<Id> actions;
  std::vector<bool> changes;
  Editor() {
    focused(1);
    context = "edit";
    bindings.bind(context, {{'A'}, {'B'}}, 7);
    insert = [this](auto s) {
      typed += s;
    };
    invoke = [this](Id id) {
      actions.push_back(id);
    };
    pendingChanged = [this](bool active) {
      changes.push_back(active);
    };
  }
  bool type(unsigned key, std::string text, int when = 0) {
    Event e{Kind::key_down};
    e.code = key;
    e.text = std::move(text);
    return send(e, Tick(when));
  }
};
PORT(381) {
  Editor e;
  e.type('A', "a");
  e.focused(2);
  e.type('A', "a");
  e.focused(0);
  REQUIRE(e.changes == std::vector<bool>{true, false, true, false} && e.typed.empty());
}
PORT(385) {
  ModifierDispatcher d;
  std::vector<unsigned> keys;
  d.observe = [&](auto v) {
    keys.push_back(v);
  };
  d.bindings.bind("", {{shiftKeyCode}, {controlKeyCode}}, 1);
  d.modifiers(1);
  d.modifiers(0);
  d.modifiers(2);
  REQUIRE(d.modifiers(0) && keys == std::vector<unsigned>{shiftKeyCode, controlKeyCode});

  Editor e;
  e.bindings.bind("edit", {{shiftKeyCode}, {'A'}}, 8);
  e.type(shiftKeyCode, "");
  REQUIRE(e.bindings.pending());
  e.type('A', "a");
  REQUIRE(e.actions == std::vector<Id>{8});
}
PORT(392) {
  ModifierDispatcher d;
  d.bindings.bind("", {{shiftKeyCode}}, 1);
  d.modifiers(1);
  REQUIRE(!d.keyboard);
  REQUIRE(d.modifiers(0) && d.keyboard);

  Editor e;
  e.type(shiftKeyCode, "");
  REQUIRE(e.keyboard);
}
PORT(393) {
  Editor e;
  e.prefersText = []() {
    return true;
  };
  e.type('A', "a");
  REQUIRE(!e.bindings.pending() && e.typed == "a");
}
PORT(394) {
  Editor e;
  bool prefer = false;
  e.prefersText = [&] {
    return prefer;
  };
  e.intercept = [&](auto&) {
    prefer = true;
    return false;
  };
  e.type('A', "a");
  REQUIRE(e.typed == "a" && !e.bindings.pending());
}
PORT(395) {
  Editor e;
  e.prefersText = []() {
    return true;
  };
  e.intercept = [](auto&) {
    return true;
  };
  e.type('A', "a");
  REQUIRE(e.typed.empty() && e.actions.empty() && !e.bindings.pending());
}
PORT(396) {
  Editor e;
  e.type('A', "a");
  e.intercept = [](auto& k) {
    return k.code == shiftKeyCode;
  };
  e.type(shiftKeyCode, "");
  REQUIRE(e.bindings.pending());
  e.type('B', "b");
  REQUIRE(e.actions == std::vector<Id>{7} && e.typed.empty());
}
PORT(397) {
  Editor e;
  e.type('A', "a");
  e.expire(Tick(999));
  REQUIRE(e.typed.empty());
  e.expire(Tick(1000));
  e.expire(Tick(2000));
  REQUIRE(e.typed == "a" && !e.bindings.pending());
}
PORT(401) {
  Editor e;
  e.type('A', "a");
  auto owner = std::make_shared<int>();
  e.pause(owner, Tick(1));
  e.type('C', "c", 2500);
  REQUIRE(e.typed == "ac" && !e.bindings.pending());
}
PORT(403) {
  Editor e;
  e.type('A', "a");
  auto owner = std::make_shared<int>();
  e.pause(owner, Tick(100));
  e.expire(Tick(3000));
  REQUIRE(e.typed.empty());
  owner.reset();
  e.expire(Tick(3100));
  REQUIRE(e.typed.empty());
  e.expire(Tick(4000));
  REQUIRE(e.typed == "a");
}
PORT(407) {
  Editor ime;
  ime.bindings.bind("edit", {{'X'}}, 6);
  for (auto ch : {"ø", "å"}) {
    Event e{Kind::key_down};
    e.code = 'X';
    e.preference = InputPreference::characters;
    e.text = ch;
    ime.send(e, {});
  }
  for (int i = 0; i < 3; ++i)
    ime.type('X', "");
  REQUIRE(ime.typed == "øå" && ime.actions == std::vector<Id>{6, 6, 6});

  Editor e;
  Event input{Kind::key_down, 0, 0, "あ"};
  input.preference = InputPreference::characters;
  input.code = 'A';
  e.send(input, {});
  REQUIRE(e.typed == "あ" && e.actions.empty());
}
PORT(408) {
  Editor input;
  input.type('A', "a");
  REQUIRE(input.typed.empty() && input.actions.empty());
  input.type('B', "b");
  REQUIRE(input.actions == std::vector<Id>{7} && input.typed.empty());

  Editor e;
  e.type('A', "a");
  e.type('B', "b");
  REQUIRE(e.changes == std::vector<bool>{true, false} && e.actions.size() == 1);
}
PORT(432) {
  Editor input;
  input.bindings.bind("edit", {{'A'}, {'B'}}, 0);
  REQUIRE(ShortcutQuery(input.bindings, "edit", {{'A'}}).longer.empty());
  input.type('A', "a");
  REQUIRE(input.actions.empty());

  Editor e;
  e.bindings.bind("edit", {{'A'}, {'B'}}, 0);
  e.type('A', "å");
  REQUIRE(!e.bindings.pending() && e.typed == "å");
}
PORT(472) {
  Editor menu;
  menu.bindings.bind("menu", {{'Z'}}, 9);
  for (auto tag : {"edit", "menu", "other"})
    REQUIRE((!menu.bindings.available(tag, {}, 9).empty()) == (std::string_view(tag) == "menu"));

  Editor e;
  e.type('A', "a");
  e.focused(2);
  e.context = "menu";
  e.bindings.bind("menu", {{'A'}}, 11);
  e.type('A', "a");
  REQUIRE(e.actions == std::vector<Id>{11});
}
}  // namespace g4
