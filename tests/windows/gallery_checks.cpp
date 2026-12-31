#include <span>

#include "../../examples/gallery_view.h"

using namespace gpui;
using namespace gallery_example;

int main(int argc, char** argv) try {
  const std::span<char* const> arguments(argv, static_cast<size_t>(argc));
  App app;
  auto view = std::make_shared<Gallery>(app);
  view->window.minimumWidth = 360;
  view->window.minimumHeight = 460;
  Mode mode = Mode::automatic;
  if (argc != 2)
    return 2;
  if (std::string_view(arguments[1]) == "--warp")
    mode = Mode::warp;
  else if (std::string_view(arguments[1]) == "--hardware")
    mode = Mode::hardware;
  else
    return 2;

  if (!view->jump("--gpui-action=3002") || view->page != 11 || view->jump("--gpui-action=99") ||
      !view->jump("--gpui-action=3001") || view->page != 12)
    throw std::runtime_error("jump action routing");
  view->choose(0);
  if (!view->key('J', true, false, false, Tick(1)) || view->page != 1 || !view->key('K', true, false, false, Tick(2)) ||
      !view->key('I', true, false, false, Tick(3)) || !view->inspectMode)
    throw std::runtime_error("gallery chords");
  view->inspectMode = false;
  view->files_received({""});
  view->load.wait();
  app.pump();
  if (!view->status.starts_with("Cannot load"))
    throw std::runtime_error("async image error");
  if (view->frames.size() != 2 || view->frames.front().duration != Tick(600) ||
      view->frames[0].image->bgra == view->frames[1].image->bgra)
    throw std::runtime_error("GIF palette or delay");
  // Keep the remote-style fixture offline. A superseded failure cannot
  // overwrite the successful result on the UI queue.
  auto original = view->frames;
  auto fixture = [](const std::string& uri, std::stop_token) {
    if (uri != "https://assets.invalid/tile.gif")
      return std::vector<unsigned char>{};
    return std::vector<unsigned char>{'G', 'I', 'F', '8', '9', 'a', 1, 0, 1, 0, 128, 0, 0, 1,  2, 3, 0, 0,
                                      0,   44,  0,   0,   0,   0,   1, 0, 1, 0, 0,   2, 2, 68, 1, 0, 59};
  };
  view->requestImage("missing", fixture);
  view->load.wait();
  view->requestImage("https://assets.invalid/tile.gif", fixture);
  view->load.wait();
  app.pump();
  if (view->page != 8 || view->frames.size() != 1 || view->frames.front().image->bgra.front() != 3 ||
      !view->status.empty())
    throw std::runtime_error("injected image reader");
  view->frames = std::move(original);
  for (unsigned i = 0; i < pages.size(); ++i) {
    view->choose(i);
    Frame frame;
    Recorder recorder;
    frame.present(*view, recorder, {680, 560, 1, {}, {}});
    auto data = render_bgra(recorder.last, 680, 560, 1, mode);
    if (data.size() != 680 * 560 * 4 || recorder.last.nodes.size() < 6)
      throw std::runtime_error(pages.at(i));
    if (i == 0) {
      if (recorder.last.nodes[6].bounds.y != recorder.last.nodes[7].bounds.y)
        throw std::runtime_error("wide grid");
      auto narrow = view->render(380, 600, 0);
      if (narrow.nodes[7].bounds.y <= narrow.nodes[6].bounds.y)
        throw std::runtime_error("stack");
    }
    if (i == 1) {
      view->event({Kind::activate}, 10);
      if (view->list.keys.size() != 80)
        throw std::runtime_error("tree collapse");
    }
    if (i == 2 || i == 8) {
      view->tick(Tick(1));
      view->tick(Tick(651));
      auto later = render_bgra(view->render(680, 560, 0), 680, 560, 1, mode);
      if (later == data)
        throw std::runtime_error("unchanged animation");
    }
    if (i == 6) {
      view->event({Kind::activate}, 14);
      auto pop = view->render(680, 560, 0);
      if (pop.hit(25, 165) != 15)
        throw std::runtime_error("popover order");
    }
    if (i == 7) {
      view->event({Kind::activate}, 18);
      auto initial = view->notification();
      view->event({Kind::activate}, 18);
      if (initial.empty() || view->notification() == initial)
        throw std::runtime_error("replace notification");
      view->event({Kind::notification_clicked}, 0);
      if (!view->notification().empty())
        throw std::runtime_error("notification cleanup");
    }
    if (i == 3) {
      view->event({Kind::down, 40, 40, "", Pointer::pen, 7}, 0);
      view->event({Kind::move, 72, 48, "", Pointer::pen, 7, .75f}, 0);
      auto moved = view->render(680, 560, 0);
      if (view->dragX == 0 || std::none_of(moved.nodes.begin(), moved.nodes.end(), [](auto& n) {
            return n.borderWidth == 7;
          }))
        throw std::runtime_error("pressure rendering");
      view->event({Kind::cancel}, 0);
      if ((view->dragX != 0) || (view->dragY != 0) || (view->pressure != 0))
        throw std::runtime_error("drag cancellation");
    }
    auto expectPage = [&](bool ok) {
      if (!ok)
        throw std::runtime_error(pages.at(i));
    };
    auto item = [](const Scene& scene, Id key) -> const Element& {
      for (auto& node : scene.nodes)
        if (node.id == key)
          return node;
      throw std::runtime_error("missing gallery control");
    };
    auto again = [&] {
      return view->render(680, 560, 0);
    };
    auto activate = [&](Id key) {
      view->event({Kind::activate}, key);
    };
    auto& nodes = recorder.last.nodes;
    if (i == 13) {
      expectPage(view->accessibility_action(41, AccessibleAction::setRange, 8));
      activate(45);
      activate(43);
      auto next = again();
      expectPage(item(next, 41).range->value == 8 && item(next, 45).selected.value() && item(next, 45).parent == 65 &&
                 item(next, 43).checked != item(recorder.last, 43).checked);
    } else if (i == 14) {
      activate(47);
      view->tick(Tick(1));
      view->tick(Tick(51));
      expectPage(view->motion.position > 0);
    } else if (i == 15) {
      auto article = std::find_if(nodes.begin(), nodes.end(), [](auto& n) {
        return n.text == "Article";
      });
      expectPage(article != nodes.end() && article->bounds.w > 370 && article->bounds.h > 190);
    } else if (i == 16) {
      expectPage(std::count_if(nodes.begin(), nodes.end(), [](auto& n) {
                   return bool(n.image);
                 }) == 5);
    } else if (i == 17) {
      activate(48);
      auto next = again();
      expectPage(view->previews.texture_bytes() == 3 * 96 * 96 * 4 && view->imageSet == 1);
    } else if (i == 18) {
      for (auto& job : view->pending)
        job.result.wait();
      view->tick(Tick(1));
      view->tick(Tick(1001));
      auto next = again();
      expectPage(std::count_if(next.nodes.begin(),
                               next.nodes.end(),
                               [](auto& n) {
                                 return n.text == "Ready";
                               }) == 2 &&
                 std::any_of(next.nodes.begin(), next.nodes.end(), [](auto& n) {
                   return n.text == "Image unavailable";
                 }));
    } else if (i == 19) {
      view->event({Kind::replace_text, 0, 0, "one\ntwo"}, 21);
      expectPage(item(again(), 21).text == "one\ntwo");
      activate(50);
      expectPage(item(again(), 21).text.empty() && item(again(), 20).text.empty());
    } else if (i == 20) {
      view->tick(Tick(1));
      view->tick(Tick(501));
      expectPage(std::count_if(nodes.begin(),
                               nodes.end(),
                               [](auto& n) {
                                 return n.shadowBlur > 0;
                               }) >= 7 &&
                 item(again(), 51).opacity > item(recorder.last, 51).opacity);
    } else if (i == 21) {
      auto size = view->typeSize;
      auto inverse = view->inverted;
      activate(52);
      activate(53);
      expectPage(view->typeSize != size && view->inverted != inverse);
    } else if (i == 22) {
      activate(54);
      expectPage(again().nodes.size() < nodes.size());
    } else if (i == 23)
      expectPage(item(recorder.last, 58).text == "Open positioned window");
    else if (i == 24)
      expectPage(view->hit_control(70, 130) == WindowControl::caption);
    std::cout << pages.at(i) << " rendered\n";
  }
  return 0;
} catch (const std::exception& error) {
  std::cerr << error.what() << "\n";
  return 1;
}
