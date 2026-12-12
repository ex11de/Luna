// SPDX-License-Identifier: AGPL-3.0-only
// Dependency-free test runner:  scripts/run-core-tests.sh
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "lumen/client.hpp"
#include "lumen/config.hpp"
#include "lumen/event_bus.hpp"
#include "lumen/events.hpp"
#include "lumen/input.hpp"
#include "lumen/json.hpp"
#include "lumen/log.hpp"
#include "lumen/module.hpp"
#include "lumen/module_manager.hpp"
#include "lumen/setting.hpp"

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

using namespace lumen;
namespace fs = std::filesystem;

void runUiTests(int& checks, int& failed);    // ui_tests.cpp
void runPackTests(int& checks, int& failed);  // pack_tests.cpp
void runAiTests(int& checks, int& failed);    // ai_tests.cpp
void runHookTests(int& checks, int& failed);  // hook_tests.cpp
void runModuleTests(int& checks, int& failed);  // module_tests.cpp
void runApkTests(int& checks, int& failed);  // apk_tests.cpp

static int g_checks = 0;
static int g_failed = 0;

#define CHECK(cond)                                                              \
  do {                                                                           \
    ++g_checks;                                                                  \
    if (!(cond)) {                                                               \
      ++g_failed;                                                                \
      std::fprintf(stderr, "  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);     \
    }                                                                            \
  } while (0)

static void silentSink(LogLevel, const char*, const char*) {}

struct QuietLogs {  // hides expected error logs inside a scope
  QuietLogs() { setLogSink(silentSink); }
  ~QuietLogs() { setLogSink(nullptr); }
};

static json::Value J(const char* text) {
  auto v = json::Value::parse(text);
  if (!v) {
    std::fprintf(stderr, "test bug: bad JSON literal: %s\n", text);
    std::abort();
  }
  return *v;
}

static bool fails(const char* text) { return !json::Value::parse(text).has_value(); }

static std::string slurp(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

static void spit(const fs::path& p, const std::string& s) {
  fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out << s;
}

struct TempDir {
  fs::path path;
  TempDir() {
    static int counter = 0;
#if defined(__unix__) || defined(__APPLE__)
    const long pid = static_cast<long>(::getpid());
#else
    const long pid = 0;
#endif
    path = fs::temp_directory_path() / ("lumen_test_" + std::to_string(pid) + "_" + std::to_string(counter++));
    fs::remove_all(path);
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

// A module that exercises every setting type.
class TestModule : public Module {
 public:
  explicit TestModule(int* disableCounter = nullptr)
      : Module("test", "Test", Category::Utility, "test module"), disableCounter_(disableCounter) {
    amount = &addInt("amount", "Amount", 5, 0, 10);
    scale = &addFloat("scale", "Scale", 1.0f, 0.5f, 3.0f);
    flag = &addBool("flag", "Flag", false);
    mode = &addChoice("mode", "Mode", {"alpha", "beta", "gamma"}, 0);
    color = &addColor("color", "Color", Color::rgba(255, 255, 255));
    key = &addKey("key", "Key");
    label = &addText("label", "Label", "hello", 32);
    hiddenPos = &addFloat("pos_x", "Pos X", 0.5f, 0.f, 1.f);
    hiddenPos->hidden();
  }
  int enables = 0, disables = 0, ticks = 0, settingNotifications = 0;
  Setting *amount, *scale, *flag, *mode, *color, *key, *label, *hiddenPos;

 protected:
  void onEnable() override {
    ++enables;
    listen<TickEvent>([this](TickEvent&) { ++ticks; });
  }
  void onDisable() override {
    ++disables;
    if (disableCounter_) ++*disableCounter_;
  }
  void onSettingChanged(Setting&) override { ++settingNotifications; }

 private:
  int* disableCounter_;
};

// ------------------------------------------------------------------ json ----

static void testJsonParse() {
  std::puts("json: parse");
  json::Value v = J(R"({"a":1,"b":[true,false,null],"c":{"d":"x"},"e":-2.5e1,"f":0})");
  CHECK(v.isObject());
  CHECK(v["a"].asInt() == 1);
  CHECK(v["b"].size() == 3 && v["b"].at(0).asBool() && !v["b"].at(1).asBool() && v["b"].at(2).isNull());
  CHECK(v["c"]["d"].str() == "x");
  CHECK(v["e"].isDouble() && v["e"].asDouble() == -25.0);
  CHECK(v["f"].isInt() && v["f"].asInt() == 0);
  CHECK(v["missing"].isNull() && v["missing"]["deeper"].isNull());
  CHECK(v["b"].at(99).isNull());

  CHECK(J("-0").isInt() && J("-0").asInt() == 0);
  CHECK(J("9223372036854775807").isInt());
  CHECK(J("12345678901234567890").isDouble());
  CHECK(J("1e2").isIntegral() && J("1e2").asInt() == 100);
  CHECK(!J("1.5").isIntegral());

  CHECK(J(R"("a\"b\\c\/d\n\t")").str() == "a\"b\\c/d\n\t");
  CHECK(J(R"("\u00e9")").str() == "\xC3\xA9");
  CHECK(J(R"("\ud83d\ude00")").str() == "\xF0\x9F\x98\x80");  // surrogate pair -> U+1F600
  CHECK(J("\"\xD0\x9F\xD1\x80\"").str() == "\xD0\x9F\xD1\x80");  // raw UTF-8 passes through
  CHECK(J("\xEF\xBB\xBF{\"bom\":true}")["bom"].asBool());          // BOM tolerated

  CHECK(J(R"({"k":1,"k":2})")["k"].asInt() == 2);  // duplicate key: last wins
}

static void testJsonErrors() {
  std::puts("json: errors");
  const char* bad[] = {"",        "{",         "}",          "[1,]",       R"({"a":1,})", R"({"a" 1})",
                       "01",      "1.",        "-",          ".5",         "1e",          R"("\x")",
                       R"("\ud800")", R"("\udc00")", R"("\ud800\u0041")", R"("abc)", "nul",  "[1] x",
                       "[1 2]",   R"({1:2})",  "+1",         "NaN",        "'a'",         "\"a\nb\""};
  for (const char* s : bad) {
    const bool rejected = fails(s);
    if (!rejected) std::fprintf(stderr, "  (accepted bad JSON: %s)\n", s);
    CHECK(rejected);
  }
  std::string deepOk(100, '['), deepBad(200, '[');
  deepOk += std::string(100, ']');
  deepBad += std::string(200, ']');
  CHECK(json::Value::parse(deepOk).has_value());
  CHECK(!json::Value::parse(deepBad).has_value());  // depth limit, no stack overflow

  std::string err;
  CHECK(!json::Value::parse("{\n  \"a\": ?\n}", &err));
  CHECK(err.find("line 2") != std::string::npos);
}

static void testJsonDump() {
  std::puts("json: dump / roundtrip");
  CHECK(json::Value(0.1).dump() == "0.1");
  CHECK(json::Value(1.0).dump() == "1.0");
  CHECK(json::Value(-2.5).dump() == "-2.5");
  CHECK(json::Value(std::nan("")).dump() == "null");
  CHECK(json::Value(std::numeric_limits<double>::infinity()).dump() == "null");
  CHECK(json::Value("a\"\\\n\x01").dump() == "\"a\\\"\\\\\\n\\u0001\"");
  CHECK(J(json::Value(1e300).dump().c_str()).asDouble() == 1e300);
  CHECK(J(json::Value(0.1 + 0.2).dump().c_str()).asDouble() == 0.1 + 0.2);

  json::Value o = json::Value::object();
  o["z"] = 1;
  o["a"] = "two";
  o["arr"] = json::Value::array();
  o["arr"].push(1);
  o["arr"].push(json::Value("x"));
  o["empty_o"] = json::Value::object();
  CHECK(o.dump() == R"({"z":1,"a":"two","arr":[1,"x"],"empty_o":{}})");  // insertion order kept

  auto compact = json::Value::parse(o.dump());
  auto pretty = json::Value::parse(o.dump(2));
  CHECK(compact && pretty && *compact == o && *pretty == o);
  CHECK(o.dump(2).find("\n  \"a\": \"two\"") != std::string::npos);

  CHECK(json::Value(1) == json::Value(1.0));  // numeric equality across int / double
  CHECK(json::Value(1) != json::Value("1"));
  json::Value e = o;
  CHECK(e.erase("a") && !e.contains("a") && !e.erase("a"));
}

// ----------------------------------------------------------------- input ----

static void testInput() {
  std::puts("input: key names");
  for (KeyCode k = 0; k < 200; ++k) {
    auto back = keyFromName(keyName(k));
    CHECK(back && *back == k);
  }
  for (KeyCode k : {kNoKey, kWheelUp, kWheelDown, mouseButton(0), mouseButton(4), virtualButton(0),
                    virtualButton(37), KeyCode{999}, KeyCode{0xFFFF}}) {
    auto back = keyFromName(keyName(k));
    CHECK(back && *back == k);
  }
  CHECK(keyName(29) == "A" && keyName(54) == "Z" && keyName(7) == "0" && keyName(131) == "F1");
  CHECK(*keyFromName("g") == 35 && *keyFromName("G") == 35);
  CHECK(*keyFromName("f12") == 142 && !keyFromName("f13") && !keyFromName("f0"));
  CHECK(*keyFromName("SPACE") == 62 && *keyFromName("none") == kNoKey);
  CHECK(*keyFromName("Mouse2") == mouseButton(1) && !keyFromName("mouse9") && !keyFromName("mouse"));
  CHECK(*keyFromName("btn3") == virtualButton(3) && !keyFromName("btn"));
  CHECK(!keyFromName("") && !keyFromName("bogus") && !keyFromName("key"));
  CHECK(isVirtualButton(virtualButton(5)) && !isVirtualButton(mouseButton(0)) && isMouseButton(mouseButton(2)));
}

// --------------------------------------------------------------- setting ----

static void testColor() {
  std::puts("setting: color");
  CHECK(*Color::fromHex("#fff") == Color::rgba(255, 255, 255));
  CHECK(*Color::fromHex("#f80") == Color::rgba(255, 136, 0));
  CHECK(*Color::fromHex("FF8800") == Color::rgba(255, 136, 0));
  CHECK(*Color::fromHex("#ff880080") == Color::rgba(255, 136, 0, 128));
  CHECK(!Color::fromHex("#ggg") && !Color::fromHex("#12") && !Color::fromHex("") && !Color::fromHex("#1234567"));
  CHECK(Color::rgba(255, 136, 0).hex() == "#ff8800");
  CHECK(Color::rgba(255, 136, 0, 128).hex() == "#ff880080");
  for (int i = 0; i < 256; i += 5) {
    Color c = Color::rgba(static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(255 - i),
                          static_cast<std::uint8_t>(i / 2), static_cast<std::uint8_t>(i));
    CHECK(*Color::fromHex(c.hex()) == c);
    CHECK(Color::fromAbgr(c.abgr()) == c);
  }
  CHECK(Color::fromFloats(std::nanf(""), -1.f, 2.f, 0.5f) == Color::rgba(0, 0, 255, 128));
  CHECK(Color::rgba(255, 0, 0).abgr() == 0xFF0000FFu);
}

static void testSettingNumbers() {
  std::puts("setting: int / float / bool");
  int fired = 0;
  Setting a = Setting::makeInt("a", "A", 5, 0, 10);
  a.setListener([&](Setting&) { ++fired; });
  CHECK(a.asInt() == 5 && a.isDefault());
  CHECK(a.setInt(20) && a.asInt() == 10 && fired == 1);   // clamped
  CHECK(!a.setInt(10) && fired == 1);                     // unchanged: no notification
  CHECK(a.setInt(-5) && a.asInt() == 0);
  CHECK(!a.setBool(true) && !a.setFloat(1.f) && !a.setText("x"));  // wrong type
  CHECK(a.fromJson(J("7")) && a.asInt() == 7);
  CHECK(a.fromJson(J("99")) && a.asInt() == 10);          // clamped from JSON too
  CHECK(a.fromJson(J("3.0")) && a.asInt() == 3);          // integral double accepted
  CHECK(!a.fromJson(J("3.5")) && !a.fromJson(J("\"3\"")) && !a.fromJson(J("true")) && a.asInt() == 3);
  a.reset();
  CHECK(a.asInt() == 5 && a.isDefault());
  Setting swapped = Setting::makeInt("s", "S", 50, 10, 0);  // reversed limits are fixed
  CHECK(swapped.minimum() == 0 && swapped.maximum() == 10 && swapped.asInt() == 10);

  Setting f = Setting::makeFloat("f", "F", 1.0f, 0.5f, 3.0f);
  CHECK(!f.setFloat(std::nanf("")) && !f.setFloat(std::numeric_limits<float>::infinity()));
  CHECK(f.setFloat(9.f) && f.asFloat() == 3.0f);
  CHECK(f.setFloat(0.1f) && f.asFloat() == 0.5f);
  CHECK(f.setFloat(0.1f + 0.0f) == false);
  Setting g = Setting::makeFloat("g", "G", 0.1f, 0.f, 1.f);
  CHECK(g.toJson().dump() == "0.1");  // shortest text, not 0.10000000149011612
  CHECK(g.fromJson(J("0.3")) && g.asFloat() == 0.3f);
  CHECK(g.fromJson(J("1")) && g.asFloat() == 1.0f);
  CHECK(!g.fromJson(J("\"x\"")) && g.asFloat() == 1.0f);
  for (float v : {0.0f, 0.25f, 0.3f, 0.7f, 0.123456f, 1.0f}) {
    Setting h = Setting::makeFloat("h", "H", 0.f, 0.f, 1.f);
    h.setFloat(v);
    Setting h2 = Setting::makeFloat("h", "H", 0.f, 0.f, 1.f);
    CHECK(h2.fromJson(*json::Value::parse(h.toJson().dump())) && h2.asFloat() == v);  // exact roundtrip
  }

  Setting b = Setting::makeBool("b", "B", false);
  CHECK(b.setBool(true) && b.asBool() && !b.setBool(true));
  CHECK(!b.fromJson(J("1")) && !b.fromJson(J("\"true\"")) && b.fromJson(J("false")) && !b.asBool());
}

static void testSettingOthers() {
  std::puts("setting: choice / key / color / text / meta");
  Setting c = Setting::makeChoice("c", "C", {"a", "b", "c"}, 1);
  CHECK(c.choiceIndex() == 1 && c.choiceName() == "b");
  CHECK(c.setChoiceByName("c") && c.choiceIndex() == 2);
  CHECK(!c.setChoiceByName("nope") && !c.setChoice(3) && !c.setChoice(-1) && c.choiceIndex() == 2);
  CHECK(c.toJson().dump() == "\"c\"");
  CHECK(c.fromJson(J("\"a\"")) && c.choiceIndex() == 0);
  CHECK(!c.fromJson(J("1")) && !c.fromJson(J("\"zzz\"")) && c.choiceIndex() == 0);  // index form is rejected on purpose
  Setting dflt = Setting::makeChoice("d", "D", {}, 5);                               // never empty, index clamped
  CHECK(dflt.options().size() == 1 && dflt.choiceIndex() == 0);

  Setting k = Setting::makeKey("k", "K");
  CHECK(k.asKey() == kNoKey && k.toJson().str() == "None");
  CHECK(k.setKey(35) && k.toJson().str() == "G");
  CHECK(k.fromJson(J("\"f5\"")) && k.asKey() == 135);
  CHECK(k.fromJson(J("\"Mouse2\"")) && k.asKey() == mouseButton(1));
  CHECK(k.fromJson(J("42")) && k.asKey() == 42);
  CHECK(k.fromJson(J("-1")) && k.asKey() == kNoKey);
  CHECK(!k.fromJson(J("-5")) && !k.fromJson(J("\"bogus\"")) && !k.fromJson(J("true")) && !k.setKey(-2));
  for (KeyCode code : {KeyCode{35}, kWheelDown, virtualButton(9), KeyCode{999}}) {
    k.setKey(code);
    Setting k2 = Setting::makeKey("k", "K");
    CHECK(k2.fromJson(k.toJson()) && k2.asKey() == code);
  }

  Setting col = Setting::makeColor("col", "Col", Color::rgba(1, 2, 3));
  CHECK(col.toJson().str() == "#010203");
  CHECK(col.fromJson(J("\"#ff0000\"")) && col.asColor() == Color::rgba(255, 0, 0));
  CHECK(!col.fromJson(J("\"red\"")) && !col.fromJson(J("16711680")));
  CHECK(col.setColor(Color::rgba(0, 0, 0, 10)) && col.toJson().str() == "#0000000a");

  Setting t = Setting::makeText("t", "T", "hi", 5);
  CHECK(t.asText() == "hi");
  CHECK(t.setText("abcdefgh") && t.asText() == "abcde");
  CHECK(t.setText(std::string("ab\xD1\x8F\xD1\x8F")) && t.asText() == "ab\xD1\x8F");  // cut on a UTF-8 boundary
  CHECK(t.fromJson(J("\"123456789\"")) && t.asText() == "12345");
  CHECK(!t.fromJson(J("5")));

  Setting m = Setting::makeBool("m", "M", true);
  bool shown = false;
  m.showIf([&] { return shown; });
  CHECK(!m.isVisible());
  shown = true;
  CHECK(m.isVisible());
  m.hidden();
  CHECK(!m.isVisible() && m.isHidden());

  CHECK(isValidId("abc_1") && !isValidId("") && !isValidId("Abc") && !isValidId("a.b") && !isValidId("a b"));
  CHECK(!isValidId(std::string(49, 'a')) && isValidId(std::string(48, 'a')));
  CHECK(sanitizeId("Hello World!") == "hello_world_" && sanitizeId("") == "unnamed");

  json::Value d = Setting::makeFloat("x", "X", 1.f, 0.f, 2.f).describeJson();
  CHECK(d["type"].str() == "float" && d["min"].asDouble() == 0.0 && d["max"].asDouble() == 2.0);
  CHECK(Setting::makeChoice("c", "C", {"p", "q"}).describeJson()["options"].size() == 2);
}

// ------------------------------------------------------------- event bus ----

struct Ping { int value = 0; bool cancelled = false; };

static void testEventBus() {
  std::puts("event bus");
  EventBus bus;
  std::vector<int> order;
  auto s1 = bus.subscribe<Ping>([&](Ping&) { order.push_back(1); }, 0);
  auto s2 = bus.subscribe<Ping>([&](Ping&) { order.push_back(2); }, 10);
  auto s3 = bus.subscribe<Ping>([&](Ping&) { order.push_back(3); }, 0);
  auto s4 = bus.subscribe<Ping>([&](Ping&) { order.push_back(4); }, -5);
  Ping p;
  bus.dispatch(p);
  CHECK((order == std::vector<int>{2, 1, 3, 4}));  // priority desc, FIFO among equals

  s3.reset();
  CHECK(!s3.active() && bus.subscriberCount<Ping>() == 3);
  order.clear();
  bus.dispatch(p);
  CHECK((order == std::vector<int>{2, 1, 4}));

  EventBus::Subscription moved = std::move(s1);
  CHECK(!s1.active() && moved.active());
  moved = EventBus::Subscription();  // assigning an empty one unsubscribes
  CHECK(bus.subscriberCount<Ping>() == 2);

  // unsubscribing a later handler from inside an earlier one: it must not run
  EventBus bus2;
  int ranB = 0;
  EventBus::Subscription b;
  auto a = bus2.subscribe<Ping>([&](Ping&) { b.reset(); }, 10);
  b = bus2.subscribe<Ping>([&](Ping&) { ++ranB; }, 0);
  bus2.dispatch(p);
  CHECK(ranB == 0);

  // subscribing inside a handler: new handler only sees later events
  EventBus bus3;
  int late = 0;
  EventBus::Subscription lateSub;
  auto adder = bus3.subscribe<Ping>([&](Ping&) {
    if (!lateSub.active()) lateSub = bus3.subscribe<Ping>([&](Ping&) { ++late; });
  });
  bus3.dispatch(p);
  CHECK(late == 0);
  bus3.dispatch(p);
  CHECK(late == 1);

  // cancellable flag travels with the event; emit() works with temporaries
  EventBus bus4;
  auto canceller = bus4.subscribe<Ping>([](Ping& e) { e.cancelled = true; e.value = 42; });
  Ping q;
  bus4.dispatch(q);
  CHECK(q.cancelled && q.value == 42);
  int seen = 0;
  auto counter = bus4.subscribe<KeyEvent>([&](KeyEvent& e) { seen = e.key; });
  bus4.emit(KeyEvent{.key = 35, .down = true});
  CHECK(seen == 35);
  bus4.emit(TickEvent{});  // no subscribers: harmless
}

// ---------------------------------------------------------------- module ----

static void testModule() {
  std::puts("module: lifecycle / settings / json");
  EventBus bus;
  ModuleManager mm(bus);
  TestModule* m = mm.emplace<TestModule>();
  CHECK(m && !m->enabled());

  int toggled = 0, changed = 0;
  auto t1 = bus.subscribe<ModuleToggleEvent>([&](ModuleToggleEvent&) { ++toggled; });
  auto t2 = bus.subscribe<SettingChangedEvent>([&](SettingChangedEvent&) { ++changed; });

  bus.emit(TickEvent{});
  CHECK(m->ticks == 0);  // disabled: no handlers
  CHECK(m->setEnabled(true) && !m->setEnabled(true));
  CHECK(m->enables == 1 && toggled == 1);
  bus.emit(TickEvent{});
  bus.emit(TickEvent{});
  CHECK(m->ticks == 2);
  CHECK(m->setEnabled(false));
  CHECK(m->disables == 1 && toggled == 2 && bus.subscriberCount<TickEvent>() == 0);
  bus.emit(TickEvent{});
  CHECK(m->ticks == 2);  // handlers were removed on disable
  CHECK(m->toggle() && m->enabled() && m->enables == 2);

  CHECK(m->amount->setInt(8));
  CHECK(!m->amount->setInt(8));
  CHECK(changed == 1 && m->settingNotifications == 1);

  json::Value d = m->describeJson();
  CHECK(d["settings"].size() == 7);  // the hidden one is excluded
  CHECK(d["category"].str() == "Utility" && d["enabled"].asBool());

  // save -> load into a fresh module gives identical state
  m->scale->setFloat(1.7f);
  m->flag->setBool(true);
  m->mode->setChoiceByName("gamma");
  m->color->setColor(Color::rgba(10, 20, 30, 40));
  m->key->setKey(35);
  m->label->setText("Привет");
  m->hiddenPos->setFloat(0.25f);
  json::Value saved = m->toJson();
  EventBus bus2;
  ModuleManager mm2(bus2);
  TestModule* m2 = mm2.emplace<TestModule>();
  auto stats = m2->fromJson(*json::Value::parse(saved.dump(2)));
  CHECK(stats.ignored == 0 && stats.applied == 8);
  CHECK(m2->toJson() == saved && m2->enabled());
  CHECK(m2->label->asText() == "Привет" && m2->hiddenPos->asFloat() == 0.25f);

  // tolerant loading: bad / unknown / missing entries -> defaults
  auto s2 = m2->fromJson(J(R"({"enabled":"yes","settings":{"amount":"lots","flag":true,"ghost":1}})"));
  CHECK(s2.applied == 1 && s2.ignored == 2);
  CHECK(m2->amount->asInt() == 5 && m2->flag->asBool() && m2->scale->asFloat() == 1.0f);
  CHECK(!m2->enabled());                       // invalid "enabled" -> default (off)
  m2->fromJson(json::Value());                  // non-object: full reset
  CHECK(!m2->flag->asBool() && !m2->enabled());
}

static void testModuleIds() {
  std::puts("module: id hygiene");
  QuietLogs quiet;
  EventBus bus;
  ModuleManager mm(bus);
  Module* m = mm.emplace<Module>("Bad Module!", "x", Category::Hud);
  CHECK(m && m->id() == "bad_module_");
  CHECK(mm.find("bad_module_") == m);
  Setting& a = m->addBool("amount", "A", false);
  Setting& b = m->addBool("amount", "B", false);
  Setting& c = m->addBool("Bad Id", "C", false);
  Setting& e = m->addBool("enabled", "E", false);
  CHECK(a.id() == "amount" && b.id() == "amount_2" && c.id() == "bad_id" && e.id() == "enabled_");
}

// --------------------------------------------------------------- manager ----

static void testManagerBasics() {
  std::puts("manager: registry / paths");
  QuietLogs quiet;
  int disabledOnDestroy = 0;
  {
    EventBus bus;
    ModuleManager mm(bus);
    TestModule* m = mm.emplace<TestModule>(&disabledOnDestroy);
    CHECK(m != nullptr);
    CHECK(mm.add(std::make_unique<TestModule>()) == nullptr);  // duplicate id rejected
    Module* other = mm.emplace<Module>("other", "Other", Category::Hud);
    CHECK(other && mm.all().size() == 2 && mm.all()[0] == m);   // registration order
    CHECK(mm.byCategory(Category::Hud).size() == 1 && mm.byCategory(Category::Visuals).empty());
    CHECK(mm.find("test") == m && mm.find("nope") == nullptr);

    CHECK(mm.findSetting("test.amount") == m->amount);
    CHECK(!mm.findSetting("test") && !mm.findSetting("test.") && !mm.findSetting(".amount") && !mm.findSetting("x.y"));
    CHECK(mm.getPath("test.amount")->asInt() == 5);
    CHECK(mm.getPath("test.enabled")->asBool() == false);
    CHECK(!mm.getPath("test.nope") && !mm.getPath("nope.amount") && !mm.getPath("junk"));
    CHECK(mm.setPath("test.amount", 9) && m->amount->asInt() == 9);
    CHECK(mm.setPath("test.enabled", true) && m->enabled());
    CHECK(!mm.setPath("test.enabled", 1) && !mm.setPath("test.amount", "x") && !mm.setPath("nope.x", 1));
    CHECK(mm.describeJson().size() == 2);

    m->setEnabled(true);
  }
  CHECK(disabledOnDestroy == 1);  // manager disables enabled modules on destruction
}

static void testTransactions() {
  std::puts("manager: plan / apply / revert");
  EventBus bus;
  ModuleManager mm(bus);
  TestModule* m = mm.emplace<TestModule>();
  m->flag->setBool(true);

  std::vector<PathValue> ops = {
      {"test.amount", 99},            // clamped to 10
      {"test.flag", true},            // already true: unchanged
      {"test.mode", "beta"},
      {"test.color", "#ff0000"},
      {"test.enabled", true},
      {"test.scale", 2.5},
      {"test.scale", 0.75},           // second write to the same path chains on the first
  };
  PlanResult plan = mm.plan(ops, "demo");
  CHECK(plan.errors.empty() && plan.unchanged == 1 && plan.changeSet.title == "demo");
  CHECK(plan.changeSet.changes.size() == 6);
  CHECK(plan.changeSet.changes[0].before.asInt() == 5 && plan.changeSet.changes[0].after.asInt() == 10);
  CHECK(plan.changeSet.changes[4].before.asDouble() == 1.0 && plan.changeSet.changes[4].after.asDouble() == 2.5);
  CHECK(plan.changeSet.changes[5].before.asDouble() == 2.5 && plan.changeSet.changes[5].after.asDouble() == 0.75);
  CHECK(m->amount->asInt() == 5 && !m->enabled());  // planning changed nothing

  CHECK(mm.apply(plan.changeSet));
  CHECK(m->amount->asInt() == 10 && m->mode->choiceName() == "beta" && m->enabled());
  CHECK(m->color->asColor() == Color::rgba(255, 0, 0) && m->scale->asFloat() == 0.75f);
  mm.revert(plan.changeSet);
  CHECK(m->amount->asInt() == 5 && m->mode->choiceName() == "alpha" && !m->enabled());
  CHECK(m->color->asColor() == Color::rgba(255, 255, 255) && m->scale->asFloat() == 1.0f && m->flag->asBool());

  PlanResult bad = mm.plan({{"nope.x", 1},
                            {"test.nope", 1},
                            {"test.amount", "lots"},
                            {"test.mode", "delta"},
                            {"test.pos_x", 0.9},     // hidden: not editable by the AI
                            {"test.enabled", "on"},
                            {"junk", 1},
                            {"test.key", "Mouse2"}});
  CHECK(bad.errors.size() == 7 && bad.changeSet.changes.size() == 1);
  CHECK(bad.errors[2].message.find("integer") != std::string::npos);
  CHECK(bad.errors[3].message.find("alpha, beta, gamma") != std::string::npos);

  // apply is all-or-nothing
  ChangeSet broken;
  broken.changes.push_back({"test.amount", 5, 7});
  broken.changes.push_back({"test.mode", "alpha", "beta"});
  broken.changes.push_back({"test.mode", "beta", "does-not-exist"});
  CHECK(!mm.apply(broken));
  CHECK(m->amount->asInt() == 5 && m->mode->choiceName() == "alpha");
}

// ---------------------------------------------------------------- config ----

struct Fixture {
  EventBus bus;
  ModuleManager mm;
  TestModule* test;
  ConfigManager cfg;
  explicit Fixture(const fs::path& dir) : mm(bus), test(mm.emplace<TestModule>()), cfg(dir, mm) {}
};

static void testConfigRoundtrip() {
  std::puts("config: first run / roundtrip / autosave");
  TempDir tmp;
  {
    Fixture f(tmp.path);
    LoadResult r = f.cfg.init();
    CHECK(r.status == LoadStatus::NotFound);                       // first run
    CHECK(fs::exists(tmp.path / "profiles" / "default.json") && fs::exists(tmp.path / "state.json"));
    CHECK(f.cfg.activeProfile() == "default" && !f.cfg.dirty());

    f.test->amount->setInt(8);
    f.test->scale->setFloat(1.7f);
    f.test->color->setColor(Color::rgba(10, 20, 30, 40));
    f.test->key->setKey(35);
    f.test->label->setText("Привет \"мир\"");
    f.test->mode->setChoiceByName("gamma");
    f.test->setEnabled(true);
    CHECK(f.cfg.dirty());

    // debounce: nothing is written until the delay has passed
    const std::string before = slurp(f.cfg.profilePath("default"));
    f.bus.emit(TickEvent{.dt = 1.0f});
    CHECK(f.cfg.dirty() && slurp(f.cfg.profilePath("default")) == before);
    f.bus.emit(TickEvent{.dt = 0.6f});
    CHECK(!f.cfg.dirty() && slurp(f.cfg.profilePath("default")) != before);
    CHECK(!fs::exists(f.cfg.profilePath("default").string() + ".tmp"));  // no leftover temp file
  }
  {
    Fixture f(tmp.path);
    LoadResult r = f.cfg.init();
    CHECK(r.ok() && r.ignored == 0 && r.applied == 8);
    CHECK(f.test->amount->asInt() == 8 && f.test->scale->asFloat() == 1.7f && f.test->enabled());
    CHECK(f.test->color->asColor() == Color::rgba(10, 20, 30, 40) && f.test->key->asKey() == 35);
    CHECK(f.test->label->asText() == "Привет \"мир\"" && f.test->mode->choiceName() == "gamma");
    CHECK(!f.cfg.dirty());  // loading must not trigger autosave
    f.test->flag->setBool(true);
    CHECK(f.cfg.dirty());
  }  // destructor flushes pending changes
  {
    Fixture f(tmp.path);
    f.cfg.init();
    CHECK(f.test->flag->asBool());
  }
}

static void testConfigRobustness() {
  std::puts("config: corrupt / too new / tolerant");
  QuietLogs quiet;
  {
    TempDir tmp;
    spit(tmp.path / "profiles" / "default.json", "{ this is not json");
    Fixture f(tmp.path);
    LoadResult r = f.cfg.init();
    CHECK(r.status == LoadStatus::Corrupt && !r.message.empty());
    CHECK(fs::exists(tmp.path / "profiles" / "default.json.bad") && !fs::exists(f.cfg.profilePath("default")));
    CHECK(f.test->amount->asInt() == 5 && !f.cfg.saveBlocked());
    CHECK(f.cfg.save() && fs::exists(f.cfg.profilePath("default")));
    CHECK(f.cfg.listProfiles() == std::vector<std::string>{"default"});  // .bad is not listed
  }
  {
    TempDir tmp;
    spit(tmp.path / "profiles" / "default.json", R"({"format":1})");  // valid, but "modules" missing: all defaults
    Fixture f(tmp.path);
    CHECK(f.cfg.init().ok());
    TempDir tmp2;
    spit(tmp2.path / "profiles" / "default.json", R"({"modules":{}})");  // no format field
    Fixture f2(tmp2.path);
    CHECK(f2.cfg.init().status == LoadStatus::Corrupt);
  }
  {
    TempDir tmp;
    const std::string newer = R"({"format":99,"modules":{"test":{"enabled":true}}})";
    spit(tmp.path / "profiles" / "default.json", newer);
    Fixture f(tmp.path);
    CHECK(f.cfg.init().status == LoadStatus::TooNew);
    CHECK(f.cfg.saveBlocked() && !f.test->enabled());  // nothing was applied
    f.test->amount->setInt(1);
    f.cfg.flush();
    CHECK(!f.cfg.save());
    CHECK(slurp(f.cfg.profilePath("default")) == newer);  // newer file is never overwritten
    CHECK(f.cfg.saveAs("mine") && !f.cfg.saveBlocked() && f.cfg.activeProfile() == "mine");
  }
  {
    TempDir tmp;
    spit(tmp.path / "profiles" / "default.json",
         R"({"format":1,"future_field":[1,2],
             "modules":{"ghost":{"enabled":true},
                        "test":{"enabled":true,"settings":{"amount":"abc","flag":true,"ghost":1,"scale":99}}}})");
    Fixture f(tmp.path);
    LoadResult r = f.cfg.init();
    CHECK(r.ok() && r.ignored == 1 && r.applied == 2);  // "amount" invalid; flag + clamped scale applied
    CHECK(f.test->amount->asInt() == 5 && f.test->flag->asBool() && f.test->scale->asFloat() == 3.0f);
    CHECK(f.test->enabled());
  }
}

static void testProfiles() {
  std::puts("config: profiles");
  TempDir tmp;
  Fixture f(tmp.path);
  f.cfg.init();
  f.test->amount->setInt(2);
  CHECK(f.cfg.saveAs("alt") && f.cfg.activeProfile() == "alt");
  f.test->amount->setInt(9);
  CHECK(f.cfg.save());
  CHECK((f.cfg.listProfiles() == std::vector<std::string>{"alt", "default"}));

  LoadResult r = f.cfg.loadProfile("default");
  CHECK(r.ok() && f.test->amount->asInt() == 5 && f.cfg.activeProfile() == "default");
  CHECK(f.cfg.loadProfile("alt").ok() && f.test->amount->asInt() == 9);
  CHECK(f.cfg.loadProfile("missing").status == LoadStatus::NotFound && f.cfg.activeProfile() == "alt");
  CHECK(f.cfg.loadProfile("../x").status == LoadStatus::InvalidName);

  CHECK(!f.cfg.removeProfile("alt"));  // active profile cannot be removed
  CHECK(f.cfg.removeProfile("default") && !f.cfg.removeProfile("default"));
  CHECK(f.cfg.renameProfile("alt", "beta") && f.cfg.activeProfile() == "beta");
  CHECK(!f.cfg.renameProfile("alt", "gamma") && !f.cfg.renameProfile("beta", "beta"));
  CHECK((f.cfg.listProfiles() == std::vector<std::string>{"beta"}));

  CHECK(f.cfg.saveAs("Мой профиль") && f.cfg.loadProfile("Мой профиль").ok());  // non-ASCII names work
  CHECK(f.cfg.saveAs("other") && f.cfg.renameProfile("beta", "other") == false);  // target exists
  for (const char* bad : {"", ".hidden", "a/b", "a\\b", "..", "x..y", "trailing.", " lead", "a:b", "a*b", "a?b"})
    CHECK(!ConfigManager::isValidProfileName(bad) && !f.cfg.saveAs(bad));
  CHECK(!ConfigManager::isValidProfileName(std::string(65, 'a')) && ConfigManager::isValidProfileName(std::string(64, 'a')));

  // active profile survives a restart
  Fixture g(tmp.path);
  g.cfg.init();
  CHECK(g.cfg.activeProfile() == "other");
}

static void testSections() {
  std::puts("config: sections");
  TempDir tmp;
  json::Value stored = J(R"({"list":[1,2,3]})");
  json::Value loaded;
  int loadCalls = 0;
  {
    Fixture f(tmp.path);
    CHECK(f.cfg.registerSection({"binds", [&] { return stored; }, [&](const json::Value& v) { loaded = v; ++loadCalls; }}));
    CHECK(!f.cfg.registerSection({"binds", [] { return json::Value(); }, [](const json::Value&) {}}));  // duplicate
    CHECK(!f.cfg.registerSection({"Bad Name", [] { return json::Value(); }, [](const json::Value&) {}}));
    CHECK(!f.cfg.registerSection({"nofn", nullptr, nullptr}));
    f.cfg.init();                       // first run: section is asked for null
    CHECK(loadCalls == 1 && loaded.isNull());
    f.cfg.markDirty();
    CHECK(f.cfg.dirty());
    f.cfg.flush();
    CHECK(!f.cfg.dirty());
  }
  {
    Fixture f(tmp.path);
    f.cfg.registerSection({"binds", [&] { return stored; }, [&](const json::Value& v) { loaded = v; ++loadCalls; }});
    CHECK(f.cfg.init().ok());
    CHECK(loadCalls == 2 && loaded == stored);
  }
}

class DefaultOnModule : public Module {
 public:
  DefaultOnModule() : Module("defon", "Default on", Category::Hud) { defaultEnabled_ = true; }
};

static void testDefaultEnabled() {
  std::puts("config: enabled-by-default modules");
  QuietLogs quiet;
  for (int scenario = 0; scenario < 3; ++scenario) {
    TempDir tmp;
    if (scenario == 1) spit(tmp.path / "profiles" / "default.json", "garbage");              // corrupt
    if (scenario == 2) spit(tmp.path / "profiles" / "default.json", R"({"format":99})");     // too new
    EventBus bus;
    ModuleManager mm(bus);
    Module* m = mm.emplace<DefaultOnModule>();
    ConfigManager cfg(tmp.path, mm);
    CHECK(!m->enabled());
    cfg.init();
    CHECK(m->enabled());  // defaults were applied whatever happened to the file
  }
  TempDir tmp;  // a saved "off" must win over the default "on"
  spit(tmp.path / "profiles" / "default.json", R"({"format":1,"modules":{"defon":{"enabled":false}}})");
  EventBus bus;
  ModuleManager mm(bus);
  Module* m = mm.emplace<DefaultOnModule>();
  ConfigManager cfg(tmp.path, mm);
  CHECK(cfg.init().ok() && !m->enabled());
}

static void testClient() {
  std::puts("client: singleton");
  TempDir tmp;
  CHECK(!Client::exists());
  CHECK(Client::create(tmp.path) && Client::exists());
  CHECK(!Client::create(tmp.path));  // second create is a no-op
  Client& c = Client::instance();
  c.modules.emplace<TestModule>();
  CHECK(c.config.init().status == LoadStatus::NotFound);
  c.modules.find("test")->setEnabled(true);
  Client::shutdown();                 // flushes the pending change
  CHECK(!Client::exists());
  CHECK(slurp(tmp.path / "profiles" / "default.json").find("\"enabled\": true") != std::string::npos);
}

int main() {
  testJsonParse();
  testJsonErrors();
  testJsonDump();
  testInput();
  testColor();
  testSettingNumbers();
  testSettingOthers();
  testEventBus();
  testModule();
  testModuleIds();
  testManagerBasics();
  testTransactions();
  testConfigRoundtrip();
  testConfigRobustness();
  testProfiles();
  testSections();
  testDefaultEnabled();
  testClient();
  runUiTests(g_checks, g_failed);
  runPackTests(g_checks, g_failed);
  runAiTests(g_checks, g_failed);
  runHookTests(g_checks, g_failed);
  runModuleTests(g_checks, g_failed);
  runApkTests(g_checks, g_failed);
  std::printf("\n%d checks, %d failed\n", g_checks, g_failed);
  return g_failed == 0 ? 0 : 1;
}
