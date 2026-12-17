#pragma once

// The launcher's look, shared with the website (web/site/style.css): deep
// space, hologram panels with corner brackets, cut-cornered buttons, a gold
// call to action, and Michroma (SIL Open Font License, fonts/) for titles,
// labels and buttons.

#include <imgui.h>

namespace swbfo::launcher::theme {

// Colors (web/site/style.css's).
inline constexpr ImVec4 space{0.012f, 0.020f, 0.043f, 1};
inline constexpr ImVec4 text{0.914f, 0.933f, 0.973f, 1};
inline constexpr ImVec4 dim{0.608f, 0.659f, 0.753f, 1};
inline constexpr ImVec4 faint{0.40f, 0.447f, 0.541f, 1};
inline constexpr ImVec4 gold{1.0f, 0.788f, 0.290f, 1};
inline constexpr ImVec4 gold_hot{1.0f, 0.878f, 0.541f, 1};
inline constexpr ImVec4 gold_ink{0.102f, 0.071f, 0.012f, 1};
inline constexpr ImVec4 holo{0.435f, 0.839f, 1.0f, 1};
inline constexpr ImVec4 red{1.0f, 0.392f, 0.314f, 1};
inline constexpr ImVec4 good{0.435f, 0.878f, 0.627f, 1};
inline constexpr ImVec4 warn{1.0f, 0.70f, 0.40f, 1};

struct Fonts {
    ImFont* body = nullptr;   // Segoe UI
    ImFont* label = nullptr;  // Michroma, small: buttons, labels
    ImFont* title = nullptr;  // Michroma, large
};
const Fonts& fonts();

// Once, before the first frame. `scale` is the monitor's DPI scale.
void setup(float scale);
float scale();

// Behind everything: space, drifting stars, a dusk horizon with two suns.
void draw_backdrop(double time);
// The mark (as on the website's emblem.svg), centered at `center`; `radius` reaches
// the plate's corners.
void emblem(ImDrawList* draw, ImVec2 center, float radius);

// A button with cut corners and an uppercase Michroma label. `width` 0: fits
// the label. `primary`: gold.
bool button(const char* label, bool primary = false, bool enabled = true, float width = 0, float height = 0);
// A text link (underlined, hologram blue): true when clicked.
bool link(const char* label);
// Small all-caps hologram label with a leading line ("ACCOUNTS").
void kicker(const char* text);
// A Michroma heading.
void heading(const char* text, bool large = false);
// A field's label, above it.
void field_label(const char* text);
// Progress with a gold fill and an overlay line.
void progress(float fraction, const char* overlay = nullptr);
// A translucent panel with corner brackets around what's drawn between them.
void begin_panel(const char* id, ImVec2 size, bool gold_brackets = false);
void end_panel();

} // namespace swbfo::launcher::theme
