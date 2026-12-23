#include "theme.h"

#include <imgui_internal.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace swbfo::launcher::theme {
namespace {

Fonts g_fonts;
ImFont* g_heading = nullptr;  // Michroma, middling: a panel's heading
float g_scale = 1;
std::vector<bool> g_panel_gold;  // begin_panel's, for end_panel

ImU32 rgba(int r, int g, int b, float a) {
    return IM_COL32(r, g, b, int(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f));
}

ImU32 col(ImVec4 c, float alpha = 1) {
    return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}

std::string upper(const char* source) {
    std::string s = source;
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') {
            c = char(c - 'a' + 'A');
        }
    }
    return s;
}

// A soft glow: a radial gradient, `alpha` in the middle fading out to the
// edge (smooth: colors per vertex, over rings of a disc).
void glow(ImDrawList* draw, ImVec2 center, float radius, int r, int g, int b, float alpha) {
    constexpr int segments = 72;
    constexpr float stops[][2] = {{0.0f, 1.0f}, {0.2f, 0.62f}, {0.45f, 0.28f}, {0.72f, 0.09f}, {1.0f, 0.0f}};
    constexpr int rings = int(std::size(stops));
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    // The middle once, then each ring's vertices; triangles between rings.
    draw->PrimReserve(segments * 3 + (rings - 2) * segments * 6, 1 + (rings - 1) * segments);
    const ImDrawIdx base = ImDrawIdx(draw->_VtxCurrentIdx);
    draw->PrimWriteVtx(center, uv, rgba(r, g, b, alpha * stops[0][1]));
    for (int ring = 1; ring < rings; ++ring) {
        const ImU32 c = rgba(r, g, b, alpha * stops[ring][1]);
        for (int i = 0; i < segments; ++i) {
            const float a = float(i) / segments * 6.2831853f;
            draw->PrimWriteVtx(ImVec2(center.x + std::cos(a) * radius * stops[ring][0],
                                      center.y + std::sin(a) * radius * stops[ring][0]),
                               uv, c);
        }
    }
    const auto at = [&](int ring, int i) { return ImDrawIdx(base + 1 + (ring - 1) * segments + (i % segments)); };
    for (int i = 0; i < segments; ++i) {
        draw->PrimWriteIdx(base);
        draw->PrimWriteIdx(at(1, i));
        draw->PrimWriteIdx(at(1, i + 1));
    }
    for (int ring = 1; ring + 1 < rings; ++ring) {
        for (int i = 0; i < segments; ++i) {
            draw->PrimWriteIdx(at(ring, i));
            draw->PrimWriteIdx(at(ring + 1, i));
            draw->PrimWriteIdx(at(ring + 1, i + 1));
            draw->PrimWriteIdx(at(ring, i));
            draw->PrimWriteIdx(at(ring + 1, i + 1));
            draw->PrimWriteIdx(at(ring, i + 1));
        }
    }
}

// The embedded Michroma (launcher.rc: resource 2).
std::pair<void*, int> michroma() {
    HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(2), MAKEINTRESOURCEW(10));  // RT_RCDATA
    HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
    void* data = loaded ? LockResource(loaded) : nullptr;
    return {data, data ? int(SizeofResource(nullptr, found)) : 0};
}

struct Star {
    float x, y, depth, phase, rate;
    ImU32 tint;
};

const std::vector<Star>& stars() {
    static const std::vector<Star> list = [] {
        std::vector<Star> out;
        uint32_t seed = 0x5EEDu;
        const auto next = [&seed] {
            seed = seed * 1664525u + 1013904223u;
            return float(seed >> 8) / float(1u << 24);
        };
        for (int i = 0; i < 280; ++i) {
            Star s{};
            s.x = next();
            s.y = next();
            s.depth = next();
            s.phase = next() * 6.2832f;
            s.rate = 0.4f + next() * 1.6f;
            const float pick = next();
            s.tint = pick < 0.06f ? IM_COL32(255, 214, 150, 255)
                     : pick < 0.12f ? IM_COL32(160, 205, 255, 255)
                                    : IM_COL32(235, 242, 255, 255);
            out.push_back(s);
        }
        return out;
    }();
    return list;
}

// A row of dunes: filled from the curve down to `bottom`.
void dunes(ImDrawList* draw, float x0, float x1, float bottom, float base, float a1, float f1, float p1, float a2,
           float f2, float p2, ImU32 color) {
    const float step = 6 * g_scale;
    const auto y = [&](float x) { return base + a1 * std::sin(x * f1 + p1) + a2 * std::sin(x * f2 + p2); };
    for (float x = x0; x < x1; x += step) {
        const float xn = std::min(x + step + 1, x1);
        draw->AddQuadFilled(ImVec2(x, y(x)), ImVec2(xn, y(xn)), ImVec2(xn, bottom), ImVec2(x, bottom), color);
    }
}

} // namespace

const Fonts& fonts() { return g_fonts; }
float scale() { return g_scale; }

void setup(float s) {
    g_scale = s;
    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowPadding = ImVec2(28, 22);
    st.FramePadding = ImVec2(12, 9);
    st.ItemSpacing = ImVec2(12, 10);
    st.ItemInnerSpacing = ImVec2(8, 6);
    st.WindowRounding = st.ChildRounding = st.FrameRounding = st.GrabRounding = st.PopupRounding = 0;
    st.ScrollbarRounding = 0;
    st.ScrollbarSize = 10;
    st.WindowBorderSize = 0;
    st.ChildBorderSize = 1;
    st.FrameBorderSize = 1;
    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = text;
    c[ImGuiCol_TextDisabled] = dim;
    c[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);  // the backdrop shows through
    c[ImGuiCol_ChildBg] = ImVec4(0.039f, 0.063f, 0.118f, 0.80f);
    c[ImGuiCol_PopupBg] = ImVec4(0.043f, 0.071f, 0.133f, 0.98f);
    c[ImGuiCol_Border] = ImVec4(0.49f, 0.765f, 1.0f, 0.18f);
    c[ImGuiCol_FrameBg] = ImVec4(0.012f, 0.024f, 0.055f, 0.88f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.03f, 0.05f, 0.09f, 0.92f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.04f, 0.07f, 0.12f, 0.95f);
    c[ImGuiCol_Button] = ImVec4(0.031f, 0.055f, 0.102f, 0.92f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.08f, 0.16f, 0.26f, 1);
    c[ImGuiCol_ButtonActive] = ImVec4(0.06f, 0.12f, 0.20f, 1);
    c[ImGuiCol_CheckMark] = gold;
    c[ImGuiCol_SliderGrab] = gold;
    c[ImGuiCol_SliderGrabActive] = gold_hot;
    c[ImGuiCol_Header] = ImVec4(0.435f, 0.839f, 1.0f, 0.10f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.435f, 0.839f, 1.0f, 0.16f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.435f, 0.839f, 1.0f, 0.22f);
    c[ImGuiCol_Separator] = ImVec4(0.49f, 0.765f, 1.0f, 0.18f);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(0.49f, 0.765f, 1.0f, 0.25f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.49f, 0.765f, 1.0f, 0.4f);
    c[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.49f, 0.765f, 1.0f, 0.55f);
    c[ImGuiCol_PlotHistogram] = gold;
    c[ImGuiCol_TextSelectedBg] = ImVec4(0.435f, 0.839f, 1.0f, 0.3f);
    c[ImGuiCol_NavHighlight] = gold;
    st.ScaleAllSizes(s);

    ImGuiIO& io = ImGui::GetIO();
    // Latin-1 plus the punctuation and arrows the news uses (dashes, quotes, ellipsis, ->).
    static const ImWchar body_ranges[] = {0x0020, 0x00FF, 0x2010, 0x205E, 0x2190, 0x2199, 0x2212, 0x2212, 0};
    for (const char* f : {"C:\\Windows\\Fonts\\segoeui.ttf", "C:\\Windows\\Fonts\\arial.ttf"}) {
        std::error_code ec;
        if (std::filesystem::exists(f, ec) &&
            (g_fonts.body = io.Fonts->AddFontFromFileTTF(f, 18.0f * s, nullptr, body_ranges))) {
            break;
        }
    }
    if (!g_fonts.body) {
        g_fonts.body = io.Fonts->AddFontDefault();
    }
    const auto [data, size] = michroma();
    if (data) {
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;  // the exe's own resource
        g_fonts.label = io.Fonts->AddFontFromMemoryTTF(data, size, 12.5f * s, &cfg);
        g_heading = io.Fonts->AddFontFromMemoryTTF(data, size, 17.0f * s, &cfg);
        g_fonts.title = io.Fonts->AddFontFromMemoryTTF(data, size, 27.0f * s, &cfg);
    }
    g_fonts.label = g_fonts.label ? g_fonts.label : g_fonts.body;
    g_heading = g_heading ? g_heading : g_fonts.body;
    g_fonts.title = g_fonts.title ? g_fonts.title : g_fonts.body;
}

void draw_backdrop(double time) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const ImVec2 o = vp->Pos;
    const float w = vp->Size.x, h = vp->Size.y, s = g_scale;
    draw->AddRectFilledMultiColor(o, ImVec2(o.x + w, o.y + h), IM_COL32(3, 5, 11, 255), IM_COL32(3, 5, 11, 255),
                                  IM_COL32(8, 12, 24, 255), IM_COL32(8, 12, 24, 255));
    // Nebulae, faint.
    glow(draw, ImVec2(o.x + w * 0.9f, o.y - h * 0.08f), w * 0.55f, 64, 110, 200, 0.24f);
    glow(draw, ImVec2(o.x - w * 0.06f, o.y + h * 0.38f), w * 0.40f, 140, 60, 160, 0.13f);

    // Stars drifting left, nearer ones faster, twinkling.
    for (const Star& st : stars()) {
        const float speed = (0.6f + st.depth * 4.0f) * s;
        float x = std::fmod(st.x * w - float(time) * speed, w);
        x = x < 0 ? x + w : x;
        const float y = st.y * h;
        const float r = (0.35f + st.depth * st.depth * 1.3f) * s;
        const float a = (0.25f + st.depth * 0.65f) * (0.75f + 0.25f * std::sin(st.phase + float(time) * st.rate));
        const ImU32 tint = (st.tint & 0x00FFFFFFu) | (ImU32(a * 255) << 24);
        draw->AddCircleFilled(ImVec2(o.x + x, o.y + y), r, tint, 8);
        if (r > 1.2f * s) {
            draw->AddCircleFilled(ImVec2(o.x + x, o.y + y), r * 3.2f, (tint & 0x00FFFFFFu) | (ImU32(a * 30) << 24), 12);
        }
    }

    // Dusk on a desert world, along the bottom: a warm sky, two suns setting, dunes.
    const float horizon = o.y + h - 54 * s;
    draw->AddRectFilledMultiColor(ImVec2(o.x, horizon - 190 * s), ImVec2(o.x + w, o.y + h), rgba(74, 35, 72, 0),
                                  rgba(74, 35, 72, 0), rgba(150, 62, 52, 0.55f), rgba(150, 62, 52, 0.55f));
    const ImVec2 sun_a(o.x + w * 0.74f, horizon - 24 * s), sun_b(o.x + w * 0.80f, horizon - 10 * s);
    glow(draw, ImVec2((sun_a.x + sun_b.x) / 2, horizon), 380 * s, 255, 138, 61, 0.50f);
    glow(draw, ImVec2((sun_a.x + sun_b.x) / 2, horizon - 10 * s), 140 * s, 255, 214, 130, 0.55f);
    draw->AddCircleFilled(sun_a, 25 * s, IM_COL32(255, 196, 110, 255), 48);
    draw->AddCircleFilled(ImVec2(sun_a.x - 3 * s, sun_a.y - 3 * s), 19 * s, IM_COL32(255, 232, 175, 255), 48);
    draw->AddCircleFilled(ImVec2(sun_a.x - 6 * s, sun_a.y - 6 * s), 10 * s, IM_COL32(255, 250, 232, 255), 32);
    draw->AddCircleFilled(sun_b, 15 * s, IM_COL32(255, 150, 80, 255), 40);
    draw->AddCircleFilled(ImVec2(sun_b.x - 2 * s, sun_b.y - 2 * s), 10 * s, IM_COL32(255, 205, 150, 255), 32);
    const float bottom = o.y + h;
    const float f = 1.0f / (w * 0.16f);
    dunes(draw, o.x, o.x + w, bottom, horizon + 4 * s, 7 * s, f, 0.7f, 4 * s, f * 2.3f, 2.1f, IM_COL32(92, 44, 50, 255));
    dunes(draw, o.x, o.x + w, bottom, horizon + 20 * s, 9 * s, f * 0.8f, 2.4f, 4 * s, f * 1.9f, 0.3f,
          IM_COL32(40, 20, 36, 255));
    dunes(draw, o.x, o.x + w, bottom, horizon + 38 * s, 8 * s, f * 0.6f, 4.1f, 3 * s, f * 2.7f, 1.2f,
          IM_COL32(10, 7, 14, 255));
}

void emblem(ImDrawList* draw, ImVec2 center, float radius) {
    // The kyber core, in emblem.svg's 64-unit box (its middle at 32, the plate's
    // corners 31 out): tools/release/make_icon.py draws the same.
    const float k = radius / 31.0f;
    const auto hexagon = [&](float r, ImVec2* out) {
        for (int i = 0; i < 6; ++i) {
            const float a = (-90.0f + 60.0f * i) * 3.14159265f / 180.0f;
            out[i] = ImVec2(center.x + std::cos(a) * r * k, center.y + std::sin(a) * r * k);
        }
    };
    ImVec2 h[6], h2[6];
    hexagon(31, h);
    draw->AddConvexPolyFilled(h, 6, rgba(6, 11, 22, 1));
    hexagon(30.5f, h);
    draw->AddPolyline(h, 6, rgba(34, 52, 78, 1), ImDrawFlags_Closed, 0.9f * k);
    // The gold ring's glow, then the ring and the spokes, shaded top to bottom.
    hexagon(24.5f, h);
    draw->AddPolyline(h, 6, rgba(255, 170, 40, 0.12f), ImDrawFlags_Closed, 6.5f * k);
    draw->AddPolyline(h, 6, rgba(255, 170, 40, 0.22f), ImDrawFlags_Closed, 4.4f * k);
    const int gold_start = draw->VtxBuffer.Size;
    draw->AddPolyline(h, 6, IM_COL32_WHITE, ImDrawFlags_Closed, 2.9f * k);
    hexagon(15.5f, h2);
    for (int i = 0; i < 6; ++i) {
        draw->AddLine(h[i], h2[i], IM_COL32_WHITE, 2.1f * k);
    }
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, gold_start, draw->VtxBuffer.Size,
                                                  ImVec2(center.x, center.y - 24.5f * k),
                                                  ImVec2(center.x, center.y + 24.5f * k), IM_COL32(255, 230, 150, 255),
                                                  IM_COL32(206, 130, 28, 255));
    hexagon(23.4f, h);
    draw->AddPolyline(h, 6, rgba(255, 248, 220, 0.55f), ImDrawFlags_Closed, 0.4f * k);
    // The thin cyan ring, a tick across it at each spoke.
    const ImU32 cyan = rgba(120, 220, 255, 0.67f);
    hexagon(17.9f, h);
    draw->AddPolyline(h, 6, cyan, ImDrawFlags_Closed, 0.9f * k);
    for (int i = 0; i < 6; ++i) {
        const float ux = (h[i].x - center.x) / (17.9f * k), uy = (h[i].y - center.y) / (17.9f * k);
        draw->AddLine(ImVec2(h[i].x + uy * 2.75f * k, h[i].y - ux * 2.75f * k),
                      ImVec2(h[i].x - uy * 2.75f * k, h[i].y + ux * 2.75f * k), cyan, 1.0f * k);
    }
    // The crystal: its glow, four facets around a raised table, a glint on the upper-left edge.
    glow(draw, center, 17 * k, 79, 216, 255, 0.75f);
    const float r = 10 * k, t = r * 0.42f;
    const ImVec2 top(center.x, center.y - r), right(center.x + r, center.y), bot(center.x, center.y + r),
        left(center.x - r, center.y);
    const ImVec2 ttop(center.x, center.y - t), tright(center.x + t, center.y), tbot(center.x, center.y + t),
        tleft(center.x - t, center.y);
    draw->AddQuadFilled(left, top, ttop, tleft, rgba(220, 250, 255, 1));
    draw->AddQuadFilled(top, right, tright, ttop, rgba(120, 226, 255, 1));
    draw->AddQuadFilled(right, bot, tbot, tright, rgba(24, 120, 170, 1));
    draw->AddQuadFilled(bot, left, tleft, tbot, rgba(60, 176, 226, 1));
    draw->AddQuadFilled(ttop, tright, tbot, tleft, rgba(170, 238, 255, 1));
    draw->AddLine(left, top, rgba(255, 255, 255, 0.8f), std::max(1.0f, 0.5f * k));
}

bool button(const char* label, bool primary, bool enabled, float width, float height) {
    const float s = g_scale;
    const std::string caption = upper(label);
    ImGui::PushFont(g_fonts.label);
    const ImVec2 size = ImGui::CalcTextSize(caption.c_str());
    ImGui::PopFont();
    const float h = height > 0 ? height : 44 * s;
    const float w = width > 0 ? width : size.x + 2 * 24 * s;
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::InvisibleButton(label, ImVec2(w, h)) && enabled;
    const bool hovered = enabled && ImGui::IsItemHovered();
    const bool held = enabled && ImGui::IsItemActive();
    ImGui::EndDisabled();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float c = 11 * s;
    const ImVec2 pts[] = {ImVec2(a.x + c, a.y), ImVec2(b.x, a.y), ImVec2(b.x, b.y - c),
                          ImVec2(b.x - c, b.y), ImVec2(a.x, b.y), ImVec2(a.x, a.y + c)};
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float alpha = enabled ? 1.0f : 0.4f;
    ImU32 ink;
    if (primary) {
        if (hovered) {
            const ImVec2 halo[] = {ImVec2(pts[0].x, pts[0].y - 3 * s), ImVec2(pts[1].x + 3 * s, pts[1].y - 3 * s),
                                   ImVec2(pts[2].x + 3 * s, pts[2].y), ImVec2(pts[3].x, pts[3].y + 3 * s),
                                   ImVec2(pts[4].x - 3 * s, pts[4].y + 3 * s), ImVec2(pts[5].x - 3 * s, pts[5].y)};
            draw->AddConvexPolyFilled(halo, 6, col(gold, 0.22f));
        }
        if (enabled) {
            const ImVec4 fill = held ? ImVec4(0.92f, 0.70f, 0.24f, 1) : hovered ? gold_hot : gold;
            draw->AddConvexPolyFilled(pts, 6, col(fill));
            ink = col(gold_ink);
        } else {  // waiting on something: an outline of what it will be
            draw->AddConvexPolyFilled(pts, 6, col(gold, 0.07f));
            draw->AddPolyline(pts, 6, col(gold, 0.35f), ImDrawFlags_Closed, 1.0f * s);
            ink = col(gold, 0.5f);
        }
    } else {
        draw->AddConvexPolyFilled(pts, 6, held ? rgba(14, 26, 44, 0.95f) : rgba(8, 14, 26, 0.92f * alpha));
        draw->AddPolyline(pts, 6, hovered ? col(holo) : rgba(125, 195, 255, 0.34f * alpha), ImDrawFlags_Closed,
                          1.0f * s);
        ink = col(hovered ? ImVec4(1, 1, 1, 1) : text, alpha);
    }
    ImGui::PushFont(g_fonts.label);
    draw->AddText(ImVec2(a.x + (w - size.x) / 2, a.y + (h - size.y) / 2), ink, caption.c_str());
    ImGui::PopFont();
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    return pressed;
}

bool link(const char* label) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::TextColored(holo, "%s", label);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 b = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(at.x, b.y), b, col(hovered ? gold_hot : holo, hovered ? 1.0f : 0.4f),
                                        1.0f * g_scale);
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    return ImGui::IsItemClicked();
}

void kicker(const char* label) {
    const float s = g_scale;
    const std::string caption = upper(label);
    ImGui::PushFont(g_fonts.label);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float mid = at.y + ImGui::GetFontSize() * 0.55f;
    ImGui::GetWindowDrawList()->AddLine(ImVec2(at.x, mid), ImVec2(at.x + 20 * s, mid), col(holo), 1.0f * s);
    ImGui::SetCursorScreenPos(ImVec2(at.x + 30 * s, at.y));
    ImGui::TextColored(holo, "%s", caption.c_str());
    ImGui::PopFont();
}

void heading(const char* label, bool large) {
    ImGui::PushFont(large ? g_fonts.title : g_heading);
    ImGui::TextUnformatted(label);
    ImGui::PopFont();
}

void field_label(const char* label) {
    const std::string caption = upper(label);
    ImGui::PushFont(g_fonts.label);
    ImGui::TextColored(dim, "%s", caption.c_str());
    ImGui::PopFont();
}

void progress(float fraction, const char* overlay) {
    const float s = g_scale;
    const float w = ImGui::GetContentRegionAvail().x, h = 26 * s;
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + w, a.y + h);
    ImGui::Dummy(ImVec2(w, h));
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(a, b, rgba(3, 6, 14, 0.88f));
    const float f = std::clamp(fraction, 0.0f, 1.0f);
    if (f > 0) {
        const ImVec2 e(a.x + 2 * s + (w - 4 * s) * f, b.y - 2 * s);
        draw->AddRectFilledMultiColor(ImVec2(a.x + 2 * s, a.y + 2 * s), e, col(gold), col(gold_hot), col(gold_hot),
                                      col(gold));
        draw->AddLine(ImVec2(e.x, a.y + 2 * s), e, col(ImVec4(1, 1, 1, 1), 0.8f), 1.5f * s);
    }
    draw->AddRect(a, b, rgba(125, 195, 255, 0.34f), 0, 0, 1.0f * s);
    if (overlay && *overlay) {
        const ImVec2 t = ImGui::CalcTextSize(overlay);
        const ImVec2 at(a.x + (w - t.x) / 2, a.y + (h - t.y) / 2);
        draw->AddText(ImVec2(at.x + 1, at.y + 1), rgba(0, 0, 0, 0.8f), overlay);
        draw->AddText(at, col(text), overlay);
    }
}

void begin_panel(const char* id, ImVec2 size, bool gold_brackets) {
    const float s = g_scale;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28 * s, 24 * s));
    ImGui::BeginChild(id, size, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    g_panel_gold.push_back(gold_brackets);
}

void end_panel() {
    ImGui::EndChild();
    const bool gold_brackets = !g_panel_gold.empty() && g_panel_gold.back();
    if (!g_panel_gold.empty()) {
        g_panel_gold.pop_back();
    }
    const float s = g_scale, len = 18 * s, t = 2 * s;
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImU32 c = col(gold_brackets ? gold : holo);
    draw->AddRectFilled(ImVec2(a.x - 1, a.y - 1), ImVec2(a.x - 1 + len, a.y - 1 + t), c);
    draw->AddRectFilled(ImVec2(a.x - 1, a.y - 1), ImVec2(a.x - 1 + t, a.y - 1 + len), c);
    draw->AddRectFilled(ImVec2(b.x + 1 - len, b.y + 1 - t), ImVec2(b.x + 1, b.y + 1), c);
    draw->AddRectFilled(ImVec2(b.x + 1 - t, b.y + 1 - len), ImVec2(b.x + 1, b.y + 1), c);
}

} // namespace swbfo::launcher::theme
