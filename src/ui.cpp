// Drawing: the console-style main menu (EmulationStation-like), settings, pause menu, toasts.
// Everything is built with Dear ImGui draw lists so it scales with the window and costs one draw call batch.
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <span>

#include "app.hpp"
#include "input_map.hpp"
#include "platform.hpp"
#include "touch_pad.hpp"

#include <qrcodegen.hpp>
#include "systems.hpp"
#include "utf8.hpp"

namespace op {
namespace {

constexpr float kPi = 3.14159265f;

ImU32 rgba(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }
ImU32 rgba(Rgb c, int a = 255) { return IM_COL32(c.r, c.g, c.b, a); }
ImU32 with_alpha(ImU32 c, float k) {
  unsigned a = static_cast<unsigned>(((c >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(k, 0.f, 1.f));
  return (c & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
}
ImU32 lerp(ImU32 a, ImU32 b, float t) {
  auto ch = [&](int shift) {
    float x = static_cast<float>((a >> shift) & 0xFF), y = static_cast<float>((b >> shift) & 0xFF);
    return static_cast<ImU32>(x + (y - x) * t) << shift;
  };
  return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | ch(IM_COL32_A_SHIFT);
}

/** Rounded rectangle with a vertical gradient (ImGui has none built in: recolour the vertices). */
void grad_rect(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 top, ImU32 bottom, float r) {
  int v0 = dl->VtxBuffer.Size;
  dl->AddRectFilled(a, b, IM_COL32_WHITE, r);
  for (int i = v0; i < dl->VtxBuffer.Size; ++i) {
    ImDrawVert& v = dl->VtxBuffer[i];
    v.col = lerp(top, bottom, std::clamp((v.pos.y - a.y) / std::max(1.f, b.y - a.y), 0.f, 1.f));
  }
}

void scanlines(ImDrawList* dl, ImVec2 a, ImVec2 b, float step, ImU32 col) {
  for (float y = a.y; y < b.y; y += step) dl->AddLine({a.x, y}, {b.x, y}, col);
}

/** Five-point star from convex pieces (a pentagon and five tips). */
void star(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
  ImVec2 outer[5], inner[5];
  for (int k = 0; k < 5; ++k) {
    float a = -kPi / 2 + k * 2 * kPi / 5;
    outer[k] = {c.x + r * std::cos(a), c.y + r * std::sin(a)};
    float ai = a + kPi / 5;
    inner[k] = {c.x + r * 0.42f * std::cos(ai), c.y + r * 0.42f * std::sin(ai)};
  }
  dl->AddConvexPolyFilled(inner, 5, col);
  for (int k = 0; k < 5; ++k) dl->AddTriangleFilled(outer[k], inner[k], inner[(k + 4) % 5], col);
}

float text_w(ImFont* f, float size, const std::string& s) { return f->CalcTextSizeA(size, FLT_MAX, 0, s.c_str()).x; }

/** Cuts text with "…" so it fits a width. */
std::string fit(ImFont* f, float size, std::string s, float width) {
  if (text_w(f, size, s) <= width) return s;
  std::u32string u = utf8_decode(s);
  while (!u.empty() && text_w(f, size, utf8_encode(u) + "…") > width) u.pop_back();
  return utf8_encode(u) + "…";
}

/** Upper case; Turkish rules (i → İ) only for Turkish text, system names are English ("Super Nintendo"). */
std::string upper(std::string_view s, bool turkish = true) {
  std::u32string u = utf8_decode(s);
  for (auto& c : u) c = turkish || c != U'i' ? upper_tr(c) : U'I';
  return utf8_encode(u);
}

struct CardLook {
  std::string code, full, maker;
  Rgb c1, c2;
};

CardLook look_of(const View& v) {
  if (!v.sys.empty()) {
    const SystemInfo* s = system_by_code(v.sys);
    if (s) return {std::string(s->code), std::string(s->full), std::string(s->maker), s->c1, s->c2};
  }
  switch (v.tab) {
    case Tab::Recent: return {"SON", "Son oynananlar", "OmniPlay", {45, 143, 214}, {10, 36, 80}};
    case Tab::Favorites: return {"FAV", "Favoriler", "OmniPlay", {217, 154, 34}, {74, 42, 6}};
    default: return {"TÜMÜ", "Tüm oyunlar", "OmniPlay", {79, 116, 255}, {20, 28, 110}};
  }
}

void text(ImDrawList* dl, ImFont* f, float size, ImVec2 p, ImU32 col, const std::string& s) {
  dl->AddText(f, size, p, col, s.c_str());
}

}  // namespace

void App::draw_frame(double t) {
  {
    std::lock_guard lock(dialog_mu_);
    for (auto& d : picked_dirs_) add_library_dir(d);
    picked_dirs_.clear();
  }
  if (in_game_) {
    draw_touch();
    if (paused_ && !cheats_open_ && !controller_open_ && !settings_open_) draw_pause();
  } else {
    draw_menu(t);
    if (welcome_) draw_welcome();
  }
  if (settings_open_ && !controller_open_ && !send_open_) draw_settings();
  if (send_open_) draw_send();
  if (rpcs3_help_) draw_rpcs3_help();
  if (controller_open_) draw_controller();
  if (cheats_open_) draw_cheats();
  draw_download();
  draw_toasts(t);
}

void App::draw_card(float x, float y, float w, float h, const View& v, bool selected, float fade) {
  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  const float S = ui_scale_, k = h / (132 * S);
  CardLook L = look_of(v);
  float alpha = selected ? 1.f : std::max(0.38f, 1.f - fade * 0.45f);
  ImVec2 a{x, y}, b{x + w, y + h};
  grad_rect(dl, a, b, with_alpha(rgba(L.c1), alpha), with_alpha(rgba(L.c2), alpha), 10 * S);
  // Multicart label print: a sunburst from the right third and a halftone screen under it, in the card's own ink.
  dl->PushClipRect(a, b, true);
  {
    ImVec2 o{b.x - w * 0.2f, a.y + h * 0.62f};
    float R = w * 1.2f;
    for (int i = 0; i < 24; i += 2) {
      float t0 = i * kPi / 12, t1 = (i + 1) * kPi / 12;
      dl->AddTriangleFilled(o, {o.x + R * std::cos(t0), o.y + R * std::sin(t0)}, {o.x + R * std::cos(t1), o.y + R * std::sin(t1)},
                            rgba(255, 255, 255, static_cast<int>(16 * alpha)));
    }
    const float g = 7 * S * k;
    for (float y = a.y + h * 0.5f; y < b.y; y += g)
      for (float x = a.x + w * 0.55f; x < b.x; x += g) {
        float r = 1.4f * S * k * (y - a.y - h * 0.5f) / (h * 0.5f);
        if (r > 0.3f) dl->AddRectFilled({x - r, y - r}, {x + r, y + r}, rgba(0, 0, 0, static_cast<int>(40 * alpha)));
      }
  }
  dl->PopClipRect();
  scanlines(dl, {a.x + 8 * S, a.y + 2}, {b.x - 8 * S, b.y - 2}, 3 * S, rgba(0, 0, 0, static_cast<int>(22 * alpha)));
  // Signature: the grip notch on the left edge of a cartridge shell.
  float nm = (a.y + b.y) / 2, nh = 14 * S * k;
  dl->AddRectFilled({a.x - 1, nm - nh}, {a.x + 5 * S * k, nm + nh}, rgba(15, 17, 25), 3 * S);
  ImU32 white = with_alpha(rgba(255, 255, 255), alpha), soft = with_alpha(rgba(232, 238, 255), alpha * 0.92f);
  size_t n = view_count(library_, store_, v);
  float fs = f_small_->FontSize * ImGui::GetIO().FontGlobalScale * k;
  text(dl, f_small_, fs, {a.x + 16 * S * k, a.y + 11 * S * k}, soft, L.maker);
  std::string cnt = std::to_string(n) + " oyun";
  float cw = text_w(f_small_, fs, cnt) + 14 * S * k;
  ImVec2 ca{b.x - 14 * S * k - cw, a.y + 9 * S * k};
  dl->AddRectFilled(ca, {ca.x + cw, ca.y + fs + 6 * S * k}, rgba(0, 0, 0, static_cast<int>(95 * alpha)), 5 * S);
  text(dl, f_small_, fs, {ca.x + 7 * S * k, ca.y + 3 * S * k}, white, cnt);
  float big = f_big_->FontSize * ImGui::GetIO().FontGlobalScale * k * 0.95f;
  ImVec2 cp{a.x + 16 * S * k, b.y - 30 * S * k - big};
  text(dl, f_big_, big, {cp.x + 2 * S, cp.y + 4 * S}, rgba(0, 0, 0, static_cast<int>(70 * alpha)), L.code);
  text(dl, f_big_, big, cp, white, L.code);
  text(dl, f_small_, fs, {a.x + 16 * S * k, b.y - 26 * S * k}, soft, fit(f_small_, fs, upper(L.full, v.sys.empty()), w - 32 * S * k));
  if (selected) dl->AddRect(a, b, rgba(255, 255, 255), 10 * S, 0, 3 * S);
}

void App::draw_menu(double t) {
  ImGuiIO& io = ImGui::GetIO();
  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  const float W = io.DisplaySize.x, H = io.DisplaySize.y, S = ui_scale_;
  const float G = io.FontGlobalScale;
  auto views = carousel_views(library_);
  size_t vi = view_index(views, view_);
  view_ = views[vi];
  CardLook look = look_of(view_);

  // Backdrop: a quiet graphite shelf, so the selected cartridge card is the one bright thing on screen.
  // A faint print-dot screen fades in toward the corners (the multicart label lives inside the card).
  dl->AddRectFilledMultiColor({0, 0}, {W, H}, rgba(16, 18, 26), rgba(16, 18, 26), rgba(10, 11, 16), rgba(10, 11, 16));
  {
    const float gap = 12 * S, dot = std::max(1.f, 1.5f * S);
    for (float y = gap; y < H; y += gap) {
      float ey = std::abs(y / H - 0.5f) * 2;
      for (float x = gap; x < W; x += gap) {
        float e = std::max(std::abs(x / W - 0.5f) * 2, ey);
        if (e < 0.72f) continue;
        int a = static_cast<int>((e - 0.72f) / 0.28f * 16);
        dl->AddRectFilled({x, y}, {x + dot, y + dot}, rgba(255, 255, 255, a));
      }
    }
  }

  // Header: logo, version, drop hint.
  float lx = 32 * S, ly = 16 * S, lh = 40 * S;
  if (logo_mark_) {
    float mw = lh * mark_w_ / mark_h_;
    dl->AddImage(static_cast<ImTextureID>(logo_mark_), {lx, ly}, {lx + mw, ly + lh});
    lx += mw + 12 * S;
  }
  if (logo_word_) {
    float wh = lh * 0.42f, ww = wh * word_w_ / word_h_;
    dl->AddImage(static_cast<ImTextureID>(logo_word_), {lx, ly + (lh - wh) / 2}, {lx + ww, ly + (lh + wh) / 2});
    lx += ww + 12 * S;
  }
  const float fu = f_ui_->FontSize * G, fsm = f_small_->FontSize * G;
  text(dl, f_ui_, fu, {lx, ly + (lh - fu) / 2}, rgba(160, 165, 178), "v" OMNIPLAY_VERSION);
  std::string update;
  {
    std::lock_guard lock(update_mu_);
    if (!update_version_.empty()) update = "Yeni sürüm " + update_version_ + " hazır — F10 ile güncelle";
  }
  if (!update.empty()) {
    float uw = text_w(f_ui_, fu, update) + 24 * S;
    ImVec2 ua{W - 32 * S - uw, ly + (lh - fu) / 2 - 5 * S}, ub{W - 32 * S, ly + (lh + fu) / 2 + 5 * S};
    dl->AddRectFilled(ua, ub, rgba(120, 240, 170), 6 * S);
    text(dl, f_ui_, fu, {ua.x + 12 * S, ly + (lh - fu) / 2}, rgba(10, 30, 20), update);
  } else if (!platform::kMobile && !touch_ && !tv_) {
    std::string hint = "ROM'u ya da klasörü pencereye sürükle bırak";
    text(dl, f_ui_, fu, {W - 32 * S - text_w(f_ui_, fu, hint), ly + (lh - fu) / 2}, rgba(160, 165, 178), hint);
  }

  // Invisible full-screen window: mouse clicks on cards, rows and buttons.
  ImGui::SetNextWindowPos({0, 0});
  ImGui::SetNextWindowSize({W, H});
  ImGui::Begin("##menu", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse);
  auto hit = [&](const char* id, ImVec2 a, ImVec2 b) {
    ImGui::SetCursorScreenPos(a);
    return ImGui::InvisibleButton(id, {std::max(1.f, b.x - a.x), std::max(1.f, b.y - a.y)});
  };

  if (platform::kMobile || touch_ || tv_) {  // phones and TVs: no drag and drop, so a button opens the system file picker
    const char* label = "+  Oyun ekle";
    float bw = text_w(f_ui_, fu, label) + 36 * S;
    ImVec2 ba{W - 32 * S - bw, ly + 2 * S}, bb{W - 32 * S, ly + lh - 2 * S};
    float sw = lh - 4 * S;
    ImVec2 sa{ba.x - 12 * S - sw, ba.y}, sb{ba.x - 12 * S, bb.y};  // settings (gear-less: three bars)
    dl->AddRectFilled(ba, bb, rgba(255, 255, 255), 6 * S);
    text(dl, f_ui_, fu, {ba.x + 18 * S, (ba.y + bb.y - fu) / 2}, rgba(18, 20, 28), label);
    dl->AddRectFilled(sa, sb, rgba(14, 16, 22, 230), 6 * S);
    dl->AddRect(sa, sb, rgba(255, 255, 255, 30), 6 * S);
    for (int i = -1; i <= 1; ++i) {
      float yy = (sa.y + sb.y) / 2 + i * 7 * S;
      dl->AddLine({sa.x + 10 * S, yy}, {sb.x - 10 * S, yy}, rgba(240, 244, 255), 2.5f * S);
    }
    if (hit("addgames", ba, bb)) tv_ ? open_send() : platform::pick_games();
    if (hit("settings", sa, sb)) settings_open_ = true;
  }

  // System carousel: the centre card slides smoothly to the selected one.
  float target = static_cast<float>(vi);
  if (std::abs(carousel_pos_ - target) > 3) carousel_pos_ = target;
  carousel_pos_ += (target - carousel_pos_) * std::min(1.f, io.DeltaTime * 12.f);
  const float cw = std::min(380 * S, W * 0.34f), ch = 132 * S, cy = 70 * S, step = cw + 28 * S;
  for (size_t k = 0; k < views.size(); ++k) {
    float off = static_cast<float>(k) - carousel_pos_;
    if (std::abs(off) > 2.6f) continue;
    float sc = 1.f - std::min(1.f, std::abs(off)) * 0.16f;
    float w = cw * sc, h = ch * sc;
    float x = W / 2 + off * step - w / 2, y = cy + (ch - h) / 2;
    draw_card(x, y, w, h, views[k], k == vi, std::abs(off));
    ImGui::PushID(static_cast<int>(k));
    if (hit("card", {x, y}, {x + w, y + h})) set_view(k);
    ImGui::PopID();
  }
  for (int d : {-1, 1}) {
    float x = d < 0 ? 26 * S : W - 26 * S, y = cy + ch / 2;
    dl->AddTriangleFilled({x - 8 * S * d, y - 15 * S}, {x + 8 * S * d, y}, {x - 8 * S * d, y + 15 * S}, rgba(240, 244, 255));
    ImGui::PushID(d + 10);
    if (hit("arrow", {x - 22 * S, y - 32 * S}, {x + 22 * S, y + 32 * S})) step_view(d);
    ImGui::PopID();
  }

  // Game list (left) and detail (right).
  auto list = games();
  const float top = cy + ch + 22 * S, foot = 40 * S;
  const float det_w = std::max(300 * S, std::min(440 * S, W * 0.34f));
  ImVec2 la{32 * S, top}, lb{W - 32 * S - det_w - 16 * S, H - foot - 14 * S};
  dl->AddRectFilled(la, lb, rgba(20, 22, 30, 240), 10 * S);
  dl->AddRect(la, lb, rgba(255, 255, 255, 20), 10 * S);
  std::string name = view_.sys.empty() ? look.full : std::string(system_by_code(view_.sys)->full);
  text(dl, f_small_, fsm, {la.x + 18 * S, la.y + 14 * S}, rgba(160, 165, 178),
       upper(name, view_.sys.empty()) + "  ·  " + std::to_string(list.size()));
  bool blink = static_cast<int>(t * 2) % 2;
  std::string q = query_.empty() ? "Aramak için yaz…" : "Ara: " + query_ + (blink ? "_" : " ");
  float qw = std::max(210 * S, text_w(f_ui_, fu, q) + 26 * S);
  ImVec2 qa{lb.x - 14 * S - qw, la.y + 8 * S}, qb{lb.x - 14 * S, la.y + 38 * S};
  dl->AddRectFilled(qa, qb, rgba(14, 16, 22), 6 * S);
  dl->AddRect(qa, qb, query_.empty() ? rgba(255, 255, 255, 24) : rgba(143, 208, 255, 200), 6 * S);
  text(dl, f_ui_, fu, {qa.x + 12 * S, qa.y + (qb.y - qa.y - fu) / 2}, query_.empty() ? rgba(118, 123, 136) : rgba(240, 244, 255), q);
  dl->AddLine({la.x, la.y + 46 * S}, {lb.x, la.y + 46 * S}, rgba(255, 255, 255, 20));
  if (platform::kMobile && hit("search", qa, qb)) {
    text_input_ = !text_input_;
    if (text_input_) SDL_StartTextInput(window_);
    else SDL_StopTextInput(window_);
  }

  const float row_h = 40 * S, rows_top = la.y + 52 * S;
  int visible = std::max(3, static_cast<int>((lb.y - rows_top - 6 * S) / row_h));
  int n = static_cast<int>(list.size());
  sel_ = std::clamp(sel_, 0, std::max(0, n - 1));
  if (sel_ < scroll_) scroll_ = sel_;
  if (sel_ >= scroll_ + visible) scroll_ = sel_ - visible + 1;
  scroll_ = std::clamp(scroll_, 0, std::max(0, n - visible));
  if (ImGui::IsMouseHoveringRect(la, lb) && io.MouseWheel != 0) move_selection(io.MouseWheel > 0 ? -3 : 3);
  for (int i = 0; i < visible && scroll_ + i < n; ++i) {
    int idx = scroll_ + i;
    const Game& g = list[idx];
    const SystemInfo* sys = system_by_code(g.system);
    Rgb c1 = sys ? sys->c1 : Rgb{79, 116, 255};
    ImVec2 ra{la.x + 1, rows_top + i * row_h}, rb{lb.x - 1, rows_top + (i + 1) * row_h};
    bool selected = idx == sel_;
    if (selected) {
      dl->AddRectFilled(ra, rb, rgba(255, 255, 255, 18));
      dl->AddRectFilled(ra, {ra.x + 4 * S, rb.y}, rgba(c1));
    } else if (i) {
      dl->AddLine({ra.x + 14 * S, ra.y}, {rb.x - 14 * S, ra.y}, rgba(255, 255, 255, 12));
    }
    float cyr = (ra.y + rb.y) / 2;
    ImVec2 ta{ra.x + 16 * S, cyr - 10 * S}, tb{ra.x + 66 * S, cyr + 10 * S};
    dl->AddRectFilled(ta, tb, rgba(c1), 5 * S);
    float tw = text_w(f_small_, fsm, g.system);
    text(dl, f_small_, fsm, {(ta.x + tb.x - tw) / 2, cyr - fsm / 2}, rgba(255, 255, 255), g.system);
    float right = rb.x - 16 * S;
    if (store_.is_favorite(g.path)) {
      star(dl, {right - 8 * S, cyr}, 8 * S, rgba(255, 212, 90));
      right -= 26 * S;
    }
    auto it = store_.stats.find(g.path);
    std::string pt = fmt_playtime(it == store_.stats.end() ? 0 : it->second.secs);
    if (!pt.empty()) {
      float pw = text_w(f_ui_, fu, pt);
      text(dl, f_ui_, fu, {right - pw, cyr - fu / 2}, selected ? rgba(235, 240, 255) : rgba(160, 165, 178), pt);
      right -= pw + 16 * S;
    }
    float tx = ra.x + 80 * S;
    text(dl, f_ui_, fu, {tx, cyr - fu / 2}, rgba(240, 244, 255), fit(f_ui_, fu, g.title, right - tx));
    ImGui::PushID(idx + 1000);
    if (hit("row", ra, rb)) {
      if (selected) start_game(g.path);
      else sel_ = idx;
    }
    ImGui::PopID();
  }
  if (n > visible) {
    float bar_h = std::max(24 * S, (lb.y - rows_top - 8 * S) * visible / n);
    float bar_y = rows_top + (lb.y - rows_top - 8 * S - bar_h) * scroll_ / std::max(1, n - visible);
    dl->AddRectFilled({lb.x - 7 * S, bar_y}, {lb.x - 4 * S, bar_y + bar_h}, rgba(255, 255, 255, 60), 2 * S);
  }
  if (!n) {
    std::string msg = !query_.empty() ? "'" + query_ + "' ile eşleşen oyun yok (ESC aramayı temizler)"
                      : library_.empty() && view_.tab == Tab::All
                          ? tv_ ? "Kütüphane boş: OK'a bas, oyunları telefonundan gönder"
                          : (touch_ ? "Kütüphane boş: sağ üstteki + Oyun ekle ile oyun dosyalarını seç"
                                               : "Kütüphane boş: oyun klasörünü pencereye sürükle ya da F3 > Klasör ekle")
                      : view_.tab == Tab::Favorites ? "Favori yok: bir oyunda F2 (kolda Y) ile ekle"
                                                    : "Burada henüz oyun yok";
    msg = fit(f_ui_, fu, msg, lb.x - la.x - 40 * S);
    float mw = text_w(f_ui_, fu, msg);
    text(dl, f_ui_, fu, {(la.x + lb.x - mw) / 2, (rows_top + lb.y) / 2 - fu / 2}, rgba(160, 165, 178), msg);
  }
  draw_detail(lb.x + 16 * S, top, det_w, lb.y - top, n ? &list[sel_] : nullptr);
  ImGui::End();
  draw_hints(H - foot, foot, false);
}

void App::draw_detail(float x, float y, float w, float h, const Game* g) {
  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  const float S = ui_scale_, G = ImGui::GetIO().FontGlobalScale;
  dl->AddRectFilled({x, y}, {x + w, y + h}, rgba(20, 22, 30, 240), 10 * S);
  dl->AddRect({x, y}, {x + w, y + h}, rgba(255, 255, 255, 20), 10 * S);
  if (!g) return;
  const SystemInfo* sys = system_by_code(g->system);
  Rgb c1 = sys ? sys->c1 : Rgb{79, 116, 255}, c2 = sys ? sys->c2 : Rgb{20, 28, 110};
  const float pad = 18 * S, fu = f_ui_->FontSize * G, fsm = f_small_->FontSize * G, ft = f_title_->FontSize * G;
  // "Box art" made from the system colours and the title's initials.
  float cw = w - 2 * pad, chh = std::min(cw * 0.62f, std::max(90 * S, h - 250 * S));
  ImVec2 a{x + pad, y + pad}, b{x + pad + cw, y + pad + chh};
  grad_rect(dl, a, b, rgba(c1), rgba(c2), 8 * S);
  float band = chh * 0.2f;
  dl->AddRectFilled(a, {b.x, a.y + band}, rgba(0, 0, 0, 70), 8 * S, ImDrawFlags_RoundCornersTop);
  scanlines(dl, {a.x + 2, a.y + band}, {b.x - 2, b.y - 2}, 3 * S, rgba(0, 0, 0, 20));
  float cs = std::min(band * 0.62f, ft);
  float cw2 = text_w(f_title_, cs, g->system);
  text(dl, f_title_, cs, {(a.x + b.x - cw2) / 2, a.y + (band - cs) / 2}, rgba(255, 255, 255), g->system);
  std::string ini = initials(g->title);
  float is = std::min((chh - band) * 0.55f, f_big_->FontSize * G * 1.2f);
  float iw = text_w(f_big_, is, ini);
  ImVec2 ip{(a.x + b.x - iw) / 2, a.y + band + (chh - band - is) / 2};
  text(dl, f_big_, is, {ip.x + 2 * S, ip.y + 4 * S}, rgba(0, 0, 0, 80), ini);
  text(dl, f_big_, is, ip, rgba(255, 255, 255), ini);
  dl->AddRect(a, b, rgba(255, 255, 255, 60), 8 * S);

  float yy = b.y + 14 * S;
  bool last = !store_.settings.recent.empty() && store_.settings.recent.front() == g->path;
  std::string kicker = last ? "KALDIĞIN YERDEN DEVAM ET" : upper(sys ? sys->full : g->system, false);
  text(dl, f_small_, fsm, {x + pad, yy}, rgba(143, 208, 255), fit(f_small_, fsm, kicker, cw));
  yy += fsm + 8 * S;
  dl->PushClipRect({x + pad, yy}, {x + w - pad, yy + ft * 2.3f}, true);
  dl->AddText(f_title_, ft, {x + pad, yy}, rgba(240, 244, 255), g->title.c_str(), nullptr, cw);
  dl->PopClipRect();
  float title_h = f_title_->CalcTextSizeA(ft, FLT_MAX, cw, g->title.c_str()).y;
  yy += std::min(title_h, ft * 2.3f) + 8 * S;
  auto it = store_.stats.find(g->path);
  PlayStats ps = it == store_.stats.end() ? PlayStats{} : it->second;
  std::error_code ec;
  auto bytes = std::filesystem::file_size(path_from_utf8(g->path), ec);
  std::string size = ec ? "—" : bytes < 1048576 ? std::to_string(bytes / 1024) + " KB"
                                               : std::to_string(bytes / 1048576) + "." + std::to_string(bytes % 1048576 * 10 / 1048576) + " MB";
  std::string played = fmt_playtime(ps.secs);
  const std::pair<const char*, std::string> rows[] = {{"Oynama", played.empty() ? "hiç oynanmadı" : played},
                                                      {"Son", fmt_ago(ps.last, std::time(nullptr))},
                                                      {"Boyut", size}};
  for (auto& [label, value] : rows) {
    if (yy + 28 * S > y + h - 66 * S) break;
    text(dl, f_ui_, fu, {x + pad, yy}, rgba(160, 165, 178), label);
    text(dl, f_ui_, fu, {x + w - pad - text_w(f_ui_, fu, value), yy}, rgba(240, 244, 255), value);
    yy += 28 * S;
    dl->AddLine({x + pad, yy - 4 * S}, {x + w - pad, yy - 4 * S}, rgba(255, 255, 255, 12));
  }
  // OYNA + favourite buttons.
  ImVec2 pa{x + pad, y + h - pad - 46 * S}, pb{x + w - pad - 58 * S, y + h - pad};
  bool hov = ImGui::IsMouseHoveringRect(pa, pb);
  dl->AddRectFilled(pa, pb, hov ? rgba(226, 228, 234) : rgba(244, 245, 248), 6 * S);
  float ps_ = f_title_->FontSize * G * 0.8f, lw = text_w(f_title_, ps_, "OYNA"), tri = 14 * S;
  float sx = (pa.x + pb.x - (lw + tri + 10 * S)) / 2, mid = (pa.y + pb.y) / 2;
  dl->AddTriangleFilled({sx, mid - 9 * S}, {sx + tri, mid}, {sx, mid + 9 * S}, rgba(18, 20, 28));
  text(dl, f_title_, ps_, {sx + tri + 10 * S, mid - ps_ / 2}, rgba(18, 20, 28), "OYNA");
  ImGui::SetCursorScreenPos(pa);
  if (ImGui::InvisibleButton("play", {pb.x - pa.x, pb.y - pa.y})) start_game(g->path);
  bool fav = store_.is_favorite(g->path);
  ImVec2 fa{pb.x + 12 * S, pa.y}, fb{x + w - pad, pb.y};
  dl->AddRect(fa, fb, fav ? rgba(255, 212, 90) : rgba(255, 255, 255, 40), 6 * S, 0, 2 * S);
  star(dl, {(fa.x + fb.x) / 2, (fa.y + fb.y) / 2}, 11 * S, fav ? rgba(255, 212, 90) : rgba(150, 155, 168));
  ImGui::SetCursorScreenPos(fa);
  if (ImGui::InvisibleButton("fav", {fb.x - fa.x, fb.y - fa.y})) {
    store_.toggle_favorite(g->path);
    store_.save();
  }
}

void App::draw_hints(float y, float h, bool in_game) {
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const float S = ui_scale_, W = ImGui::GetIO().DisplaySize.x, fsm = f_small_->FontSize * ImGui::GetIO().FontGlobalScale,
              fu = f_ui_->FontSize * ImGui::GetIO().FontGlobalScale;
  dl->AddRectFilled({0, y}, {W, y + h}, rgba(10, 11, 16));
  dl->AddLine({0, y}, {W, y}, rgba(255, 255, 255, 16));
  static const std::pair<const char*, const char*> desktop[] = {
      {"YÖN", "Oyun"}, {"← →", "Sistem"}, {"ENTER", "Oyna"}, {"F2", "Favori"},
      {"F3", "Ayarlar"}, {"F11", "Tam ekran"}, {"ESC", "Çıkış"}};
  static const std::pair<const char*, const char*> gamepad[] = {
      {"D-PAD", "Oyun"}, {"LB  RB", "Sistem"}, {"A", "Oyna"}, {"Y", "Favori"}, {"B", "Aramayı temizle"}, {"START", "Ayarlar"}};
  static const std::pair<const char*, const char*> phone[] = {
      {"1×", "Seç"}, {"2×", "Oyna"}, {"< >", "Sistem"}, {"+", "Oyun ekle"}, {"GERİ", "Duraklat"}};
  static const std::pair<const char*, const char*> remote[] = {
      {"↑ ↓", "Oyun"}, {"← →", "Sistem"}, {"OK", "Oyna"}, {"GERİ", "Menü"}};
  bool small = (platform::kMobile || touch_) && !pad_active_;
  using Hints = std::span<const std::pair<const char*, const char*>>;
  Hints menu = pad_active_ ? Hints(gamepad) : tv_ ? Hints(remote) : small ? Hints(phone) : Hints(desktop);
  float total = 0;
  for (auto& [k, l] : menu) total += text_w(f_small_, fsm, k) + 16 * S + 8 * S + text_w(f_ui_, fu, l) + 22 * S;
  float x = std::max(12 * S, (W - total) / 2), mid = y + h / 2;
  for (auto& [k, l] : menu) {
    float kw = text_w(f_small_, fsm, k);
    dl->AddRectFilled({x, mid - 11 * S}, {x + kw + 16 * S, mid + 11 * S}, rgba(255, 255, 255), 11 * S);
    text(dl, f_small_, fsm, {x + 8 * S, mid - fsm / 2}, rgba(18, 20, 28), k);
    x += kw + 24 * S;
    text(dl, f_ui_, fu, {x, mid - fu / 2}, rgba(160, 165, 178), l);
    x += text_w(f_ui_, fu, l) + 22 * S;
  }
  (void)in_game;
}

void App::draw_touch() {
  if (!touch_ || pad_active_ || paused_) return;
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  ImVec2 d = ImGui::GetIO().DisplaySize;
  const float fsm = f_small_->FontSize * ImGui::GetIO().FontGlobalScale;
  for (const TouchButton& b : touch_layout(d.x, d.y)) {
    if (b.id == kTouchDpad) {
      dl->AddCircleFilled({b.x, b.y}, b.r, rgba(255, 255, 255, 34), 48);
      dl->AddCircle({b.x, b.y}, b.r, rgba(255, 255, 255, 90), 48, 2);
      const int dirs[4] = {kUp, kRight, kDown, kLeft};
      for (int k = 0; k < 4; ++k) {
        float a = -kPi / 2 + k * kPi / 2;
        float cx = b.x + std::cos(a) * b.r * 0.62f, cy = b.y + std::sin(a) * b.r * 0.62f;
        bool on = touch_mask_ & (1u << dirs[k]);
        ImVec2 tip{cx + std::cos(a) * b.r * 0.2f, cy + std::sin(a) * b.r * 0.2f};
        ImVec2 l{cx + std::cos(a + 2.1f) * b.r * 0.17f, cy + std::sin(a + 2.1f) * b.r * 0.17f};
        ImVec2 r{cx + std::cos(a - 2.1f) * b.r * 0.17f, cy + std::sin(a - 2.1f) * b.r * 0.17f};
        dl->AddTriangleFilled(tip, l, r, on ? rgba(143, 208, 255, 255) : rgba(255, 255, 255, 170));
      }
      continue;
    }
    bool on = b.id == kTouchPause ? false : (touch_mask_ & (1u << b.id)) != 0;
    // Dark fill so the labels stay readable over a bright game picture.
    ImU32 fill = on ? rgba(143, 208, 255, 190) : rgba(8, 10, 30, 150), edge = rgba(255, 255, 255, on ? 230 : 140);
    float tw = text_w(f_small_, fsm, b.label);
    if (b.pill) {
      ImVec2 a{b.x - b.r, b.y - b.r * 0.45f}, c{b.x + b.r, b.y + b.r * 0.45f};
      dl->AddRectFilled(a, c, fill, b.r);
      dl->AddRect(a, c, edge, b.r, 0, 1.5f);
    } else {
      dl->AddCircleFilled({b.x, b.y}, b.r, fill, 32);
      dl->AddCircle({b.x, b.y}, b.r, edge, 32, 2);
    }
    text(dl, f_small_, fsm, {b.x - tw / 2, b.y - fsm / 2}, rgba(255, 255, 255, 230), b.label);
  }
}

void App::open_send() {
  std::string games = path_to_utf8(data_dir_ / "games");
  auto& dirs = store_.settings.library_dirs;
  if (std::ranges::find(dirs, games) == dirs.end()) {
    dirs.push_back(games);
    store_.save();
  }
  if (send_.running() || send_.start(data_dir_ / "games")) {
    send_open_ = true;
    settings_open_ = false;
  } else {
    toast("Ağ bağlantısı açılamadı", 4);
  }
}

void App::draw_rpcs3_help() {
  ImGuiIO& io = ImGui::GetIO();
  const float S = ui_scale_;
  ImGui::SetNextWindowPos({io.DisplaySize.x / 2, io.DisplaySize.y / 2}, ImGuiCond_Always, {0.5f, 0.5f});
  ImGui::SetNextWindowSize({std::min(760 * S, io.DisplaySize.x - 40), 0});
  ImGui::PushFont(f_ui_);
  bool open = true;
  ImGui::Begin("PS3 sistem yazılımı", &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
  ImGui::PushFont(f_title_);
  ImGui::TextUnformatted("Bir kez PS3 sistem yazılımını kur");
  ImGui::PopFont();
  ImGui::PushTextWrapPos(0);
  ImGui::TextUnformatted("PS3 oyunlarını açan RPCS3, Sony'nin PS3 sistem yazılımına ihtiyaç duyar. Onu sadece Sony dağıtabildiği "
                         "için OmniPlay indiremez; ama 2 dakikalık bir iş:");
  ImGui::Spacing();
  ImGui::TextUnformatted("1. playstation.com'da \"PS3 sistem yazılımı güncellemesi\" sayfasından PS3UPDAT.PUP dosyasını indir.");
  ImGui::TextUnformatted("2. Az önce açılan RPCS3 penceresinde: File > Install Firmware > PS3UPDAT.PUP.");
  ImGui::TextUnformatted("3. Kurulum bitince RPCS3'ü kapat ve oyunu OmniPlay'den yeniden aç.");
  ImGui::PopTextWrapPos();
  ImGui::Spacing();
  if (ImGui::Button("Sony'nin sayfasını aç")) SDL_OpenURL("https://www.playstation.com/tr-tr/support/hardware/ps3/system-software/");
  ImGui::SameLine();
  if (ImGui::Button("Tamam")) open = false;
  ImGui::End();
  ImGui::PopFont();
  if (!open) rpcs3_help_ = false;
}

void App::draw_send() {
  ImGuiIO& io = ImGui::GetIO();
  const float S = ui_scale_;
  ImGui::SetNextWindowPos({io.DisplaySize.x / 2, io.DisplaySize.y / 2}, ImGuiCond_Always, {0.5f, 0.5f});
  ImGui::SetNextWindowSize({std::min(860 * S, io.DisplaySize.x - 40), std::min(470 * S, io.DisplaySize.y - 40)});
  ImGui::PushFont(f_ui_);
  bool open = true;
  ImGui::Begin("Telefondan oyun gönder", &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
  std::string url = send_.url();
  // QR code of the address: dark modules on white with a quiet zone, readable from across the room.
  qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(url.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
  const int n = qr.getSize(), quiet = 2;
  const float side = std::min(330 * S, ImGui::GetContentRegionAvail().y - 4 * S), cell = side / static_cast<float>(n + 2 * quiet);
  ImVec2 at = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(at, {at.x + side, at.y + side}, IM_COL32_WHITE, 8 * S);
  for (int y = 0; y < n; ++y)
    for (int x = 0; x < n; ++x)
      if (qr.getModule(x, y)) {
        ImVec2 a{at.x + (x + quiet) * cell, at.y + (y + quiet) * cell};
        dl->AddRectFilled(a, {a.x + cell + 0.5f, a.y + cell + 0.5f}, IM_COL32(5, 8, 36, 255));
      }
  ImGui::Dummy({side, side});
  ImGui::SameLine(0, 28 * S);
  ImGui::BeginGroup();
  ImGui::PushFont(f_title_);
  ImGui::TextUnformatted("Telefonunla QR kodu okut");
  ImGui::PopFont();
  ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
  ImGui::TextUnformatted("Ya da aynı Wi-Fi'deki bir telefonda veya bilgisayarda tarayıcıya şunu yaz:");
  ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.56f, 0.82f, 1.f, 1.f));
  ImGui::TextUnformatted(url.c_str());
  ImGui::PopStyleColor();
  ImGui::TextUnformatted("Açılan sayfada oyun dosyalarını seç: buraya gelir ve kütüphanede görünür. "
                         "Bu pencere kapanınca gönderme de kapanır.");
  ImGui::PopTextWrapPos();
  ImGui::Spacing();
  std::string cur = send_.current();
  if (!cur.empty()) {
    ImGui::Text("Geliyor: %s", cur.c_str());
    ImGui::ProgressBar(send_.current_progress(), {-1, 0});
  }
  auto got = send_.received();
  if (!got.empty()) {
    ImGui::Text("Gelen oyunlar (%zu):", got.size());
    for (auto it = got.rbegin(); it != got.rend() && it - got.rbegin() < 5; ++it) ImGui::BulletText("%s", it->c_str());
  }
  ImGui::Spacing();
  if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
  if (ImGui::Button("Bitti", {160 * S, 0})) open = false;
  ImGui::EndGroup();
  ImGui::End();
  ImGui::PopFont();
  if (!open) {
    send_open_ = false;
    send_.stop();
  }
}

void App::pick_folder() {
  SDL_ShowOpenFolderDialog(
      [](void* self, const char* const* files, int) {
        if (!files) return;
        auto* app = static_cast<App*>(self);
        std::lock_guard lock(app->dialog_mu_);
        for (; *files; ++files) app->picked_dirs_.emplace_back(*files);
      },
      this, window_, nullptr, false);
}

void App::draw_settings() {
  ImGuiIO& io = ImGui::GetIO();
  const float S = ui_scale_;
  ImGui::SetNextWindowPos({io.DisplaySize.x / 2, io.DisplaySize.y / 2}, ImGuiCond_Always, {0.5f, 0.5f});
  ImGui::SetNextWindowSize({std::min(720 * S, io.DisplaySize.x - 40), std::min(600 * S, io.DisplaySize.y - 40)});
  ImGui::PushFont(f_ui_);
  if (!ImGui::Begin("Ayarlar", &settings_open_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
    ImGui::End();
    ImGui::PopFont();
    return;
  }
  bool changed = false;
  ImGui::SeparatorText("KÜTÜPHANE");
  if (ImGui::Button("Telefondan oyun gönder…")) open_send();
  ImGui::SameLine();
  ImGui::TextDisabled("aynı Wi-Fi'deki telefondan ya da bilgisayardan");
  auto& dirs = store_.settings.library_dirs;
  if (dirs.empty()) ImGui::TextDisabled("Henüz oyun klasörü yok.");
  for (size_t i = 0; i < dirs.size(); ++i) {
    ImGui::PushID(static_cast<int>(i));
    if (ImGui::SmallButton("Kaldır")) {
      dirs.erase(dirs.begin() + static_cast<long>(i));
      changed = true;
      ImGui::PopID();
      rescan();
      break;
    }
    ImGui::SameLine();
    ImGui::TextUnformatted(dirs[i].c_str());
    ImGui::PopID();
  }
  if (platform::kMobile ? ImGui::Button("Oyun ekle…") : ImGui::Button("Oyun klasörü ekle…"))
    platform::kMobile ? platform::pick_games() : pick_folder();
  ImGui::SameLine();
  if (ImGui::Button("Yenile (F5)")) rescan();
  ImGui::SameLine();
  ImGui::TextDisabled("%zu oyun", library_.size());
  // Games sent or picked into the app's own folder can only be removed here (a phone or TV cannot reach that folder).
  auto list = games();
  if (sel_ >= 0 && sel_ < static_cast<int>(list.size()) && path_from_utf8(list[static_cast<size_t>(sel_)].path).parent_path() == data_dir_ / "games") {
    const Game g = list[static_cast<size_t>(sel_)];
    const bool sure = delete_asked_ == g.path;
    if (ImGui::Button(((sure ? "Emin misin? Silmek için tekrar bas: " : "Seçili oyunu sil: ") + g.title + "###delgame").c_str())) {
      if (sure) delete_game(g.path);
      else delete_asked_ = g.path;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("kayıtların kalır");
  }

  ImGui::SeparatorText("GÖRÜNTÜ");
  static const char* ids[] = {"sharp", "smooth", "crt"};
  static const char* names[] = {"Keskin piksel", "Yumuşak", "CRT tüplü TV"};
  for (int i = 0; i < 3; ++i) {
    if (i) ImGui::SameLine();
    if (ImGui::RadioButton(names[i], store_.settings.shader == ids[i])) {
      store_.settings.shader = ids[i];
      load_shader();
      changed = true;
    }
  }
  bool fs_on = SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN;
  if (!platform::kMobile && ImGui::Checkbox("Tam ekran (F11)", &fs_on)) {
    SDL_SetWindowFullscreen(window_, fs_on);
    store_.settings.fullscreen = fs_on;
    changed = true;
  }
  ImGui::SameLine();
  if (ImGui::Checkbox("Dikey senkron (VSync)", &store_.settings.vsync)) {
    SDL_GL_SetSwapInterval(store_.settings.vsync ? 1 : 0);
    changed = true;
  }
  ImGui::TextUnformatted("En-boy oranı:");
  static const char* aspects[] = {"orijinal", "4:3", "doldur"};
  static const char* aspect_names[] = {"Orijinal", "4:3", "Ekranı doldur"};
  for (int i = 0; i < 3; ++i) {
    ImGui::SameLine();
    if (ImGui::RadioButton(aspect_names[i], store_.settings.aspect == aspects[i])) {
      store_.settings.aspect = aspects[i];
      changed = true;
    }
  }

  ImGui::SeparatorText("KONTROLLER");
  if (ImGui::Button("Tuş atama, 2. oyuncu, titreşim…")) controller_open_ = true;
  ImGui::SameLine();
  ImGui::TextDisabled("%zu kol takılı", pads_.size());

  ImGui::SeparatorText("SES");
  ImGui::SetNextItemWidth(320 * S);
  if (ImGui::SliderInt("Ses seviyesi", &store_.settings.volume, 0, 100, "%%%d")) {
    if (audio_) SDL_SetAudioStreamGain(audio_, store_.settings.volume / 100.0f);
    changed = true;
  }

  {
    const char* cur = store_.settings.audio_device.empty() ? "Sistem varsayılanı" : store_.settings.audio_device.c_str();
    ImGui::SetNextItemWidth(320 * S);
    if (ImGui::BeginCombo("Ses çıkışı", cur)) {
      if (ImGui::Selectable("Sistem varsayılanı", store_.settings.audio_device.empty())) {
        store_.settings.audio_device.clear();
        changed = true;
      }
      int n = 0;
      if (SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&n)) {
        for (int i = 0; i < n; ++i) {
          const char* name = SDL_GetAudioDeviceName(ids[i]);
          if (name && ImGui::Selectable(name, store_.settings.audio_device == name)) {
            store_.settings.audio_device = name;
            changed = true;
          }
        }
        SDL_free(ids);
      }
      ImGui::EndCombo();
      if (changed && in_game_) open_audio();
    }
  }

  ImGui::SeparatorText("ÇEKİRDEKLER");
  if (!platform::kMobile)  // phones carry their cores inside the app
    changed |= ImGui::Checkbox("Eksik çekirdeği otomatik indir (libretro buildbot)", &store_.settings.auto_download);
  if (!cores_buf_[0] && !store_.settings.cores_dir.empty())
    SDL_strlcpy(cores_buf_, store_.settings.cores_dir.c_str(), sizeof cores_buf_);
  ImGui::SetNextItemWidth(-1);
  if (!platform::kMobile && ImGui::InputTextWithHint("##cores", "Çekirdek klasörü (boşsa uygulamanın yanındaki cores\\)", cores_buf_, sizeof cores_buf_)) {
    store_.settings.cores_dir = cores_buf_;
    changed = true;
  }
  if (ImGui::BeginTable("cores", 3, ImGuiTableFlags_SizingStretchProp)) {
    for (const auto& s : all_systems()) {
      std::string file = core_file_name(s);
      bool ok = !find_core(file).empty();
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(std::string(s.code).c_str());
      ImGui::TableNextColumn();
      ImGui::TextDisabled("%s", file.c_str());
      ImGui::TableNextColumn();
      if (ok) ImGui::TextColored({0.47f, 0.9f, 0.59f, 1}, "hazır");
      else ImGui::TextColored({1.f, 0.48f, 0.44f, 1}, "yok");
    }
    ImGui::EndTable();
  }

  if (!platform::kMobile) {  // PS2 and updates: desktop only
  ImGui::SeparatorText("PS2");
  if (ImGui::RadioButton("OmniPlay içinde", store_.settings.ps2_mode == "icinde")) {
    store_.settings.ps2_mode = "icinde";
    changed = true;
  }
  ImGui::SameLine();
  if (ImGui::RadioButton("PCSX2 ile", store_.settings.ps2_mode == "pcsx2")) {
    store_.settings.ps2_mode = "pcsx2";
    changed = true;
  }
  if (store_.settings.ps2_mode == "pcsx2") {
    if (!pcsx2_buf_[0] && !store_.settings.pcsx2_path.empty())
      SDL_strlcpy(pcsx2_buf_, store_.settings.pcsx2_path.c_str(), sizeof pcsx2_buf_);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint("##pcsx2", "pcsx2-qt.exe yolu", pcsx2_buf_, sizeof pcsx2_buf_)) {
      store_.settings.pcsx2_path = pcsx2_buf_;
      changed = true;
    }
  } else {
    changed |= ImGui::Checkbox("Otomatik performans", &store_.settings.auto_perf);
    ImGui::SameLine();
    ImGui::TextDisabled("işlemci çizimini güçlendirir (iş parçacığı, VU1)");
    changed |= ImGui::Checkbox("Ekran kartıyla çiz (GPU)", &store_.settings.ps2_gpu);
    ImGui::SameLine();
    ImGui::TextDisabled("daha hızlı, ama bazı oyunlarda görüntüyü bozar (gri menü, siyah ya da yanıp sönen ekran)");
    changed |= ImGui::Checkbox("Hile dosyalarını kullan (.pnach)", &store_.settings.ps2_cheats);
    ImGui::SameLine();
    ImGui::TextDisabled("system/pcsx2/cheats klasöründeki <CRC>.pnach dosyaları; oyunu yeniden açınca etkili olur");
    ImGui::SetNextItemWidth(200 * S);
    changed |= ImGui::SliderInt("Çizim iş parçacığı", &store_.settings.ps2_threads, 1, 8);
    ImGui::TextDisabled("PS2 BIOS: kendi BIOS dosyan system/pcsx2/bios içinde (Belgeler/PCSX2/bios'tan kopyalanır).");
  }

  ImGui::SeparatorText("PS3");
  if (!rpcs3_buf_[0] && !store_.settings.rpcs3_path.empty())
    SDL_strlcpy(rpcs3_buf_, store_.settings.rpcs3_path.c_str(), sizeof rpcs3_buf_);
  ImGui::SetNextItemWidth(-1);
  if (ImGui::InputTextWithHint("##rpcs3", "rpcs3.exe yolu", rpcs3_buf_, sizeof rpcs3_buf_)) {
    store_.settings.rpcs3_path = rpcs3_buf_;
    changed = true;
  }
  ImGui::TextDisabled("PS3 oyunları RPCS3 ile açılır (rpcs3.net). Yolu boş bırakırsan ilk PS3 oyununda OmniPlay RPCS3'ü kendisi\n"
                      "indirir; PS3 sistem yazılımını bir kez RPCS3'e sen kurarsın. Oyun klasöründeki PS3_GAME\\USRDIR\\EBOOT.BIN\n"
                      "ya da PS3 .iso kütüphanede görünür.");

  ImGui::SeparatorText("DIŞ EMÜLATÖRLER");
  ImGui::TextDisabled("Wii U (Cemu), Xbox (xemu) ve Xbox 360 (Xenia) için çekirdek yok: OmniPlay emülatörü ilk oyunda kendisi indirir ve\n"
                      "arkada açar. Yolu boş bırakırsan otomatik; kendi sürümünü kullanmak istersen buraya yaz. Sistem dosyaları\n"
                      "(Xbox BIOS'u, Wii U anahtarları) telifli olduğu için bir kez sen eklersin.");
  struct ExtRow { const char* id; const char* hint; std::string* value; char* buf; };
  ExtRow rows[] = {{"##cemu", "Cemu.exe yolu (Wii U)", &store_.settings.cemu_path, cemu_buf_},
                   {"##xemu", "xemu.exe yolu (Xbox)", &store_.settings.xemu_path, xemu_buf_},
                   {"##xenia", "xenia.exe yolu (Xbox 360)", &store_.settings.xenia_path, xenia_buf_}};
  for (auto& r : rows) {
    if (!r.buf[0] && !r.value->empty()) SDL_strlcpy(r.buf, r.value->c_str(), 512);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint(r.id, r.hint, r.buf, 512)) { *r.value = r.buf; changed = true; }
  }

  if (!platform::kMobile) {
    ImGui::SeparatorText("DISCORD");
    if (ImGui::Checkbox("Discord profilimde ne oynadığımı göster", &store_.settings.discord)) {
      changed = true;
      presence_.reset();
      if (store_.settings.discord) presence_ = std::make_unique<discord::Presence>();
      update_presence();
    }
  }

  ImGui::SeparatorText("GÜNCELLEME");
  changed |= ImGui::Checkbox("Açılışta yeni sürüm var mı bak", &store_.settings.check_updates);
  {
    std::lock_guard lock(update_mu_);
    if (!update_version_.empty()) {
      ImGui::SameLine();
      if (ImGui::Button(("Yeni sürüm " + update_version_ + " — kur (F10)").c_str())) install_update();
    }
  }

  }

  ImGui::SeparatorText("HAKKINDA");
  ImGui::TextWrapped("OmniPlay Native %s — C++20, SDL3, OpenGL 3.3, Dear ImGui, nlohmann/json. GPL-3.0-or-later. "
                     "Yazı tipleri: Russo One ve Chakra Petch (SIL OFL). OmniPlay oyun, ROM veya BIOS içermez; "
                     "yalnızca sahip olduğun oyunların yedeklerini kullan.", OMNIPLAY_VERSION);
  ImGui::Spacing();
  if (ImGui::Button("Kapat")) settings_open_ = false;
  if (platform::kMobile || tv_) {
    ImGui::SameLine();
    if (ImGui::Button("OmniPlay'den çık")) quit_ = true;
  }
  if (changed) store_.save();
  ImGui::End();
  ImGui::PopFont();
}

void App::draw_pause() {
  ImGuiIO& io = ImGui::GetIO();
  const float S = ui_scale_;
  ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, io.DisplaySize, rgba(2, 3, 14, 150));  // dims the game behind
  ImGui::SetNextWindowPos({io.DisplaySize.x / 2, io.DisplaySize.y / 2}, ImGuiCond_Always, {0.5f, 0.5f});
  ImGui::SetNextWindowSize({380 * S, 0});
  ImGui::PushFont(f_ui_);
  const bool phone = touch_;
  ImGui::Begin("Duraklatıldı", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
  ImVec2 full{-1, 40 * S};
  if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
  if (ImGui::Button("Devam et", full)) paused_ = false;
  if (ImGui::Button(phone ? "Hızlı kaydet" : "Hızlı kaydet (F2)", full))
    toast(core_.save_state(state_path()) ? "Kaydedildi" : "Kaydedilemedi", 1.5), paused_ = false;
  if (ImGui::Button(phone ? "Hızlı yükle" : "Hızlı yükle (F4)", full))
    toast(core_.load_state(state_path()) ? "Kayıt yüklendi" : "Kayıt yok", 1.5), paused_ = false;
  static const char* ids[] = {"sharp", "smooth", "crt"};
  static const char* names[] = {"Keskin piksel", "Yumuşak", "CRT tüplü TV"};
  int cur = store_.settings.shader == "crt" ? 2 : store_.settings.shader == "smooth" ? 1 : 0;
  ImGui::SetNextItemWidth(-1);
  if (ImGui::Combo("##shader", &cur, names, 3)) {
    store_.settings.shader = ids[cur];
    load_shader();
    store_.save();
  }
  if (ImGui::Button(phone ? "Hileler" : "Hileler (F6)", full)) cheats_open_ = true;
  if (ImGui::Button("Kontroller", full)) controller_open_ = true;
  if (ImGui::Button("Ayarlar", full)) settings_open_ = true;
  if (ImGui::Button("Oyunu sıfırla", full)) core_.reset(), paused_ = false;
  if (ImGui::Button("Menüye dön", full)) stop_game();
  ImGui::TextDisabled(phone ? "GERİ tuşu: devam" : "ESC / kolda HOME: devam   ·   TAB basılı: hızlı ileri");
  ImGui::End();
  ImGui::PopFont();
}

void App::draw_toasts(double t) {
  std::erase_if(toasts_, [&](const Toast& x) { return x.until < t; });
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const float S = ui_scale_, fu = f_ui_->FontSize * ImGui::GetIO().FontGlobalScale;
  ImVec2 d = ImGui::GetIO().DisplaySize;
  float y = d.y - 64 * S;
  for (auto it = toasts_.rbegin(); it != toasts_.rend(); ++it) {
    float w = text_w(f_ui_, fu, it->text) + 36 * S;
    ImVec2 a{(d.x - w) / 2, y - fu - 16 * S}, b{(d.x + w) / 2, y};
    dl->AddRectFilled(a, b, rgba(255, 255, 255, 245), 6 * S);
    text(dl, f_ui_, fu, {a.x + 18 * S, a.y + 8 * S}, rgba(18, 20, 28), it->text);
    y = a.y - 8 * S;
  }
}

void App::draw_welcome() {
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  ImVec2 d = ImGui::GetIO().DisplaySize;
  const float S = ui_scale_, G = ImGui::GetIO().FontGlobalScale, fu = f_ui_->FontSize * G, ft = f_title_->FontSize * G;
  dl->AddRectFilled({0, 0}, d, rgba(2, 3, 14, 170));
  float w = std::min(640 * S, d.x - 40), h = 210 * S;
  ImVec2 a{(d.x - w) / 2, (d.y - h) / 2}, b{a.x + w, a.y + h};
  dl->AddRectFilled(a, b, rgba(14, 16, 22, 250), 10 * S);
  dl->AddRect(a, b, rgba(79, 116, 255), 10 * S, 0, 2 * S);
  static const char* desktop[] = {"Oyun klasörünü ya da bir oyunu pencereye sürükle bırak.",
                                  "← → ile sistem değiştir, ↑ ↓ ile oyun seç, ENTER ile oyna.",
                                  "Eksik çekirdek ilk açılışta internetten iner (Ayarlar > ÇEKİRDEKLER).",
                                  "Devam etmek için bir tuşa bas."};
  static const char* phone[] = {"Sağ üstteki + Oyun ekle ile telefonundaki oyun dosyalarını seç.",
                                "Kartlara dokunarak sistem değiştir; bir oyuna iki kez dokununca açılır.",
                                "Çekirdekler uygulamanın içinde: internet gerekmez. Bluetooth kol da olur.",
                                "Devam etmek için dokun."};
  static const char* tv[] = {"Oyunları telefonundan gönder: GERİ > Telefondan oyun gönder.",
                             "Kumandada ← → sistem, ↑ ↓ oyun, OK oyna. Bluetooth kol da bağlanır.",
                             "Çekirdekler uygulamanın içinde: internet gerekmez.",
                             "Devam etmek için bir tuşa bas."};
  const char* const* lines = tv_ ? tv : touch_ ? phone : desktop;
  std::string title = "OMNIPLAY'E HOŞ GELDİN";
  text(dl, f_title_, ft, {(a.x + b.x - text_w(f_title_, ft, title)) / 2, a.y + 22 * S}, rgba(143, 208, 255), title);
  float y = a.y + 22 * S + ft + 16 * S;
  for (int i = 0; i < 4; ++i) {
    const char* l = lines[i];
    text(dl, f_ui_, fu, {(a.x + b.x - text_w(f_ui_, fu, l)) / 2, y}, rgba(230, 236, 255), l);
    y += fu + 8 * S;
  }
}

}  // namespace op
