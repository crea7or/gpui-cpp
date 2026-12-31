#include <gpui/shortcut_scope.h>

#include "suite.h"
namespace g4 {
PORT(375) {
  ModifierTap m;
  m.update(1);
  m.update(3);
  m.update(1);
  REQUIRE(!m.update(0));
}
struct Bindings : Keymap {
  void add(std::string tag, Id action, int priority = 0, Id target = 0, unsigned second = 0) {
    bind(tag, second ? std::vector<Stroke>{{'K'}, {second}} : std::vector<Stroke>{{'K'}}, action);
    bindings.back().priority = priority;
    bindings.back().disables = target;
  }
  std::vector<Id> ids(std::string tag, Id action = 0) {
    std::vector<Id> result;
    Stroke s{'K'};
    for (auto i : available(tag, std::span(&s, 1), action))
      result.push_back(bindings[i].action);
    return result;
  }
};
PORT(376) {
  Bindings index;
  for (int i = 1; i <= 8; ++i)
    index.add("editor", i);
  for (Id i = 1; i <= 8; ++i)
    REQUIRE(index.ids("editor", i) == std::vector<Id>{i});
  REQUIRE(index.ids("editor", 9).empty());

  Bindings b;
  b.add("editor", 1);
  REQUIRE(b.ids("editor", 2).empty() && b.ids("editor", 1).size() == 1);
}
PORT(377) {
  Bindings b;
  b.add("editor", 1);
  b.add("editor && insert", 0, 1, 1);
  REQUIRE(b.ids("editor insert", 1).empty());
}
PORT(378) {
  Bindings b;
  b.add("editor", 1);
  b.add("editor && insert", 0, 1, 1);
  REQUIRE(b.ids("editor", 1).size() == 1);
}
PORT(379) {
  Bindings b;
  b.add("picker", 1);
  b.add("picker", 0);
  b.add("picker", 1, 1);
  REQUIRE(b.ids("picker") == std::vector<Id>{1});
}
PORT(382) {
  ModifierDispatcher d;
  int intercepted = 0, runs = 0;
  d.bindings.bind("", {{shiftKeyCode}}, 1);
  d.intercept = [&](auto& e) {
    intercepted += e.code == shiftKeyCode;
    return false;
  };
  d.invoke = [&](Id) {
    ++runs;
  };
  d.modifiers(1);
  REQUIRE(!runs && !intercepted);
  d.modifiers(0);
  REQUIRE(intercepted == 1 && runs == 1);

  ModifierTap m;
  m.update(1);
  REQUIRE(m.update(0) == 1u && !m.update(0));
}
PORT(383) {
  ModifierDispatcher d;
  std::vector<unsigned> seen;
  d.observe = [&](auto key) {
    seen.push_back(key);
  };
  d.modifiers(4);
  REQUIRE(seen.empty());
  d.modifiers(0);
  REQUIRE(seen == std::vector<unsigned>{18});

  ModifierTap m;
  m.update(4);
  REQUIRE(m.update(0) == 4u);
}
PORT(384) {
  ModifierTap m;
  m.update(1);
  REQUIRE(!m.update(0, false, true));
}
PORT(386) {
  ModifierTap m;
  m.update(1);
  m.input({Kind::key_down});
  REQUIRE(!m.update(0));
}
PORT(387) {
  ModifierTap m;
  m.update(1);
  m.input({Kind::down});
  REQUIRE(!m.update(0));
  m.update(2);
  REQUIRE(!m.update(0, true));
}
PORT(388) {
  ModifierTap m;
  m.update(1);
  m.input({Kind::move});
  REQUIRE(m.update(0) == 1u);
  m.update(1);
  m.input({Kind::move}, true);
  REQUIRE(!m.update(0));
}
PORT(389) {
  ModifierDispatcher d;
  int n = 0;
  d.observe = [&](auto) {
    ++n;
  };
  for (int phase = 0; phase < 2; ++phase) {
    d.modifiers(2);
    d.drag();
    d.modifiers(0);
    REQUIRE(!d.keyboard && !n);
  }

  ModifierTap m;
  m.update(2);
  m.input({Kind::cancel});
  REQUIRE(!m.update(0));
}
PORT(390) {
  ModifierTap m;
  m.update(1, true);
  REQUIRE(!m.update(0));
}
PORT(391) {
  ModifierDispatcher d;
  int n = 0;
  d.observe = [&](auto) {
    ++n;
  };
  d.activate(false);
  d.modifiers(1);
  d.activate(true);
  d.modifiers(0);
  d.modifiers(1);
  d.activate(false);
  d.activate(true);
  d.modifiers(0);
  REQUIRE(!n);
  d.modifiers(1);
  d.modifiers(0);
  REQUIRE(n == 1);

  ModifierTap m;
  m.update(1);
  m.cancel();
  REQUIRE(!m.update(0));
}
PORT(410) {
  Bindings b;
  b.add("editor", 2);
  b.add("pane", 1);
  REQUIRE(b.ids("pane>editor") == std::vector<Id>{2, 1});
}
PORT(415) {
  Bindings b;
  b.add("editor", 1, 3);
  b.add("editor", 2);
  b.add("editor", 0, 2);
  REQUIRE(b.ids("editor") == std::vector<Id>{1});
  b.add("editor", 0, 4);
  REQUIRE(b.ids("editor").empty());
}
PORT(416) {
  Bindings b;
  b.add("editor", 1);
  b.add("pane", 0);
  REQUIRE(b.ids("editor") == std::vector<Id>{1});
}
PORT(417) {
  Bindings b;
  b.add("pane", 1);
  b.add("editor", 0);
  REQUIRE(b.ids("pane>editor").empty());
}
PORT(422) {
  Bindings b;
  b.add("pane", 1);
  b.add("editor", 2);
  REQUIRE(b.ids("pane>editor", 1) == std::vector<Id>{1});
}
PORT(423) {
  Bindings q;
  q.add("editor", 1);
  q.add("editor", 2);
  q.add("", 0, 1, 1);
  REQUIRE(q.ids("editor") == std::vector<Id>{2});

  Bindings b;
  b.add("editor", 1);
  b.add("", 0, 1, 1);
  REQUIRE(b.ids("editor").empty());
}
PORT(424) {
  Bindings q;
  q.add("editor", 1);
  q.add("editor && locked", 0, 1, 1);
  REQUIRE(q.ids("editor locked", 1).empty() &&
          !ContextTerm::parse("editor && locked").covers(ContextTerm::parse("editor")));

  Bindings b;
  b.add("editor", 1);
  b.add("editor && locked", 0, 1, 1);
  REQUIRE(b.ids("editor", 1).size() == 1);
}
PORT(425) {
  REQUIRE(ContextTerm::parse("editor").covers(ContextTerm::parse("locked && editor")));

  Bindings b;
  b.add("editor && locked", 1);
  b.add("editor", 0, 1, 1);
  REQUIRE(b.ids("editor locked", 1).empty());
}
PORT(426) {
  Bindings b;
  b.add("pane", 2, 3);
  b.add("editor", 1);
  REQUIRE(b.ids("pane>editor") == std::vector<Id>{2, 1});
}
PORT(427) {
  Bindings b;
  b.add("e", 1, 0, 0, 'A');
  b.add("e", 2, 0, 0, 'B');
  b.add("e", 0, 0, 0, 'A');
  REQUIRE(b.ids("e") == std::vector<Id>{2});
}
PORT(428) {
  Bindings b;
  b.add("e", 1, 0, 0, 'A');
  b.add("e", 2, 0, 0, 'A');
  b.add("e", 0, 1, 2, 'A');
  REQUIRE(b.ids("e") == std::vector<Id>{1});
}
PORT(429) {
  Bindings b;
  b.add("e", 1, 1, 0, 'A');
  b.add("e", 0);
  REQUIRE(b.ids("e") == std::vector<Id>{1});
}
PORT(430) {
  Bindings b;
  b.add("e", 1, 0, 0, 'A');
  b.add("e && locked", 0);
  REQUIRE(b.ids("e locked").empty() && b.ids("e").size() == 1);
}
PORT(431) {
  Bindings b;
  b.add("p", 1, 0, 0, 'A');
  b.add("e", 0);
  REQUIRE(b.ids("p>e").empty());
}
PORT(840) {
  ModifierDispatcher d;
  d.bindings.bind("", {{shiftKeyCode}, {controlKeyCode}}, 1);
  int n = 0;
  d.invoke = [&](Id) {
    ++n;
  };
  d.modifiers(1);
  d.modifiers(0);
  d.expire(Tick(1001));
  REQUIRE(!d.bindings.pending() && !n);
  d.modifiers(1);
  d.modifiers(0, Tick(1200));
  d.modifiers(2);
  d.modifiers(0, Tick(1300));
  REQUIRE(n == 1 && !d.bindings.pending());

  Keymap k;
  k.bind("e", {{shiftKeyCode}, {controlKeyCode}}, 2);
  k.press("e", {shiftKeyCode}, {});
  REQUIRE(!k.press("e", {controlKeyCode}, Tick(1000)));
  REQUIRE(k.press("e", {shiftKeyCode}, Tick(1100)) == 0 && k.press("e", {controlKeyCode}, Tick(1101)) == 2);
}
PORT(841) {
  ModifierDispatcher d;
  d.bindings.bind("", {{shiftKeyCode}, {controlKeyCode}}, 1);
  int n = 0;
  d.invoke = [&](Id) {
    ++n;
  };
  d.modifiers(1);
  d.modifiers(0);
  d.modifiers(2);
  d.modifiers(0, Tick(999));
  REQUIRE(n == 1 && !d.bindings.pending());

  Keymap k;
  k.bind("e", {{shiftKeyCode}, {controlKeyCode}}, 2);
  k.press("e", {shiftKeyCode}, {});
  REQUIRE(k.press("e", {controlKeyCode}, Tick(999)) == 2);
}
}  // namespace g4
