#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "swbfo/core/vec3.h"

namespace swbfo::core {

namespace net {
struct Vendor;
}

// A starport's ground (admin report 275: the rescue beacon's Bind Here): the
// Galaxies building its travel terminals stand in (a city's starport, an
// outpost's landing pad, Theed's hangar), as the world snapshot places it.
// Its footprint is the box round its floors (every cell's, the outside's
// too), in the building's own axes, so a starport's walled yard counts and
// the street outside it doesn't.
struct StarportArea {
    std::string name;  // its travel terminals' (a "starport" service's name)
    Vec3 center;       // the building's placement, game space
    // The building's own x and z axes in game space (unit, level), and its
    // floors' bounds along them, from `center`.
    Vec3 axis_x{1, 0, 0}, axis_z{0, 0, 1};
    double min_x = 0, max_x = 0, min_z = 0, max_z = 0;
    // Heights (game space) anyone in it is between: its floors', with room
    // under them and over them (a roof, a ramp's top).
    double min_y = 0, max_y = 0;

    // Whether `p` is in it: inside its footprint (`margin` metres round it
    // too) and between its heights.
    bool contains(Vec3 p, double margin = 1.0) const;
};

// The building templates a starport is: Galaxies' starports and outpost
// starports ("starport"), and Theed's spaceport ("hangar").
bool starport_template(const std::string& template_name);

// The starports of a world from its bake's snapshot (<bake>.objects.json,
// each starport building's collision beside it, as swgtool export-city
// writes them): each "starport" service name in `vendors` with the starport
// building its terminals stand in. A name none of whose terminals is in one
// is left out (log says so). Nothing if the snapshot isn't there; a building
// whose collision can't be read is skipped.
std::vector<StarportArea> load_starport_areas(const std::filesystem::path& bake, const std::vector<net::Vendor>& vendors,
                                              const std::function<void(const std::string&)>& log = {});

// The starport a point is in (nullptr: none).
const StarportArea* starport_area_at(const std::vector<StarportArea>& areas, Vec3 p);

// The rescue beacon's destination (persistence.h) until its owner binds it
// elsewhere: Mos Eisley's starport, on Tatooine.
inline constexpr const char* beacon_default_planet = "Tatooine";
inline constexpr const char* beacon_default_starport = "Mos Eisley Starport";
// The per-character extra its bind is kept in: "<planet>\t<starport>".
inline constexpr const char* beacon_bind_extra = "beacon_starport";

struct BeaconBind {
    std::string planet = beacon_default_planet;
    std::string starport = beacon_default_starport;
};
// A "beacon_starport" extra read (empty or malformed: Mos Eisley's), and written.
BeaconBind decode_beacon_bind(const std::string& text);
std::string encode_beacon_bind(const BeaconBind& bind);

} // namespace swbfo::core
