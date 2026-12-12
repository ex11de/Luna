// SPDX-License-Identifier: AGPL-3.0-only
#include "demo/demo_modules.hpp"

#include "lumen/input.hpp"
#include "lumen/modules/fps_hud.hpp"
#include "lumen/modules/zoom.hpp"

namespace lumen::demo {

namespace {

Module& make(ModuleManager& mm, const char* id, const char* name, Category category, const char* description) {
  return *mm.emplace<Module>(id, name, category, description);
}

void hudCommon(Module& m, bool background = true) {
  m.addFloat("scale", "Scale", 1.0f, 0.5f, 3.0f, 0.05f);
  m.addColor("color", "Text color", Color::rgba(255, 255, 255));
  if (background) {
    Setting& bg = m.addBool("background", "Background", true);
    m.addColor("background_color", "Background color", Color::rgba(0, 0, 0, 110))
        .showIf([s = &bg] { return s->asBool(); });
  }
  m.addBool("shadow", "Text shadow", true);
}

}  // namespace

void registerDemoModules(ModuleManager& mm) {
  // ---- HUD ----
  mm.emplace<FpsHudModule>();  // a real module: measures frames, the app draws it
  {
    Module& m = make(mm, "cps", "CPS", Category::Hud, "Clicks per second");
    hudCommon(m);
    m.addBool("show_right", "Show right button", false);
  }
  {
    Module& m = make(mm, "ping", "Ping", Category::Hud, "Latency to the server");
    hudCommon(m);
    m.addBool("colorize", "Color by quality", true);
  }
  {
    Module& m = make(mm, "armor_hud", "Armor HUD", Category::Hud, "Equipped armor and its durability");
    m.addFloat("scale", "Scale", 1.0f, 0.5f, 3.0f, 0.05f);
    m.addBool("vertical", "Vertical layout", true);
    Setting& dur = m.addBool("durability", "Show durability", true);
    m.addChoice("durability_style", "Durability style", {"Number", "Percent", "Bar"}, 1)
        .showIf([s = &dur] { return s->asBool(); });
    m.addColor("color", "Text color", Color::rgba(255, 255, 255));
  }

  // ---- Utility ----
  mm.emplace<ZoomModule>();  // a real module: the renderer magnifies the picture
  {
    Module& m = make(mm, "fast_inventory", "Fast Inventory", Category::Utility, "Move items quickly");
    m.addChoice("mode", "Mode", {"Tap to move", "Drag to move", "Both"}, 2);
    m.addInt("delay_ms", "Delay (ms)", 20, 0, 200, 5);
  }

  // ---- Visuals ----
  {
    Module& m = make(mm, "block_overlay", "Block Overlay", Category::Visuals, "Highlights the block you look at");
    m.addInt("radius", "Radius (blocks)", 6, 1, 6);
    m.addColor("fill_color", "Fill color", Color::rgba(79, 107, 237, 90));
    Setting& outline = m.addBool("outline", "Outline", true);
    m.addColor("outline_color", "Outline color", Color::rgba(79, 107, 237))
        .showIf([s = &outline] { return s->asBool(); });
    m.addFloat("outline_width", "Outline width", 2.0f, 0.5f, 6.0f, 0.5f)
        .showIf([s = &outline] { return s->asBool(); });
    m.addBool("fade", "Fade between blocks", true);
    Setting& pulse = m.addBool("pulse", "Pulse", false);
    m.addFloat("pulse_speed", "Pulse speed", 1.0f, 0.2f, 4.0f, 0.1f).showIf([s = &pulse] { return s->asBool(); });
  }
  {
    Module& m = make(mm, "target_esp", "Target ESP", Category::Visuals, "Highlights your target (never through blocks)");
    m.addChoice("style", "Style", {"Outline", "Box", "Glow"}, 0);
    m.addColor("color", "Color", Color::rgba(255, 82, 82));
    m.addFloat("thickness", "Thickness", 2.0f, 0.5f, 6.0f, 0.5f);
  }
  {
    Module& m = make(mm, "custom_sky", "Custom Sky", Category::Visuals, "Presets or your own PNG");
    Setting& preset = m.addChoice("preset", "Sky",
                                  {"Sunset", "Midnight", "Aurora", "Candy", "Ocean", "Dawn", "Custom PNG"}, 0);
    m.addText("png", "PNG file", "", 256).showIf([s = &preset] { return s->choiceName() == "Custom PNG"; });
    m.addColor("tint", "Tint", Color::rgba(255, 255, 255));
  }
  {
    Module& m = make(mm, "china_hat", "China Hat", Category::Visuals, "Hat above the player");
    m.addColor("color", "Color", Color::rgba(255, 193, 7));
    m.addFloat("size", "Size", 1.0f, 0.5f, 2.0f, 0.05f);
    m.addFloat("height", "Height", 0.3f, 0.0f, 1.0f, 0.05f);
    m.addBool("spin", "Spin", false);
  }
  {
    Module& m = make(mm, "world_particles", "World Particles", Category::Visuals, "Ambient particles around you");
    m.addChoice("type", "Type", {"Snow", "Rain", "Sparks", "Petals", "Bubbles"}, 0);
    m.addInt("density", "Density", 40, 1, 100);
    m.addColor("color", "Color", Color::rgba(255, 255, 255));
  }

  // ---- Animations ----
  {
    Module& m = make(mm, "waifu_model", "Waifu Model", Category::Animations, "Sword swing and hand animations");
    m.addChoice("swing_style", "Swing style", {"Classic", "Smooth", "Slash", "Stab", "Spin"}, 1);
    m.addFloat("speed", "Speed", 1.0f, 0.2f, 3.0f, 0.05f);
    m.addInt("duration_ms", "Duration (ms)", 350, 100, 1500, 10);
    m.addInt("angle", "Angle (deg)", 70, 10, 180, 5);
    m.addFloat("smoothness", "Smoothness", 0.6f, 0.0f, 1.0f, 0.05f);
    m.addFloat("item_scale", "Item scale", 1.0f, 0.5f, 1.5f, 0.05f);
  }

  // ---- Cosmetics ----
  {
    Module& m = make(mm, "cosmetics", "Cosmetics", Category::Cosmetics, "Capes, hats and other custom items");
    m.addChoice("cape", "Cape", {"None", "Classic", "Wings"}, 0);
    m.addChoice("hat", "Hat", {"None", "Crown", "Halo"}, 0);
  }
}

}  // namespace lumen::demo
