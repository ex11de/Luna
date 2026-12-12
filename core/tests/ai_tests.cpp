// SPDX-License-Identifier: AGPL-3.0-only
// Binds, bind engine and AI assistant tests. Called from core_tests.cpp.
#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "lumen/ai/ai_settings.hpp"
#include "lumen/ai/plan.hpp"
#include "lumen/ai/provider.hpp"
#include "lumen/ai/secret_store.hpp"
#include "lumen/ai/session.hpp"
#include "lumen/ai/system_prompt.hpp"
#include "lumen/ai/tools.hpp"
#include "lumen/bind_engine.hpp"
#include "lumen/client.hpp"
#include "lumen/binds.hpp"
#include "lumen/config.hpp"
#include "lumen/log.hpp"
#include "lumen/module_manager.hpp"

using namespace lumen;
using namespace lumen::ai;
namespace fs = std::filesystem;

static int* g_checks = nullptr;
static int* g_failed = nullptr;

#define CHECK(cond)                                                              \
  do {                                                                           \
    ++*g_checks;                                                                 \
    if (!(cond)) {                                                               \
      ++*g_failed;                                                               \
      std::fprintf(stderr, "  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);     \
    }                                                                            \
  } while (0)

namespace {

json::Value J(const char* text) {
  auto v = json::Value::parse(text);
  if (!v) {
    std::fprintf(stderr, "test bug: bad JSON literal: %s\n", text);
    std::abort();
  }
  return *v;
}

struct World {
  EventBus bus;
  ModuleManager mm{bus};
  BindManager binds{mm};
  Module* zoom;
  Module* fps;
  World() {
    zoom = mm.emplace<Module>("zoom", "Zoom", Category::Utility, "Smooth zoom");
    zoom->addFloat("level", "Zoom level", 4.f, 1.5f, 10.f, 0.1f);
    zoom->addBool("smooth", "Smooth zoom", true);
    zoom->addKey("key", "Zoom key", 35);
    fps = mm.emplace<Module>("fps", "FPS", Category::Hud, "FPS counter");
    fps->addColor("color", "Text color", Color::rgba(255, 255, 255));
    fps->addFloat("scale", "Scale", 1.f, 0.5f, 3.f, 0.05f);
  }
};

Bind makeBind(const std::string& name, KeyCode key, std::vector<BindAction> actions) {
  Bind b;
  b.name = name;
  b.key = key;
  b.actions = std::move(actions);
  return b;
}
BindAction chat(const std::string& t) { BindAction a; a.type = ActionType::Chat; a.text = t; return a; }
BindAction toggle(const std::string& m, ToggleMode mode = ToggleMode::Toggle) {
  BindAction a; a.type = ActionType::ToggleModule; a.module = m; a.mode = mode; return a;
}
BindAction wait(int ms) { BindAction a; a.type = ActionType::Delay; a.delayMs = ms; return a; }

struct TempDir {
  fs::path path;
  TempDir() {
    static int n = 0;
    path = fs::temp_directory_path() / ("lumen_ai_test_" + std::to_string(::getpid()) + "_" + std::to_string(n++));
    fs::remove_all(path);
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

void silent(LogLevel, const char*, const char*) {}

}  // namespace

// ------------------------------------------------------------------ binds ----

static void testBinds() {
  std::puts("binds: model");
  World w;
  int changes = 0;
  w.binds.setChangeListener([&] { ++changes; });
  Bind added;
  CHECK(w.binds.add(makeBind("Fly", 35, {chat("/fly")}), &added).empty() && added.id == "b1");
  CHECK(w.binds.add(makeBind("Zoom on", 36, {toggle("zoom", ToggleMode::On)})).empty());
  CHECK(w.binds.all().size() == 2 && w.binds.all()[1].id == "b2" && changes == 2);
  CHECK(w.binds.remove("b1") && !w.binds.remove("b1") && changes == 3);
  CHECK(w.binds.add(makeBind("Third", 37, {chat("hi")}), &added).empty() && added.id == "b3");  // ids are never reused

  CHECK(w.binds.find("b2") && w.binds.find("zoom ON") && w.binds.find("  Zoom on ") && !w.binds.find("nope"));
  CHECK(w.binds.find("Zoom on")->id == "b2");

  auto err = [&](const Bind& b, bool modules = true, const std::string& ignore = {}) { return w.binds.validate(b, modules, ignore); };
  const Bind ok = makeBind("Ok", 40, {chat("x")});
  CHECK(err(ok).empty());
  CHECK(!err(makeBind("", 40, {chat("x")})).empty() && !err(makeBind("   ", 40, {chat("x")})).empty());
  CHECK(!err(makeBind(std::string(33, 'a'), 40, {chat("x")})).empty() && err(makeBind(std::string(32, 'a'), 40, {chat("x")})).empty());
  CHECK(!err(makeBind("a\nb", 40, {chat("x")})).empty());
  CHECK(!err(makeBind("K", kNoKey, {chat("x")})).empty() && !err(makeBind("K", -7, {chat("x")})).empty());
  CHECK(!err(makeBind("K", 40, {})).empty());
  CHECK(!err(makeBind("K", 40, std::vector<BindAction>(17, chat("x")))).empty() && err(makeBind("K", 40, std::vector<BindAction>(16, chat("x")))).empty());
  CHECK(!err(makeBind("K", 40, {chat("")})).empty() && !err(makeBind("K", 40, {chat("  ")})).empty());
  CHECK(!err(makeBind("K", 40, {chat(std::string(257, 'a'))})).empty() && err(makeBind("K", 40, {chat(std::string(256, 'a'))})).empty());
  CHECK(!err(makeBind("K", 40, {chat("line1\nline2")})).empty());
  CHECK(!err(makeBind("K", 40, {toggle("nope")})).empty() && err(makeBind("K", 40, {toggle("nope")}), false).empty());
  CHECK(!err(makeBind("K", 40, {toggle("")}), false).empty());
  CHECK(!err(makeBind("K", 40, {wait(-1)})).empty() && !err(makeBind("K", 40, {wait(10001)})).empty() && err(makeBind("K", 40, {wait(10000)})).empty());
  CHECK(!err(makeBind("K", 40, {wait(10000), wait(10000), wait(10000), wait(1)})).empty());  // 30001 ms in total
  CHECK(err(makeBind("K", 40, {wait(10000), wait(10000), wait(10000)})).empty());
  CHECK(!err(makeBind("ZOOM ON", 40, {chat("x")})).empty());              // names are case-insensitive
  CHECK(err(makeBind("ZOOM ON", 40, {chat("x")}), true, "b2").empty());   // replacing b2 may reuse its name
  CHECK(!err(makeBind("ZOOM ON", 40, {chat("x")}), true, "b3").empty());  // ...but ignoring another bind does not help
  CHECK(err(makeBind("Fly", 40, {chat("x")})).empty());                   // b1 "Fly" was removed: the name is free again

  World many;
  for (int i = 0; i < 64; ++i) CHECK(many.binds.add(makeBind("n" + std::to_string(i), 40, {chat("x")})).empty());
  CHECK(!many.binds.add(makeBind("one more", 40, {chat("x")})).empty());

  std::puts("binds: json");
  World a;
  a.binds.add(makeBind("All kinds", mouseButton(1), {chat("/home"), wait(250), toggle("zoom", ToggleMode::Off), toggle("fps"), toggle("zoom", ToggleMode::On)}));
  a.binds.add(makeBind("Wheel", kWheelUp, {chat("hello")}));
  a.binds.remove("b2");
  const json::Value saved = a.binds.toJson();
  World b;
  b.binds.fromJson(*json::Value::parse(saved.dump(2)));
  CHECK(b.binds.all().size() == 1 && b.binds.all()[0] == a.binds.all()[0] && b.binds.skippedOnLoad() == 0);
  CHECK(b.binds.toJson() == saved);
  CHECK(b.binds.add(makeBind("Next", 40, {chat("x")}), &added).empty() && added.id == "b3");  // next_id survives a reload

  World h;  // hostile / damaged data: bad entries are skipped, good ones are kept
  h.binds.fromJson(J(R"({"next_id":1,"binds":[
      {"id":"b1","name":"good","key":"G","actions":[{"type":"chat","text":"hi"}]},
      {"id":"b2","name":"bad type","key":"G","actions":[{"type":"explode"}]},
      {"id":"b3","name":"bad key","key":"NOPE","actions":[{"type":"chat","text":"hi"}]},
      {"id":"b1","name":"dup id","key":"H","actions":[{"type":"chat","text":"hi"}]},
      {"id":"x9","name":"bad id","key":"H","actions":[{"type":"chat","text":"hi"}]},
      {"id":"b4","name":"GOOD","key":"H","actions":[{"type":"chat","text":"dup name"}]},
      {"id":"b5","name":"no actions","key":"H"},
      {"id":"b6","name":"bad mode","key":"H","actions":[{"type":"toggle_module","module":"zoom","mode":"sideways"}]},
      {"id":"b7","name":"missing module is fine","key":"H","actions":[{"type":"toggle_module","module":"gone"}]},
      {"id":"b8","name":"bad delay","key":"H","actions":[{"type":"delay","ms":99999}]},
      5, null, "str"]})"));
  CHECK(h.binds.all().size() == 2 && h.binds.find("good") && h.binds.find("missing module is fine"));
  CHECK(h.binds.skippedOnLoad() == 11);
  CHECK(h.binds.add(makeBind("fresh", 40, {chat("x")}), &added).empty() && added.id == "b8");  // above every id seen
  h.binds.fromJson(json::Value());
  CHECK(h.binds.all().empty());

  CHECK(describeBind(a.binds.all()[0], &a.mm) ==
        "\"All kinds\" on Mouse2: run \"/home\" -> wait 250 ms -> turn off Zoom -> toggle FPS -> turn on Zoom");
  CHECK(describeBind(makeBind("S", 35, {chat("hello")})) == "\"S\" on G: say \"hello\"");
}

static void testBindEngine() {
  std::puts("binds: engine");
  setLogSink(silent);
  World w;
  std::vector<std::string> said;
  BindEngine engine(w.bus, w.mm, w.binds);
  engine.setChatSink([&](const std::string& t) { said.push_back(t); });
  w.binds.add(makeBind("Chain", 35, {chat("/home"), wait(500), toggle("zoom", ToggleMode::On), chat("done")}));

  auto press = [&](KeyCode k, bool down = true, bool repeat = false, bool cancelled = false) {
    KeyEvent e{.key = k, .down = down, .repeat = repeat, .cancelled = cancelled};
    w.bus.dispatch(e);
  };
  auto tick = [&](float dt) { w.bus.emit(TickEvent{.dt = dt}); };

  press(35);
  CHECK((said == std::vector<std::string>{"/home"}) && engine.runningCount() == 1 && !w.zoom->enabled());
  press(35);                                    // pressed again while running: ignored
  tick(0.3f);
  CHECK(said.size() == 1 && !w.zoom->enabled());
  tick(0.3f);                                   // 600 ms passed: the rest of the chain runs
  CHECK((said == std::vector<std::string>{"/home", "done"}) && w.zoom->enabled() && engine.runningCount() == 0);
  press(35);                                    // finished: can start again
  CHECK(said.size() == 3 && engine.runningCount() == 1);
  tick(1.f);
  CHECK(engine.runningCount() == 0);

  said.clear();
  press(35, false);                             // key up
  press(35, true, true);                        // auto-repeat
  press(35, true, false, true);                 // already handled by someone else (e.g. the menu key capture)
  press(99);                                    // other key
  CHECK(said.empty() && engine.runningCount() == 0);
  bool blocked = true;
  engine.setBlockedPredicate([&] { return blocked; });
  press(35);
  CHECK(said.empty() && engine.runningCount() == 0);
  blocked = false;
  press(35);
  CHECK(said.size() == 1);
  tick(1.f);

  // toggle modes
  World t;
  BindEngine te(t.bus, t.mm, t.binds);
  t.binds.add(makeBind("t", 40, {toggle("zoom")}));
  t.binds.add(makeBind("off", 41, {toggle("zoom", ToggleMode::Off)}));
  auto key = [&](KeyCode k) { KeyEvent e{.key = k, .down = true}; t.bus.dispatch(e); };
  key(40);
  CHECK(t.zoom->enabled());
  key(40);
  CHECK(!t.zoom->enabled());
  key(40);
  key(41);
  CHECK(!t.zoom->enabled());

  // a missing module is skipped, the chain continues; no sink is fine
  World m;
  BindEngine me(m.bus, m.mm, m.binds);
  m.binds.fromJson(J(R"({"binds":[{"id":"b1","name":"x","key":"G","actions":[{"type":"toggle_module","module":"gone"},{"type":"toggle_module","module":"zoom","mode":"on"},{"type":"chat","text":"nobody listens"}]}]})"));
  KeyEvent g{.key = 35, .down = true};
  m.bus.dispatch(g);
  CHECK(m.zoom->enabled() && me.runningCount() == 0);

  // a bind deleted while its chain waits ends quietly
  World d;
  std::vector<std::string> dsaid;
  BindEngine de(d.bus, d.mm, d.binds);
  de.setChatSink([&](const std::string& s) { dsaid.push_back(s); });
  d.binds.add(makeBind("temp", 40, {wait(100), chat("late")}));
  CHECK(de.trigger("temp") && de.runningCount() == 1);
  d.binds.remove("temp");
  d.bus.emit(TickEvent{.dt = 1.f});
  CHECK(dsaid.empty() && de.runningCount() == 0);
  CHECK(!de.trigger("temp") && !de.trigger("nope"));

  // concurrency limit, two binds on one key, wheel keys
  World c;
  BindEngine ce(c.bus, c.mm, c.binds);
  for (int i = 0; i < 9; ++i) c.binds.add(makeBind("w" + std::to_string(i), 50 + i, {wait(5000)}));
  int started = 0;
  for (int i = 0; i < 9; ++i) started += ce.trigger("w" + std::to_string(i)) ? 1 : 0;
  CHECK(started == static_cast<int>(BindEngine::kMaxConcurrentRuns) && ce.runningCount() == 8);

  World two;
  std::vector<std::string> tsaid;
  BindEngine twoe(two.bus, two.mm, two.binds);
  twoe.setChatSink([&](const std::string& s) { tsaid.push_back(s); });
  two.binds.add(makeBind("one", kWheelUp, {chat("1")}));
  two.binds.add(makeBind("two", kWheelUp, {chat("2")}));
  KeyEvent wheel{.key = kWheelUp, .down = true};
  two.bus.dispatch(wheel);
  CHECK((tsaid == std::vector<std::string>{"1", "2"}));

  // destroying the engine unsubscribes it
  World gone;
  const std::size_t before = gone.bus.subscriberCount<KeyEvent>();
  { BindEngine temp(gone.bus, gone.mm, gone.binds); CHECK(gone.bus.subscriberCount<KeyEvent>() == before + 1); }
  CHECK(gone.bus.subscriberCount<KeyEvent>() == before);
  setLogSink(nullptr);
}

// --------------------------------------------------------- tools and plans ----

static ToolResult run(World& w, AiPlan& plan, const char* tool, const char* input) {
  ToolContext ctx{w.mm, w.binds, plan};
  return executeTool(ctx, tool, J(input));
}

static void testToolsAndPlans() {
  std::puts("ai: tools");
  const auto& defs = toolDefinitions();
  std::set<std::string> names;
  for (const ToolDef& d : defs) {
    names.insert(d.name);
    CHECK(!d.description.empty() && d.inputSchema["type"].str() == "object" && json::Value::parse(d.inputSchema.dump()).has_value());
  }
  CHECK((names == std::set<std::string>{"get_client_state", "list_binds", "propose_changes", "propose_bind", "propose_remove_bind"}));
  for (const ToolDef& d : defs) CHECK(d.mutating == (d.name.rfind("propose_", 0) == 0));

  World w;
  AiPlan plan;
  ToolResult r = run(w, plan, "get_client_state", "{}");
  auto list = *json::Value::parse(r.content);
  CHECK(!r.isError && list["modules"].size() == 2 && list["modules"].at(0)["id"].str() == "zoom" && !list["modules"].at(0).contains("settings"));
  r = run(w, plan, "get_client_state", R"({"module":"zoom"})");
  auto detail = *json::Value::parse(r.content);
  CHECK(!r.isError && detail["settings"].size() == 3 && detail["settings"].at(0)["id"].str() == "level" && detail["settings"].at(0)["max"].asDouble() == 10.0);
  CHECK(run(w, plan, "get_client_state", R"({"module":"nope"})").isError);
  CHECK(run(w, plan, "get_client_state", "[]").isError && run(w, plan, "nope_tool", "{}").isError);

  // propose_changes
  r = run(w, plan, "propose_changes",
          R"({"title":"Zoom up","changes":[{"path":"zoom.level","value":99},{"path":"zoom.smooth","value":true},{"path":"fps.enabled","value":true},
              {"path":"fps.color","value":"#ff0000"},{"path":"nope.x","value":1},{"path":"zoom.level"},{"path":"zoom.smooth","value":"yes"}]})");
  auto out = *json::Value::parse(r.content);
  CHECK(!r.isError && out["status"].str() == "proposed_not_applied" && out["note"].str().find("PROPOSED") != std::string::npos);
  CHECK(out["accepted"].size() == 3 && out["unchanged_already_set"].size() == 1 && out["rejected"].size() == 3);
  CHECK(out["accepted"].at(0)["path"].str() == "zoom.level" && out["accepted"].at(0)["to"].asDouble() == 10.0);  // clamped
  CHECK(out["accepted"].at(0)["from"].asDouble() == 4.0 && out["unchanged_already_set"].at(0).str() == "zoom.smooth");
  CHECK(plan.operations.size() == 4 && plan.title == "Zoom up");
  CHECK(w.zoom->findSetting("level")->asFloat() == 4.f && !w.fps->enabled());  // proposing changed nothing

  r = run(w, plan, "propose_changes", R"({"changes":[{"path":"zoom.level","value":7}]})");
  out = *json::Value::parse(r.content);
  CHECK(out["accepted"].at(0)["from"].asDouble() == 4.0 && out["accepted"].at(0)["to"].asDouble() == 7.0);  // later call wins
  CHECK(plan.operations.size() == 4);  // replaced, not stacked
  CHECK(run(w, plan, "propose_changes", R"({"changes":[]})").isError && run(w, plan, "propose_changes", "{}").isError);
  std::string big = R"({"changes":[)";
  for (int i = 0; i < 51; ++i) big += std::string(i ? "," : "") + R"({"path":"zoom.level","value":5})";
  CHECK(run(w, plan, "propose_changes", (big + "]}").c_str()).isError);

  std::puts("ai: plan preview / apply / undo");
  PlanExecutor ex(w.mm, w.binds);
  PlanPreview pv = ex.preview(plan);
  CHECK(pv.hasChanges && pv.errors.empty());
  CHECK(pv.lines.size() == 3);
  CHECK(pv.lines[0] == "Zoom > Zoom level: 4.0 -> 7.0");
  CHECK(pv.lines[1] == "FPS: turn on" && pv.lines[2] == "FPS > Text color: #ffffff -> #ff0000");
  CHECK(w.zoom->findSetting("level")->asFloat() == 4.f);  // preview is pure
  std::string error;
  CHECK(ex.apply(plan, &error) && error.empty());
  CHECK(w.zoom->findSetting("level")->asFloat() == 7.f && w.fps->enabled() && w.fps->findSetting("color")->asColor() == Color::rgba(255, 0, 0));
  CHECK(ex.canUndo() && ex.undoTitle() == "Zoom up" && ex.historySize() == 1);
  CHECK(ex.undo() && w.zoom->findSetting("level")->asFloat() == 4.f && !w.fps->enabled() && w.fps->findSetting("color")->asColor() == Color::rgba(255, 255, 255));
  CHECK(!ex.canUndo() && !ex.undo());

  AiPlan broken;
  broken.operations.push_back({"zoom.level", 9});
  broken.operations.push_back({"zoom.nope", 1});
  CHECK(!ex.apply(broken, &error) && error.find("zoom.nope") != std::string::npos);
  CHECK(w.zoom->findSetting("level")->asFloat() == 4.f && !ex.canUndo());  // nothing changed, nothing to undo
  CHECK(!ex.preview(broken).errors.empty());
  AiPlan nothing;
  CHECK(!ex.preview(nothing).hasChanges && ex.apply(nothing) && ex.historySize() == 1);

  for (int i = 0; i < 12; ++i) {  // history is bounded
    AiPlan p;
    p.operations.push_back({"zoom.level", static_cast<double>(2 + i % 2 * 3 + i * 0.01)});
    ex.apply(p);
  }
  CHECK(ex.historySize() == PlanExecutor::kMaxHistory);

  std::puts("ai: bind tools");
  World b;
  AiPlan bp;
  b.binds.add(makeBind("Existing", 40, {chat("x")}));
  r = run(b, bp, "propose_bind", R"({"name":"Home","key":"G","actions":[{"type":"chat","text":"/home"},{"type":"delay","ms":300},{"type":"toggle_module","module":"zoom","mode":"on"}]})");
  CHECK(!r.isError && json::Value::parse(r.content)->operator[]("bind").str().find("run \"/home\"") != std::string::npos);
  CHECK(bp.bindEdits.size() == 1 && bp.bindEdits[0].bind.key == 35 && bp.bindEdits[0].bind.actions.size() == 3);
  CHECK(b.binds.all().size() == 1);  // still only proposed
  const char* badBinds[] = {
      R"({"name":"X","key":"BOGUS","actions":[{"type":"chat","text":"a"}]})",           // unknown key
      R"({"name":"X","key":"None","actions":[{"type":"chat","text":"a"}]})",            // no key
      R"({"name":"X","key":"G","actions":[]})",                                         // no actions
      R"({"name":"X","key":"G","actions":[{"type":"explode"}]})",                       // unknown action
      R"({"name":"X","key":"G","actions":[{"type":"toggle_module","module":"nope"}]})", // unknown module
      R"({"name":"X","key":"G","actions":[{"type":"toggle_module","module":"zoom","mode":"x"}]})",
      R"({"name":"X","key":"G","actions":[{"type":"delay"}]})",                         // delay without ms
      R"({"name":"X","key":"G","actions":[{"type":"delay","ms":20000}]})",
      R"({"name":"home","key":"H","actions":[{"type":"chat","text":"a"}]})",           // clashes with the pending "Home"
      R"({"name":"Existing","key":"H","actions":[{"type":"chat","text":"a"}]})",       // clashes with an existing bind
  };
  for (const char* in : badBinds) {
    const ToolResult br = run(b, bp, "propose_bind", in);
    if (!br.isError) std::fprintf(stderr, "  (accepted bad bind: %s)\n", in);
    CHECK(br.isError);
  }
  CHECK(run(b, bp, "propose_bind", badBinds[9]).content.find("propose_remove_bind") != std::string::npos);
  CHECK(bp.bindEdits.size() == 1);

  CHECK(!run(b, bp, "propose_remove_bind", R"({"bind":"Existing"})").isError && bp.bindEdits.size() == 2);
  CHECK(run(b, bp, "propose_remove_bind", R"({"bind":"b1"})").isError);  // already proposed
  CHECK(run(b, bp, "propose_remove_bind", R"({"bind":"ghost"})").isError && run(b, bp, "propose_remove_bind", "{}").isError);
  r = run(b, bp, "propose_bind", R"({"name":"existing","key":"H","actions":[{"type":"chat","text":"replaced"}]})");  // removal is pending: reuse allowed
  CHECK(!r.isError && bp.bindEdits.size() == 3);
  CHECK(!run(b, bp, "propose_remove_bind", R"({"bind":"Home"})").isError && bp.bindEdits.size() == 2);  // drops the pending add
  auto pending = *json::Value::parse(run(b, bp, "list_binds", "{}").content);
  CHECK(pending["binds"].size() == 1 && pending["pending_proposals"].size() == 2);

  PlanExecutor bx(b.mm, b.binds);
  bp.title = "Binds";
  pv = bx.preview(bp);
  CHECK(pv.lines.size() == 2 && pv.lines[0].rfind("Remove bind: ", 0) == 0 && pv.lines[1].rfind("Add bind: ", 0) == 0);
  CHECK(bx.apply(bp) && b.binds.all().size() == 1 && b.binds.all()[0].name == "existing" && b.binds.all()[0].id == "b2");
  CHECK(bx.undo() && b.binds.all().size() == 1 && b.binds.all()[0].name == "Existing" && b.binds.all()[0].id == "b1");  // exactly as before

  // a failing bind edit rolls back everything, including settings and earlier bind edits
  World f;
  PlanExecutor fx(f.mm, f.binds);
  AiPlan fp;
  fp.operations.push_back({"zoom.level", 8});
  BindEdit e1, e2;
  e1.bind = makeBind("same", 40, {chat("a")});
  e2.bind = makeBind("same", 41, {chat("b")});  // second one clashes with the first
  fp.bindEdits = {e1, e2};
  CHECK(!fx.apply(fp, &error) && error.find("already exists") != std::string::npos);
  CHECK(f.binds.all().empty() && f.zoom->findSetting("level")->asFloat() == 4.f && !fx.canUndo());
  BindEdit gone;
  gone.kind = BindEdit::Kind::Remove;
  gone.bind.id = "b77";
  AiPlan gp;
  gp.bindEdits = {gone};
  CHECK(!fx.apply(gp, &error) && !fx.preview(gp).errors.empty());

  World lim;
  AiPlan lp;
  for (int i = 0; i < 10; ++i)
    CHECK(!run(lim, lp, "propose_bind", ("{\"name\":\"n" + std::to_string(i) + "\",\"key\":\"G\",\"actions\":[{\"type\":\"chat\",\"text\":\"x\"}]}").c_str()).isError);
  CHECK(run(lim, lp, "propose_bind", R"({"name":"n10","key":"G","actions":[{"type":"chat","text":"x"}]})").isError);

  CHECK(buildSystemPrompt(w.mm).find("- zoom: Zoom [Utility] - Smooth zoom") != std::string::npos);
  CHECK(buildSystemPrompt(w.mm).find("never ask for it") != std::string::npos || buildSystemPrompt(w.mm).find("must never ask for it") != std::string::npos);
}

// --------------------------------------------------------------- provider ----

static void testProvider() {
  std::puts("ai: provider wire formats");
  std::vector<AiMessage> history;
  AiMessage u;
  u.role = AiMessage::Role::User;
  u.text = "make zoom stronger";
  AiMessage a;
  a.role = AiMessage::Role::Assistant;
  a.text = "Let me look.";
  a.calls.push_back({"call_1", "get_client_state", J(R"({"module":"zoom"})")});
  AiMessage r;
  r.role = AiMessage::Role::ToolResults;
  r.results.push_back({"call_1", "{\"ok\":true}", false});
  r.results.push_back({"call_x", "bad", true});
  AiMessage empty;
  empty.role = AiMessage::Role::Assistant;
  history = {u, a, r, empty};
  const std::string key = "sk-test-KEY-123456";
  const std::string system = "SYSTEM RULES";

  ProviderConfig ac;
  ac.kind = ProviderKind::Anthropic;
  ac.model = "claude-haiku-5-5";
  HttpRequest req = buildRequest(ac, key, system, history, toolDefinitions());
  CHECK(req.url == "https://api.anthropic.com/v1/messages");
  bool hasKey = false, hasVersion = false;
  for (auto& h : req.headers) {
    if (h.first == "x-api-key" && h.second == key) hasKey = true;
    if (h.first == "anthropic-version" && h.second == "2023-06-01") hasVersion = true;
  }
  CHECK(hasKey && hasVersion && req.body.find(key) == std::string::npos);  // the key is a header only
  auto body = *json::Value::parse(req.body);
  CHECK(body["model"].str() == "claude-haiku-5-5" && body["max_tokens"].asInt() == 1024 && body["system"].str() == system);
  CHECK(body["tools"].size() == 5 && body["tools"].at(0)["name"].str() == "get_client_state" && body["tools"].at(0)["input_schema"]["type"].str() == "object");
  const json::Value& msgs = body["messages"];
  CHECK(msgs.size() == 4 && msgs.at(0)["role"].str() == "user" && msgs.at(0)["content"].str() == "make zoom stronger");
  CHECK(msgs.at(1)["role"].str() == "assistant" && msgs.at(1)["content"].at(0)["type"].str() == "text");
  CHECK(msgs.at(1)["content"].at(1)["type"].str() == "tool_use" && msgs.at(1)["content"].at(1)["id"].str() == "call_1" && msgs.at(1)["content"].at(1)["input"]["module"].str() == "zoom");
  CHECK(msgs.at(2)["role"].str() == "user" && msgs.at(2)["content"].at(0)["type"].str() == "tool_result" && msgs.at(2)["content"].at(0)["tool_use_id"].str() == "call_1");
  CHECK(!msgs.at(2)["content"].at(0).contains("is_error") && msgs.at(2)["content"].at(1)["is_error"].asBool());
  CHECK(msgs.at(3)["content"].at(0)["text"].str() == "(no answer)");  // never an empty assistant turn

  ac.baseUrl = "https://proxy.example.com/";
  CHECK(buildRequest(ac, key, system, history, {}).url == "https://proxy.example.com/v1/messages");

  ProviderConfig oc;
  oc.kind = ProviderKind::OpenAiCompatible;
  oc.model = "gpt-4o-mini";
  oc.maxTokens = 500;
  req = buildRequest(oc, key, system, history, toolDefinitions());
  CHECK(req.url == "https://api.openai.com/v1/chat/completions");
  bool bearer = false;
  for (auto& h : req.headers) bearer = bearer || (h.first == "authorization" && h.second == "Bearer " + key);
  CHECK(bearer && req.body.find(key) == std::string::npos);
  body = *json::Value::parse(req.body);
  CHECK(body["max_tokens"].asInt() == 500 && body["tools"].at(0)["type"].str() == "function" && body["tools"].at(0)["function"]["parameters"]["type"].str() == "object");
  const json::Value& om = body["messages"];
  CHECK(om.at(0)["role"].str() == "system" && om.at(0)["content"].str() == system && om.at(1)["role"].str() == "user");
  CHECK(om.at(2)["role"].str() == "assistant" && om.at(2)["content"].str() == "Let me look." && om.at(2)["tool_calls"].at(0)["id"].str() == "call_1");
  CHECK(json::Value::parse(om.at(2)["tool_calls"].at(0)["function"]["arguments"].str())->operator[]("module").str() == "zoom");  // arguments are a JSON string
  CHECK(om.at(3)["role"].str() == "tool" && om.at(3)["tool_call_id"].str() == "call_1" && om.at(4)["role"].str() == "tool");  // one message per result
  CHECK(om.at(5)["role"].str() == "assistant" && om.at(5)["content"].isNull());

  CHECK(validateBaseUrl("https://api.example.com/v1").empty() && validateBaseUrl("https://x.y").empty());
  for (const char* bad : {"", "http://api.example.com", "https://", "ftp://x", "https://user:pw@host.com", "https://ho st.com",
                          "https://host.com/?key=1", "https://host.com/#frag", "https://host.com/\x01"})
    CHECK(!validateBaseUrl(bad).empty());
  CHECK(!validateBaseUrl("https://" + std::string(200, 'a')).empty());
  CHECK(std::string(providerName(ProviderKind::Anthropic)) == "Anthropic" && defaultModel(ProviderKind::Anthropic) == "claude-haiku-5-5");

  std::puts("ai: provider responses");
  auto resp = [](int status, const std::string& body, const std::string& err = {}) { HttpResponse x; x.status = status; x.body = body; x.error = err; return x; };
  ModelReply m = parseResponse(ProviderKind::Anthropic,
      resp(200, R"({"content":[{"type":"text","text":"Hello"},{"type":"text","text":"again"},{"type":"tool_use","id":"t1","name":"list_binds","input":{"a":1}}],"stop_reason":"tool_use"})"));
  CHECK(m.ok && m.text == "Hello\nagain" && m.calls.size() == 1 && m.calls[0].id == "t1" && m.calls[0].input["a"].asInt() == 1 && !m.truncated);
  CHECK(parseResponse(ProviderKind::Anthropic, resp(200, R"({"content":[{"type":"text","text":"cut"}],"stop_reason":"max_tokens"})")).truncated);
  CHECK(parseResponse(ProviderKind::Anthropic, resp(200, R"({"content":[]})")).ok);
  m = parseResponse(ProviderKind::Anthropic, resp(401, R"({"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"}})"));
  CHECK(!m.ok && m.error.find("rejected") != std::string::npos && m.error.find("invalid x-api-key") != std::string::npos);
  CHECK(parseResponse(ProviderKind::Anthropic, resp(429, "{}")).error.find("Rate limit") != std::string::npos);
  CHECK(parseResponse(ProviderKind::Anthropic, resp(503, "not json")).error.find("provider has a problem") != std::string::npos);
  CHECK(parseResponse(ProviderKind::Anthropic, resp(0, "", "timeout")).error == "Network problem: timeout");
  CHECK(!parseResponse(ProviderKind::Anthropic, resp(200, "<html>")).ok && !parseResponse(ProviderKind::Anthropic, resp(200, "[1]")).ok);
  CHECK(!parseResponse(ProviderKind::Anthropic, resp(200, R"({"type":"error","error":{"message":"overloaded"}})")).ok);

  m = parseResponse(ProviderKind::OpenAiCompatible,
      resp(200, R"({"choices":[{"message":{"content":"Hi","tool_calls":[{"id":"c9","type":"function","function":{"name":"propose_changes","arguments":"{\"changes\":[]}"}}]},"finish_reason":"tool_calls"}]})"));
  CHECK(m.ok && m.text == "Hi" && m.calls.size() == 1 && m.calls[0].id == "c9" && m.calls[0].input["changes"].isArray());
  m = parseResponse(ProviderKind::OpenAiCompatible, resp(200, R"({"choices":[{"message":{"content":null,"tool_calls":[{"id":"c1","function":{"name":"x","arguments":"{oops"}}]},"finish_reason":"length"}]})"));
  CHECK(m.ok && m.truncated && m.calls[0].input.isNull());  // the tool will answer "arguments must be an object"
  CHECK(!parseResponse(ProviderKind::OpenAiCompatible, resp(200, R"({"choices":[]})")).ok);
  CHECK(parseResponse(ProviderKind::OpenAiCompatible, resp(400, R"({"error":{"message":"model not found"}})")).error.find("model not found") != std::string::npos);
}

// ---------------------------------------------------------------- session ----

namespace {

struct FakeTransport : HttpTransport {
  std::vector<HttpRequest> requests;
  std::vector<HttpResponse> script;
  std::size_t next = 0;
  bool deferred = false;
  std::vector<std::function<void(HttpResponse)>> held;
  void post(const HttpRequest& r, std::function<void(HttpResponse)> done) override {
    requests.push_back(r);
    if (deferred) {
      held.push_back(std::move(done));
      return;
    }
    done(next < script.size() ? script[next++] : HttpResponse{500, "", ""});
  }
};

HttpResponse okBody(const json::Value& v) {
  HttpResponse r;
  r.status = 200;
  r.body = v.dump();
  return r;
}
HttpResponse textReply(const std::string& text) {
  json::Value block = json::Value::object();
  block["type"] = "text";
  block["text"] = text;
  json::Value content = json::Value::array();
  content.push(block);
  json::Value root = json::Value::object();
  root["content"] = content;
  root["stop_reason"] = "end_turn";
  return okBody(root);
}
HttpResponse toolReply(const std::string& id, const std::string& name, const char* input, const std::string& text = {}) {
  json::Value content = json::Value::array();
  if (!text.empty()) {
    json::Value t = json::Value::object();
    t["type"] = "text";
    t["text"] = text;
    content.push(t);
  }
  json::Value u = json::Value::object();
  u["type"] = "tool_use";
  u["id"] = id;
  u["name"] = name;
  u["input"] = J(input);
  content.push(u);
  json::Value root = json::Value::object();
  root["content"] = content;
  root["stop_reason"] = "tool_use";
  return okBody(root);
}

void drain(AiSession& s) {
  for (int i = 0; i < 50 && s.busy(); ++i) s.pump();
}

ProviderConfig anthropicConfig() {
  ProviderConfig c;
  c.kind = ProviderKind::Anthropic;
  c.model = "claude-haiku-5-5";
  return c;
}

json::Value bodyOf(const HttpRequest& r) { return *json::Value::parse(r.body); }

}  // namespace

static void testSession() {
  std::puts("ai: session");
  const std::string key = "sk-ant-SECRET-0123456789";

  {  // plain answer
    World w;
    FakeTransport t;
    AiSession s(w.mm, w.binds, t);
    CHECK(!s.configured() && !s.send("hello") && s.lastError().find("API key") != std::string::npos);
    s.configure(anthropicConfig(), key);
    CHECK(s.configured() && !s.send("") && !s.send("   \n ") && !s.send(std::string(2001, 'x')));
    t.script = {textReply("Hi there")};
    CHECK(s.send("  hello  ") && s.busy());
    CHECK(!s.send("second") && s.lastError() == "Wait for the answer first.");
    drain(s);
    CHECK(!s.busy() && s.lines().size() == 2 && s.lines()[0].kind == AiChatLine::Kind::User && s.lines()[0].text == "hello");
    CHECK(s.lines()[1].kind == AiChatLine::Kind::Assistant && s.lines()[1].text == "Hi there" && !s.hasPendingPlan());
    CHECK(t.requests.size() == 1 && bodyOf(t.requests[0])["messages"].at(0)["content"].str() == "hello");
    CHECK(bodyOf(t.requests[0])["system"].str().find("- zoom: Zoom") != std::string::npos);
    s.configure(anthropicConfig(), "");
    CHECK(!s.configured());
    ProviderConfig badUrl = anthropicConfig();
    badUrl.baseUrl = "http://insecure.example.com";
    s.configure(badUrl, key);
    CHECK(!s.configured());
  }

  {  // tool loop -> proposal -> confirm -> undo
    World w;
    FakeTransport t;
    AiSession s(w.mm, w.binds, t);
    s.configure(anthropicConfig(), key);
    t.script = {toolReply("t1", "get_client_state", R"({"module":"zoom"})", "Checking zoom."),
                toolReply("t2", "propose_changes", R"({"title":"Zoom up","changes":[{"path":"zoom.level","value":6.5},{"path":"fps.enabled","value":true}]})"),
                textReply("I proposed a stronger zoom and the FPS counter. Please confirm.")};
    CHECK(s.send("make zoom stronger and show fps"));
    drain(s);
    CHECK(!s.busy() && t.requests.size() == 3 && s.hasPendingPlan() && s.pendingTitle() == "Zoom up");
    CHECK(w.zoom->findSetting("level")->asFloat() == 4.f && !w.fps->enabled());  // nothing applied yet
    PlanPreview pv = s.preview();
    CHECK(pv.lines.size() == 2 && pv.lines[0] == "Zoom > Zoom level: 4.0 -> 6.5");

    const json::Value msgs = bodyOf(t.requests[2])["messages"];  // what the model saw on the third call
    CHECK(msgs.size() == 5);
    CHECK(msgs.at(0)["role"].str() == "user" && msgs.at(1)["role"].str() == "assistant" && msgs.at(2)["role"].str() == "user");
    CHECK(msgs.at(1)["content"].at(0)["type"].str() == "text" && msgs.at(1)["content"].at(1)["type"].str() == "tool_use" && msgs.at(1)["content"].at(1)["id"].str() == "t1");
    CHECK(msgs.at(2)["content"].at(0)["type"].str() == "tool_result" && msgs.at(2)["content"].at(0)["tool_use_id"].str() == "t1");
    CHECK(msgs.at(2)["content"].at(0)["content"].str().find("\"settings\"") != std::string::npos);
    CHECK(msgs.at(3)["content"].at(0)["id"].str() == "t2" && msgs.at(4)["content"].at(0)["tool_use_id"].str() == "t2");
    CHECK(msgs.at(4)["content"].at(0)["content"].str().find("proposed_not_applied") != std::string::npos);

    CHECK(s.applyPending() && !s.hasPendingPlan() && s.canUndo());
    CHECK(w.zoom->findSetting("level")->asFloat() == 6.5f && w.fps->enabled());
    CHECK(s.lines().back().kind == AiChatLine::Kind::Notice && s.lines().back().text == "Applied: Zoom up");
    CHECK(!s.applyPending());  // nothing pending any more
    CHECK(s.undo() && !s.canUndo() && w.zoom->findSetting("level")->asFloat() == 4.f && !w.fps->enabled());
    CHECK(s.lines().back().text == "Undone: Zoom up");

    t.script = {textReply("ok")};
    t.next = 0;
    CHECK(s.send("thanks"));
    drain(s);
    const json::Value last = bodyOf(t.requests.back())["messages"];
    CHECK(last.at(last.size() - 1)["content"].str().rfind("(The user undid the last applied proposal.) ", 0) == 0);  // the model learns what happened
  }

  {  // a new message discards an unanswered proposal
    World w;
    FakeTransport t;
    AiSession s(w.mm, w.binds, t);
    s.configure(anthropicConfig(), key);
    t.script = {toolReply("t1", "propose_changes", R"({"changes":[{"path":"fps.enabled","value":true}]})"), textReply("done")};
    s.send("show fps");
    drain(s);
    CHECK(s.hasPendingPlan());
    t.script = {textReply("fine")};
    t.next = 0;
    s.send("never mind");
    CHECK(!s.hasPendingPlan() && !w.fps->enabled());
    bool noticed = false;
    for (auto& l : s.lines()) noticed = noticed || l.text == "The previous proposal was discarded.";
    CHECK(noticed);
    drain(s);
    const json::Value last = bodyOf(t.requests.back())["messages"];
    CHECK(last.at(last.size() - 1)["content"].str().rfind("(The user ignored", 0) == 0);
    s.discardPending();  // nothing pending: harmless
    CHECK(!s.hasPendingPlan());
  }

  {  // binds through the assistant
    World w;
    FakeTransport t;
    AiSession s(w.mm, w.binds, t);
    s.configure(anthropicConfig(), key);
    t.script = {toolReply("t1", "propose_bind", R"({"name":"Quick zoom","key":"C","actions":[{"type":"toggle_module","module":"zoom","mode":"toggle"}]})"), textReply("Bind proposed.")};
    s.send("bind C to zoom");
    drain(s);
    CHECK(s.hasPendingPlan() && s.preview().lines.size() == 1 && w.binds.all().empty());
    CHECK(s.applyPending() && w.binds.all().size() == 1 && w.binds.all()[0].key == *keyFromName("c"));
    CHECK(s.undo() && w.binds.all().empty());
    s.discardPending();
  }

  {  // transport error leaves no half-finished turn behind
    World w;
    FakeTransport t;
    AiSession s(w.mm, w.binds, t);
    s.configure(anthropicConfig(), key);
    HttpResponse down;
    down.error = "timeout";
    t.script = {toolReply("t1", "get_client_state", "{}"), down, textReply("recovered")};
    s.send("hello");
    drain(s);
    CHECK(!s.busy() && s.lines().back().kind == AiChatLine::Kind::Error && s.lines().back().text == "Network problem: timeout");
    CHECK(!s.hasPendingPlan());
    s.send("retry");
    drain(s);
    CHECK(bodyOf(t.requests.back())["messages"].size() == 1);  // history was rolled back to a clean state
    CHECK(s.lines().back().text == "recovered");
  }

  {  // the key never reaches the chat, even if the provider echoes it
    World w;
    FakeTransport t;
    AiSession s(w.mm, w.binds, t);
    s.configure(anthropicConfig(), key);
    HttpResponse bad;
    bad.status = 401;
    bad.body = std::string(R"({"type":"error","error":{"message":"invalid key )") + key + R"( supplied"}})";
    t.script = {bad};
    s.send("hello");
    drain(s);
    const std::string shown = s.lines().back().text;
    CHECK(shown.find(key) == std::string::npos && shown.find("[hidden]") != std::string::npos && shown.find("rejected") != std::string::npos);
    for (const AiChatLine& l : s.lines()) CHECK(l.text.find(key) == std::string::npos);
  }

  {  // step limit
    World w;
    FakeTransport t;
    AiSession s(w.mm, w.binds, t);
    s.configure(anthropicConfig(), key);
    for (int i = 0; i < 12; ++i) t.script.push_back(toolReply("t" + std::to_string(i), "get_client_state", "{}"));
    s.send("loop forever");
    drain(s);
    CHECK(!s.busy() && t.requests.size() == static_cast<std::size_t>(AiSession::kMaxModelCalls));
    CHECK(s.lines().back().text == "Stopped: the assistant used too many steps.");
    t.script = {textReply("fine")};
    t.next = 0;
    s.send("ok now");
    drain(s);
    const json::Value msgs = bodyOf(t.requests.back())["messages"];  // roles must keep alternating
    bool alternating = true;
    for (std::size_t i = 1; i < msgs.size(); ++i) alternating = alternating && msgs.at(i)["role"].str() != msgs.at(i - 1)["role"].str();
    CHECK(alternating && s.lines().back().text == "fine");
  }

  {  // unknown tool and bad arguments are reported to the model, the turn goes on
    World w;
    FakeTransport t;
    AiSession s(w.mm, w.binds, t);
    s.configure(anthropicConfig(), key);
    t.script = {toolReply("t1", "format_disk", "{}"), textReply("sorry")};
    s.send("hi");
    drain(s);
    const json::Value msgs = bodyOf(t.requests[1])["messages"];
    CHECK(msgs.at(2)["content"].at(0)["is_error"].asBool() && msgs.at(2)["content"].at(0)["content"].str().find("unknown tool") != std::string::npos);
    CHECK(s.lines().back().text == "sorry");
  }

  {  // cancel: a late answer is ignored
    World w;
    FakeTransport t;
    t.deferred = true;
    AiSession s(w.mm, w.binds, t);
    s.configure(anthropicConfig(), key);
    s.send("hello");
    CHECK(s.busy());
    s.cancel();
    CHECK(!s.busy() && s.lines().back().text == "Cancelled.");
    const std::size_t lines = s.lines().size();
    t.held[0](textReply("too late"));
    s.pump();
    CHECK(s.lines().size() == lines && !s.busy());
    s.cancel();  // not busy: no-op
    t.deferred = false;
    t.script = {textReply("fresh")};
    s.send("again");
    drain(s);
    CHECK(bodyOf(t.requests.back())["messages"].size() == 1 && s.lines().back().text == "fresh");
    s.clearChat();
    CHECK(s.lines().empty());
  }

  {  // the session may die while a request is in flight; the answer arrives later from another thread
    World w;
    FakeTransport t;
    t.deferred = true;
    {
      AiSession s(w.mm, w.binds, t);
      s.configure(anthropicConfig(), key);
      s.send("hello");
    }
    std::thread late([&] { t.held[0](textReply("nobody is listening")); });
    late.join();
    CHECK(true);  // no crash, no sanitizer report

    FakeTransport t2;
    t2.deferred = true;
    AiSession s2(w.mm, w.binds, t2);
    s2.configure(anthropicConfig(), key);
    s2.send("hello");
    std::thread arrive([&] { t2.held[0](textReply("from a worker thread")); });
    arrive.join();
    drain(s2);
    CHECK(s2.lines().back().text == "from a worker thread");
  }

  {  // OpenAI-compatible, end to end
    World w;
    FakeTransport t;
    AiSession s(w.mm, w.binds, t);
    ProviderConfig oc;
    oc.kind = ProviderKind::OpenAiCompatible;
    oc.model = "gpt-4o-mini";
    s.configure(oc, key);
    auto openai = [](const char* json) { HttpResponse r; r.status = 200; r.body = json; return r; };
    t.script = {openai(R"({"choices":[{"message":{"content":null,"tool_calls":[{"id":"c1","type":"function","function":{"name":"propose_changes","arguments":"{\"changes\":[{\"path\":\"zoom.level\",\"value\":9}]}"}}]},"finish_reason":"tool_calls"}]})"),
                openai(R"({"choices":[{"message":{"content":"Proposed."},"finish_reason":"stop"}]})")};
    s.send("zoom 9");
    drain(s);
    CHECK(s.hasPendingPlan() && s.lines().back().text == "Proposed.");
    const json::Value msgs = bodyOf(t.requests[1])["messages"];
    CHECK(msgs.at(0)["role"].str() == "system" && msgs.at(3)["role"].str() == "tool" && msgs.at(3)["tool_call_id"].str() == "c1");
    CHECK(s.applyPending() && w.zoom->findSetting("level")->asFloat() == 9.f);
  }

  std::puts("ai: history trimming");
  std::vector<AiMessage> h;
  for (int turn = 0; turn < 5; ++turn) {
    AiMessage u1; u1.role = AiMessage::Role::User; u1.text = "u" + std::to_string(turn);
    AiMessage a1; a1.role = AiMessage::Role::Assistant; a1.calls.push_back({"c", "x", json::Value::object()});
    AiMessage r1; r1.role = AiMessage::Role::ToolResults; r1.results.push_back({"c", "r", false});
    h.push_back(u1); h.push_back(a1); h.push_back(r1);
  }
  trimHistory(h, 7);
  CHECK(h.size() == 6 && h.front().role == AiMessage::Role::User && h.front().text == "u3");  // whole turns only
  std::vector<AiMessage> one(h.begin(), h.begin() + 3);
  trimHistory(one, 1);
  CHECK(one.size() == 3);  // a single turn is never split
  std::vector<AiMessage> none;
  trimHistory(none, 5);
  CHECK(none.empty());
}

// ------------------------------------------------------ secrets / settings ----

namespace {

// Test cipher: not secure, but authenticated (a tag byte) and clearly not the identity.
struct TestCipher : Cipher {
  bool refuse = false;
  bool encrypt(const std::vector<std::uint8_t>& plain, std::vector<std::uint8_t>& out) override {
    if (refuse) return false;
    out.clear();
    std::uint8_t tag = 0;
    for (std::uint8_t b : plain) {
      out.push_back(static_cast<std::uint8_t>(b ^ 0x5A));
      tag = static_cast<std::uint8_t>(tag + b);
    }
    out.push_back(tag);
    return true;
  }
  bool decrypt(const std::vector<std::uint8_t>& in, std::vector<std::uint8_t>& plain) override {
    if (refuse || in.size() < 2) return false;
    plain.clear();
    std::uint8_t tag = 0;
    for (std::size_t i = 0; i + 1 < in.size(); ++i) {
      plain.push_back(static_cast<std::uint8_t>(in[i] ^ 0x5A));
      tag = static_cast<std::uint8_t>(tag + plain.back());
    }
    return tag == in.back();
  }
};

std::string slurp(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

}  // namespace

static void testSecretsAndSettings() {
  std::puts("ai: secret store");
  TempDir tmp;
  TestCipher cipher;
  SecretStore store(tmp.path / "secrets", cipher);
  const std::string key = "sk-ant-api03-VERYSECRET-abcdef";
  CHECK(!store.has("api_key") && !store.load("api_key"));
  CHECK(store.save("api_key", key) && store.has("api_key"));
  CHECK(store.load("api_key") == key);
  const std::string raw = slurp(tmp.path / "secrets" / "api_key.sec");
  CHECK(raw.rfind("LSEC", 0) == 0 && raw.find("VERYSECRET") == std::string::npos && raw.find(key) == std::string::npos);
  const auto perms = fs::status(tmp.path / "secrets" / "api_key.sec").permissions();
  CHECK(perms == (fs::perms::owner_read | fs::perms::owner_write));  // 0600
  CHECK(store.save("api_key", "second-value") && store.load("api_key") == "second-value");  // overwrite
  CHECK(!fs::exists(tmp.path / "secrets" / "api_key.sec.tmp"));

  CHECK(!store.save("Bad Name", "x") && !store.save("../x", "x") && !store.save("k", "") && !store.save("k", std::string(4097, 'x')));
  CHECK(!store.load("../etc") && !store.remove("Bad Name"));

  std::string damaged = slurp(tmp.path / "secrets" / "api_key.sec");
  damaged[8] ^= 0x01;  // flip a bit inside the ciphertext
  { std::ofstream(tmp.path / "secrets" / "api_key.sec", std::ios::binary | std::ios::trunc) << damaged; }
  CHECK(!store.load("api_key"));                                         // tampering is detected, not returned as garbage
  { std::ofstream(tmp.path / "secrets" / "api_key.sec", std::ios::binary | std::ios::trunc) << "XXXXnot ours"; }
  CHECK(!store.load("api_key"));
  { std::ofstream(tmp.path / "secrets" / "api_key.sec", std::ios::binary | std::ios::trunc) << ""; }
  CHECK(!store.load("api_key"));

  cipher.refuse = true;  // e.g. the Keystore key was lost
  CHECK(!store.save("other", "x") && !fs::exists(tmp.path / "secrets" / "other.sec"));
  cipher.refuse = false;
  CHECK(store.save("api_key", key) && store.remove("api_key") && !store.has("api_key") && !store.remove("api_key"));

  CHECK(redactSecret("a KEY b KEY", "KEY-") == "a KEY b KEY");  // not present: unchanged
  CHECK(redactSecret("x sk-12345 y sk-12345", "sk-12345") == "x [hidden] y [hidden]");
  CHECK(redactSecret("abc", "ab") == "abc" && redactSecret("abc", "") == "abc");  // too short to be a key: left alone

  std::puts("ai: settings");
  AiSettings s;
  CHECK(s.provider == ProviderKind::Anthropic && s.model == "claude-haiku-5-5" && s.toConfig().maxTokens == 1024);
  s.setProvider(ProviderKind::OpenAiCompatible);
  CHECK(s.model == "gpt-4o-mini" && s.baseUrl.empty());
  s.model = "my-custom-model";
  s.baseUrl = "https://llm.example.com/v1";
  s.setProvider(ProviderKind::Anthropic);
  CHECK(s.model == "my-custom-model" && s.baseUrl.empty());  // a custom model is kept, the endpoint is not
  s.maxTokens = 2048;
  AiSettings back;
  back.fromJson(*json::Value::parse(s.toJson().dump()));
  CHECK(back.model == "my-custom-model" && back.maxTokens == 2048 && back.provider == ProviderKind::Anthropic);
  AiSettings hostile;
  hostile.fromJson(J(R"({"provider":"openai_compatible","model":"bad model name","base_url":"http://evil.example.com","max_tokens":999999})"));
  CHECK(hostile.provider == ProviderKind::OpenAiCompatible && hostile.model == "gpt-4o-mini" && hostile.baseUrl.empty() && hostile.maxTokens == 4096);
  hostile.fromJson(J(R"({"max_tokens":3,"base_url":"https://ok.example.com"})"));
  CHECK(hostile.maxTokens == 128 && hostile.baseUrl == "https://ok.example.com");
  hostile.fromJson(json::Value());
  CHECK(hostile.model == "claude-haiku-5-5" && hostile.baseUrl.empty());

  // End to end: the key must not leak into any file of the config directory.
  setLogSink(silent);
  TempDir cfgDir;
  {
    World w;
    ConfigManager cfg(cfgDir.path, w.mm);
    AiSettings ai;
    cfg.registerSection({"ai", [&] { return ai.toJson(); }, [&](const json::Value& v) { ai.fromJson(v); }});
    cfg.registerSection({"binds", [&] { return w.binds.toJson(); }, [&](const json::Value& v) { w.binds.fromJson(v); }});
    cfg.init();
    w.binds.add(makeBind("x", 40, {chat("hi")}));
    FakeTransport t;
    AiSession session(w.mm, w.binds, t);
    session.configure(anthropicConfig(), key);
    t.script = {textReply("hi")};
    session.send("hello");
    drain(session);
    cfg.save();
  }
  bool leaked = false;
  int files = 0;
  for (const auto& e : fs::recursive_directory_iterator(cfgDir.path)) {
    if (!e.is_regular_file()) continue;
    ++files;
    leaked = leaked || slurp(e.path()).find("VERYSECRET") != std::string::npos;
  }
  CHECK(files >= 2 && !leaked);
  setLogSink(nullptr);
}

static void testClientBinds() {
  std::puts("binds: persisted by the client");
  setLogSink(silent);
  TempDir tmp;
  CHECK(Client::create(tmp.path));
  {
    Client& c = Client::instance();
    Module* m = c.modules.emplace<Module>("zoom", "Zoom", Category::Utility);
    CHECK(c.config.init().status == LoadStatus::NotFound);
    Bind added;
    CHECK(c.binds.add(makeBind("Quick zoom", 35, {toggle("zoom", ToggleMode::On), chat("zoomed")}), &added).empty());
    std::vector<std::string> said;
    c.engine.setChatSink([&](const std::string& t) { said.push_back(t); });
    KeyEvent e{.key = 35, .down = true};
    c.bus.dispatch(e);
    CHECK(m->enabled() && said.size() == 1 && said[0] == "zoomed");  // the engine is wired to the client's bus
    CHECK(c.config.dirty());                                          // adding a bind schedules a save
  }
  Client::shutdown();
  CHECK(Client::create(tmp.path));
  {
    Client& c = Client::instance();
    c.modules.emplace<Module>("zoom", "Zoom", Category::Utility);
    CHECK(c.config.init().ok());
    CHECK(c.binds.all().size() == 1 && c.binds.all()[0].name == "Quick zoom" && c.binds.all()[0].id == "b1" && !c.config.dirty());
  }
  Client::shutdown();
  setLogSink(nullptr);
}

void runAiTests(int& checks, int& failed) {
  g_checks = &checks;
  g_failed = &failed;
  testBinds();
  testBindEngine();
  testToolsAndPlans();
  testProvider();
  testSession();
  testSecretsAndSettings();
  testClientBinds();
}
