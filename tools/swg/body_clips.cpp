#include "swg/body_clips.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace swbfo::swg {

const std::vector<std::string>& galaxies_body_clips() {
    static const std::vector<std::string> clips = {
        // swimming (Battlefront's soldiers don't swim): stroking along, and
        // treading water;
        "all_b_loc_swim",
        "all_b_idl_tread_water",
        // performing, an Entertainer's: a dancer's loop, by the dance chosen
        // (core/performance.h; game/rendering/soldier.gd's DANCE_CLIPS), and a
        // musician's, by the instrument (its catalog Perform: every wind
        // instrument the sax's);
        "all_b_dnc_bowie_loop",
        "all_b_dnc_jazz1_loop",
        "all_b_dnc_tatooine_jazz_loop",
        "all_b_dnc_break_pos1_loop",
        "all_b_dnc_tumble_loop",
        "all_b_dnc_pei_yi_loop",
        "all_b_dnc_goofy_base_loop",
        "all_b_dnc_musician_bandfill_loop",
        "all_b_dnc_musician_guitar_loop",
        "all_b_dnc_musician_sax_loop",
        "all_b_dnc_musician_ommni_box_loop",
        "all_b_dnc_musician_organ_loop",
        // empty-handed (its weapon stowed): standing, running (the jog: the
        // plain run carries a weapon, its right arm hung stiff), walking
        // back, crouched;
        "all_b_idl_breathe_normally",
        "all_b_loc_jog",
        "all_b_loc_walk_backwards",
        "all_b_idl_crouched_idle1",
        "all_b_loc_crouched_walk",
        "all_b_loc_crouched_step_backward",
        // and melee, by the weapon's kind (its Galaxies template's folder): a
        // one-handed blade, knife or baton (sword_1h), a two-handed sword or axe
        // (sword_2h), a polearm (pole), knucklers (unarmed). Each: its ready
        // stance, its swings, its block.
        "all_b_cbt_sword_1h_standing_ready_idle_1",
        "all_b_cbt_sword_1h_standing_ready_hrz_slash_middle_r",
        "all_b_cbt_sword_1h_standing_ready_hrz_slash_middle_l",
        "all_b_cbt_sword_1h_standing_ready_vrt_slash",
        "all_b_cbt_sword_1h_standing_ready_thrust_middle",
        "all_b_cbt_sword_1h_standing_ready_block_middle_r",
        "all_b_cbt_sword_2h_standing_ready_idle_1",
        "all_b_cbt_sword_2h_standing_ready_hrz_slash_middle_r",
        "all_b_cbt_sword_2h_standing_ready_hrz_slash_middle_l",
        "all_b_cbt_sword_2h_standing_ready_vrt_slash",
        "all_b_cbt_sword_2h_standing_ready_thrust_middle",
        "all_b_cbt_sword_2h_standing_ready_block_middle_r",
        "all_b_cbt_pole_standing_ready_idle_1",
        "all_b_cbt_pole_standing_ready_hrz_slash_middle_r",
        "all_b_cbt_pole_standing_ready_hrz_slash_middle_l",
        "all_b_cbt_pole_standing_ready_thrust_high",
        "all_b_cbt_pole_standing_ready_lunge_middle",
        "all_b_cbt_pole_standing_ready_block_middle_r",
        "all_b_cbt_unarmed_standing_ready_idle_1",
        "all_b_cbt_unarmed_standing_ready_jab",
        "all_b_cbt_unarmed_standing_ready_punch",
        "all_b_cbt_unarmed_standing_ready_lead_uppercut",
        "all_b_cbt_unarmed_standing_ready_rear_handhook",
        "all_b_cbt_unarmed_standing_ready_block_high_one_han",
    };
    return clips;
}

void add_clips_from_ini(std::vector<std::string>& clips, const std::filesystem::path& ini) {
    std::ifstream in(ini);
    if (!in) {
        throw std::runtime_error("cannot read " + ini.string());
    }
    const auto trim = [](const std::string& s) {
        const size_t a = s.find_first_not_of(" \t\r");
        const size_t b = s.find_last_not_of(" \t\r");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    for (std::string line; std::getline(in, line);) {
        const size_t eq = line.find('=');
        // (An action's Animation, or its SelfAnimation: used on oneself.)
        const std::string key = eq == std::string::npos ? std::string() : trim(line.substr(0, eq));
        if (key != "Animation" && key != "SelfAnimation") {
            continue;
        }
        const std::string clip = trim(line.substr(eq + 1));
        if (!clip.empty() && std::find(clips.begin(), clips.end(), clip) == clips.end()) {
            clips.push_back(clip);
        }
    }
}

} // namespace swbfo::swg
