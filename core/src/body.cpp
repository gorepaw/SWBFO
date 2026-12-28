#include "swbfo/core/body.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>

#include "swbfo/core/movement.h"
#include "swbfo/core/net/protocol.h"

namespace swbfo::core {

namespace {

struct SuitBody {
    std::string_view model;
    BodySize body;
};

// The bodysuits not a human's size, measured from their models as the client
// poses them (game/tests/body_size_test.gd prints every bodysuit's measures
// and fails when one of these is off its model or a model left out is
// another size): each as many times a human's as its model is a human
// body's of its own game (Battlefront's soldiers, or Galaxies' human: their
// models are drawn to different scales). Eyes: its first-person camera's,
// standing and crouched, over the human's (1.624 m and 1.287 m on
// Battlefront's, 1.497 and 1.184 on Galaxies'); height: the top of its
// body, arms left out, standing and crouched, over the human's (1.844 and
// 1.462; 1.584 and 1.235); radius: the middle and the 90th percentile of
// its body's distance out from its feet's axis, each over the human's
// (0.221, 0.364; 0.248, 0.301), half of each; its head 0.3 m of a human's
// 1.8. A body within 2.5% of a human's eyes standing, 6% crouched, 12% of
// its height and 15% of its girth is a human's (helmets and hair stand
// higher than the head): it isn't listed. A droideka's ball (rolling): its
// radius as its girth's, curled up as it rolls (1.19 m tall: 1.16 of a human's
// 1.8 m, a 0.55 m ball as hit, 1.1 m tall).
//                                              eye  crouched radius height crouched head ball
constexpr std::array<SuitBody, 28> suit_bodies{{
    {"characters/all_inf_chewbacca/all_inf_chewbacca.gltf", {1.89, 1.29, 0.47, 2.10, 1.51, 0.35}},
    {"characters/all_inf_deathstarleia/all_inf_deathstarleia.gltf", {1.52, 1.04, 0.32, 1.64, 1.18, 0.27}},
    {"characters/all_inf_marksperson/all_inf_marksperson.gltf", {1.52, 1.04, 0.28, 1.66, 1.19, 0.28}},
    {"characters/all_inf_markspersonsnow/all_inf_markspersonsnow.gltf", {1.51, 1.04, 0.32, 1.65, 1.19, 0.27}},
    {"characters/all_inf_wookie/all_inf_wookie.gltf", {1.98, 1.36, 0.45, 2.14, 1.54, 0.36}},
    {"characters/cis_inf_bdroid/cis_inf_bdroid.gltf", {1.55, 1.10, 0.30, 1.85, 1.34, 0.31}},
    {"characters/cis_inf_droideka/cis_inf_droideka.gltf", {1.61, 1.40, 0.69, 2.02, 1.83, 0.34, 0.55}},
    {"characters/cis_inf_engineer/cis_inf_engineer.gltf", {1.55, 1.10, 0.30, 1.85, 1.34, 0.31}},
    {"characters/cis_inf_generalgrevious/cis_inf_generalgrevious.gltf", {1.78, 1.38, 0.55, 1.87, 1.63, 0.31}},
    {"characters/cis_inf_magnaguard/cis_inf_magnaguard.gltf", {1.83, 1.27, 0.40, 1.95, 1.40, 0.32}},
    {"characters/cis_inf_marine/cis_inf_marine.gltf", {1.55, 1.10, 0.30, 1.85, 1.34, 0.31}},
    {"characters/cis_inf_pilot/cis_inf_pilot.gltf", {1.55, 1.10, 0.30, 1.85, 1.34, 0.31}},
    {"characters/cis_inf_rocketeer/cis_inf_rocketeer.gltf", {1.55, 1.10, 0.30, 1.85, 1.34, 0.31}},
    {"characters/cis_inf_sbdroid/cis_inf_sbdroid.gltf", {1.62, 1.00, 0.41, 1.72, 1.21, 0.29}},
    {"characters/cis_inf_sniper/cis_inf_sniper.gltf", {1.55, 1.10, 0.30, 1.85, 1.34, 0.31}},
    {"characters/ewk_inf/ewk_inf.gltf", {0.90, 0.67, 0.35, 1.17, 0.91, 0.20}},
    {"characters/ewk_inf2/ewk_inf2.gltf", {0.90, 0.67, 0.35, 1.17, 0.91, 0.20}},
    {"characters/gam_inf_gamorreanguard/gam_inf_gamorreanguard.gltf", {1.58, 1.15, 0.46, 1.75, 1.31, 0.29}},
    {"characters/gar_inf_nabooqueen/gar_inf_nabooqueen.gltf", {1.52, 1.04, 0.36, 1.75, 1.27, 0.29}},
    {"characters/gen_inf_geonosian/gen_inf_geonosian.gltf", {1.36, 0.90, 0.41, 1.70, 1.27, 0.28}},
    {"characters/hot_inf_wampa/hot_inf_wampa.gltf", {1.93, 1.34, 0.46, 2.08, 1.49, 0.35}},
    {"characters/imp_inf_darthvader/imp_inf_darthvader.gltf", {1.92, 1.29, 0.42, 2.11, 1.49, 0.35}},
    {"characters/nab_inf_gungan/nab_inf_gungan.gltf", {1.65, 1.15, 0.36, 1.97, 1.47, 0.33}},
    {"characters/rep_inf_yoda/rep_inf_yoda.gltf", {0.61, 0.43, 0.23, 0.77, 0.58, 0.13}},
    {"characters/swg_jawa/swg_jawa.gltf", {0.88, 0.61, 0.21, 1.11, 0.83, 0.18}},
    {"characters/swg_r2d2/swg_r2d2.gltf", {0.91, 0.82, 0.33, 1.20, 1.07, 0.20}},
    {"characters/tat_inf_jawa/tat_inf_jawa.gltf", {1.03, 0.70, 0.29, 1.31, 0.97, 0.22}},
    {"characters/wok_inf_wookiewarrior/wok_inf_wookiewarrior.gltf", {1.98, 1.36, 0.45, 2.14, 1.54, 0.36}},
}};

// A human male's species body at the middle height: the human soldier's.
constexpr double human_species_height = 1.78;
constexpr double human_species_radius = 0.40;

} // namespace

double BodySize::at(double human_y) const {
    return height == human_body.height ? human_y : human_y * height / human_body.height;
}

void fit_move(MoveParams& params, const BodySize& body) {
    if (body.height == human_body.height && body.radius == human_body.radius) return;
    const double tall = std::max(body.height, min_move_height) / human_body.height;
    params.height *= tall;
    params.headroom *= tall;
    const double wide = std::max(1.0, body.radius / human_body.radius);
    params.radius = std::min(params.radius * wide, std::max(params.radius, max_move_radius));
}

BodySize BodySize::posed(const MoveState& state) const {
    if (ball <= 0 || state.vehicle >= 0 || std::hypot(state.velocity.x, state.velocity.z) <= ball_speed) return *this;
    BodySize rolled = *this;
    rolled.radius = ball;
    rolled.height = rolled.crouched_height = 2 * ball;
    rolled.head = 0;
    return rolled;
}

const BodySize* bodysuit_body(std::string_view model) {
    model = model.substr(0, model.find('?'));
    for (const SuitBody& s : suit_bodies) {
        if (s.model == model) return &s.body;
    }
    return nullptr;
}

BodySize species_body_size(Species species, Gender gender, double height_slider) {
    const SpeciesDef& def = species_def(species);
    const SpeciesBody& own = gender == Gender::female ? def.female_body : def.male_body;
    const SpeciesBody body = species_body(species, gender, height_slider);
    const double slider = own.height > 0 ? body.height / own.height : 1.0;
    if (species == Species::human && gender == Gender::male && std::abs(slider - 1.0) < 1e-9) {
        return human_body;  // (exactly: not a rounding off it)
    }
    const double tall = body.height / human_species_height;
    BodySize out;
    out.eye = body.eye_height;
    out.crouched_eye = body.crouched_eye_height;
    out.radius = human_body.radius * own.radius / human_species_radius * slider;
    out.height = human_body.height * tall;
    out.crouched_height = human_body.crouched_height * tall;
    out.head = human_body.head * tall;
    return out;
}

double appearance_height(std::string_view json) {
    // Its top-level "height" (not a slider's of that name inside "sliders").
    int depth = 0;
    for (size_t i = 0; i < json.size(); ++i) {
        const char c = json[i];
        if (c == '{' || c == '[') {
            ++depth;
        } else if (c == '}' || c == ']') {
            --depth;
        } else if (c == '"') {
            const size_t end = json.find('"', i + 1);
            if (end == std::string_view::npos) break;
            const std::string_view key = json.substr(i + 1, end - i - 1);
            i = end;
            if (depth != 1 || key != "height") continue;
            size_t at = end + 1;
            while (at < json.size() && std::isspace(static_cast<unsigned char>(json[at]))) ++at;
            if (at >= json.size() || json[at] != ':') continue;
            const std::string number(json.substr(at + 1, 32));
            char* stop = nullptr;
            const double value = std::strtod(number.c_str(), &stop);
            if (stop == number.c_str() || !std::isfinite(value)) return 0.5;
            return std::clamp(value, 0.0, 1.0);
        }
    }
    return 0.5;
}

BodySize body_size(Species species, Gender gender, std::string_view appearance_json, std::string_view worn) {
    constexpr std::string_view suit = "override:";
    if (worn.starts_with(suit)) {
        if (const BodySize* own = bodysuit_body(worn.substr(suit.size()))) return *own;
        return human_body;
    }
    return species_body_size(species, gender, appearance_height(appearance_json));
}

BodySize body_size(const net::EntityState& entity) {
    const Species species = entity.species < species_count ? Species(entity.species) : Species::human;
    return body_size(species, entity.gender == 1 ? Gender::female : Gender::male, entity.appearance, entity.worn);
}

} // namespace swbfo::core
