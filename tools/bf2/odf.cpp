#include "bf2/odf.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>

namespace swbfo::bf2 {

namespace {

// Zero-terminated string payload.
std::string chunk_string(std::span<const uint8_t> data) {
    const char* text = reinterpret_cast<const char*>(data.data());
    return std::string(text, strnlen(text, data.size()));
}

// Property names to recognize. Documented ODF keys only.
constexpr std::array known_names = {
    // weapons
    "ClassLabel", "GeometryName", "HighResGeometry", "OrdnanceName", "FirePointName", "ShotDelay", "ReloadTime",
    "RoundsPerClip", "HeatPerShot", "HeatRecoverRate", "HeatThreshold", "MaxRange", "MinRange", "OptimalRange",
    "LockOnRange", "ShotElevate", "ZoomMin", "ZoomMax", "ZoomFirstPerson", "SpreadPerShot", "SpreadRecoverRate",
    "SpreadThreshold", "SpreadLimit", "StandStillSpread", "StandMoveSpread", "CrouchStillSpread",
    "CrouchMoveSpread", "ProneStillSpread", "ProneMoveSpread", "PitchSpread", "YawSpread", "FireSound",
    "FireEmptySound", "ReloadSound", "ChargeSound", "OverheatSound", "OverheatStopSound", "ChangeModeSound",
    "WeaponChangeSound", "MuzzleFlash", "FlashColor", "FlashLength", "FlashLightColor", "FlashLightRadius",
    "FlashLightDuration", "Discharge", "IconTexture", "HUDTag", "AnimationBank", "ScopeTexture", "TriggerSingle",
    "SalvoCount", "SalvoDelay", "ShotsPerSalvo", "ShotPatternCount", "InitialSalvoDelay", "MaxPressedTime",
    "FireAnim", "AITargetPerson", "AITargetVehicle", "AITargetBuilding", "RecoilStrengthLight",
    "RecoilLengthLight", "RecoilDecayLight", "RecoilStrengthHeavy", "RecoilLengthHeavy", "RecoilDecayHeavy",
    "Mode", "ModeTexture", "ReticuleTexture", "OverheatSoundPitch", "ScopeSound", "FireLoopSound",
    "ChargeRateLight", "ChargeRateHeavy", "MaxChargeStrengthLight", "MaxChargeStrengthHeavy", "ChargeDelayLight",
    "ChargeDelayHeavy", "TargetEnemy", "TargetFriendly", "TargetNeutral", "TargetLockMaxDistance",
    "TargetLockMaxDistanceLoss", "AutoAimSize", "LockTime", "LockOffTime", "ZoomTurnDivisorMin",
    "ZoomTurnDivisorMax", "ExtremeRange",
    // ordnance
    "Velocity", "LifeSpan", "MaxDamage", "Gravity", "Rebound", "LaserTexture", "LaserGlowColor", "LaserLength",
    "LaserWidth", "GlowLength", "GlowWidth", "BlurLength", "TrailEffect", "LightColor", "LightRadius",
    "LightDuration", "Decal", "WaterEffect", "FadeOutTime", "MuzzleFlashEffect", "ImpactEffect", "ImpactEffectWater",
    "ImpactEffectSoft", "ImpactEffectRigid", "ImpactEffectStatic", "ImpactEffectTerrain", "ImpactEffectShield",
    "VehicleScale", "ShieldScale", "PersonScale", "DroidScale", "AnimalScale", "BuildingScale",
    "BuildingDeadScale", "BuildingUnbuiltScale", "ExplosionName", "ExplosionImpact", "ExplosionExpire",
    "CollisionOtherSound", "CollisionWaterSound", "MaxRange", "ImpactSound", "CollisionSound", "OrdnanceEffect",
    // explosions
    "Damage", "DamageRadiusInner", "DamageRadiusOuter", "Push", "PushRadiusInner", "PushRadiusOuter",
    "Shake", "ShakeLength", "ShakeRadiusInner", "ShakeRadiusOuter", "ShakeRadius", "DamageRadius", "PushRadius",
    "NumChunks", "ChunkPhysics", "ChunkTerrainCollisions", "Effect", "Sound", "SoundProperty",
    "OrdnanceSound", "OpenSound", "CloseSound", "LockedSound", "AmbientSound", "DischargeSound", "DamageEffectSound",
    // soldiers
    "MaxHealth", "MaxSpeed", "MaxStrafeSpeed", "MaxTurnSpeed", "JumpHeight", "JumpForwardSpeedFactor",
    "JumpStrafeSpeedFactor", "RollSpeedFactor", "Acceleration", "SprintAccelerateTime", "AddHealth",
    "WeaponName", "WeaponAmmo", "WeaponChannel", "MaxEnergy", "EnergyRestore", "EnergyRestoreIdle",
    "EnergyDrainSprint", "EnergyMinSprint", "EnergyCostJump", "EnergyCostRoll", "AimFactorPostureStand",
    "AimFactorPostureCrouch", "AimFactorPostureProne", "AimFactorStrafe", "AimFactorMove", "SoldierAnimation",
    "SkeletonName", "AnimatorName", "CollisionScale", "ControlSpeed", "AimerPitchLimits", "AimerYawLimits",
    "UnitType", "GeometryLowRes", "HealthType", "DropItemClass", "DropItemProbability", "NextDropItem",
    "HurtSound", "DeathSound", "ChunkSound", "FoleyFXGroup", "VOSound", "PointsToUnlock", "IconTexture",
    "SoldierCollision", "OrdnanceCollision", "VehicleCollision", "BuildingCollision", "TargetableCollision",
    "TerrainCollision", "FlyerCollision", "VehicleCollisionOnly",
    // powerups (powerupitem, powerupstation)
    "SoldierHealth", "SoldierAmmo", "SoldierEnergy", "PowerupDelay", "PowerupSound", "Lighting", "Friction",
    "BuffOffenseTimer", "BuffOffenseMult", "BuffDefenseTimer", "BuffDefenseMult", "IdleRotateSpeed", "IdleWaitTime",
    "IdleWobbleFactor", "MapTexture", "MapScale",
    // vehicles (hover, walker): names found by hashing the words Battlefront's
    // documented keys use against its vehicle classes' hashes
    "VehicleType", "Label", "AnimationName", "FlyerSection", "WalkerSection", "WeaponSection", "VehiclePosition",
    "PilotPosition", "HealthTexture", "SetAltitude", "LiftSpring", "LiftDamp", "GravityScale", "Deceleration",
    "Traction", "ForwardSpeed", "ReverseSpeed", "StrafeSpeed", "BoostSpeed", "BoostAcceleration", "BoostFOV",
    "BoostTurnSpeed", "EnergyAutoRestore", "EnergyBoostDrain", "TurnRate", "TurnFilter", "PitchRate",
    "PitchFilter", "PitchDamp", "SpinRate", "BankAngle", "BankFilter", "StrafeRollAngle", "ThrustPitchAngle",
    "VelocitySpring", "VelocityDamp", "OmegaXSpring", "OmegaXDamp", "OmegaZSpring", "OmegaZDamp",
    "BodySpringLength", "TiltValue", "TrackCenter", "TrackOffset", "EyePointOffset", "FirstPerson",
    "FirstPersonFOV", "PitchLimits", "YawLimits", "MaxPitchSpeed", "MaxYawSpeed", "ForwardTurnSpeed",
    "AimerNodeName", "BarrelNodeName", "NextAimer", "NextBarrel", "TurretNodeName", "TurretYawSound",
    "TurretPitchSound", "BarrelLength",
    "BarrelRecoil", "FirePoint", "EngineSound", "VehicleCollisionSound", "WakeEffect", "DamageEffect",
    "DamageStartPercent", "DamageStopPercent", "DamageAttachPoint", "DamageInheritVelocity",
    "DamageEffectScale", "ChunkSection", "ChunkGeometryName", "ChunkNodeName", "ChunkOmega", "ChunkSpeed",
    "ChunkSmokeEffect", "ChunkTrailEffect", "ChunkTerrainEffect", "ChunkSmokeNodeName", "ChunkUpFactor",
    "ExplosionOffset", "FinalExplosion", "FinalExplosionOffset", "DeathAnimationExplosion",
    "DeathShakeDelay", "DeathShakeRadius", "WaterDamageAmount", "NoCombatInterrupt", "AiSizeType",
    "LegPairCount", "WalkerLegPair", "LegBoneLeft", "LegBoneRight", "FootBoneLeft", "FootBoneRight",
    "JumpTimeMin", "JumpTimeMax", "MaxPitchSpeed",
    // Flyers' (the snowspeeder's), by the same hashing.
    "MinSpeed", "TakeoffTime", "TakeoffSpeed", "TakeoffHeight", "LandingTime", "LandingSpeed", "LandedHeight",
    "LevelFilter", "PitchFilterDecel", "TurnFilterDecel",
    // Space combat, capital ships, transports, and turrets.
    "DestroyedGeometryName", "ExplosionDestruct", "ContrailEffect", "ControlRegion", "SpawnPointLocation",
    // Weapons' targeting, by the same hashing.
    "LockOnAngle", "LockOffAngle", "TargetLockMaxDistanceLose", "TargetPerson", "TargetAnimal", "TargetDroid",
    "TargetVehicle", "TargetBuilding", "AITargetAnimal", "AITargetDroid", "MinSpread", "MaxSpread", "SalvoTime",
    "FireSoundStop",
    // Wheels and treads (the Hailfire's, the snail tank's), by the same hashing.
    "WheelSection", "WheelTexture", "WheelVelocToU", "WheelVelocToV", "WheelOmegaToU", "WheelOmegaToV",
};

const std::map<uint32_t, std::string_view>& name_table() {
    static const auto table = [] {
        std::map<uint32_t, std::string_view> names;
        for (const char* name : known_names) {
            names.emplace(odf_hash(name), name);
        }
        return names;
    }();
    return table;
}

} // namespace

uint32_t odf_hash(std::string_view name) {
    uint32_t hash = 2166136261u;
    for (const char c : name) {
        hash ^= uint32_t(uint8_t(std::tolower(static_cast<unsigned char>(c))));
        hash *= 16777619u;
    }
    return hash;
}

std::string_view odf_property_name(uint32_t hash) {
    const auto& table = name_table();
    auto it = table.find(hash);
    return it == table.end() ? std::string_view() : it->second;
}

std::optional<std::string> OdfClass::get(std::string_view name) const {
    const uint32_t hash = odf_hash(name);
    std::optional<std::string> value;
    for (const auto& [key, text] : properties) {
        if (key == hash) {
            value = text;
        }
    }
    return value;
}

void OdfLibrary::add(const UcfbNode& root) {
    for (OdfClass& odf : read_odf_classes(root)) {
        if (!find(odf.type)) {
            classes_.push_back(std::move(odf));
        }
    }
}

const OdfClass* OdfLibrary::find(std::string_view type) const {
    // Battlefront's names are case-insensitive ("dag1_prop_X-wing" is placed
    // as "dag1_prop_x-wing").
    const auto same = [](std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                   return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
               });
    };
    for (const OdfClass& odf : classes_) {
        if (same(odf.type, type)) {
            return &odf;
        }
    }
    return nullptr;
}

OdfClass OdfLibrary::resolve(std::string_view type) const {
    std::vector<const OdfClass*> chain;
    for (const OdfClass* odf = find(type); odf && chain.size() < 32; odf = find(odf->base)) {
        chain.push_back(odf);
    }
    OdfClass resolved;
    if (chain.empty()) {
        resolved.type = std::string(type);
        return resolved;
    }
    resolved.kind = chain.front()->kind;
    resolved.type = chain.front()->type;
    resolved.base = chain.back()->base;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        resolved.properties.insert(resolved.properties.end(), (*it)->properties.begin(), (*it)->properties.end());
    }
    return resolved;
}

std::vector<OdfWheel> vehicle_wheels(const OdfClass& vehicle) {
    std::vector<OdfWheel> wheels;
    const auto number = [](const std::string& text) { return std::atof(text.c_str()); };
    for (const auto& [hash, value] : vehicle.properties) {
        if (hash == odf_hash("WheelSection")) {
            wheels.push_back({});
        } else if (hash == odf_hash("WheelTexture") || hash == odf_hash("WheelVelocToU") ||
                   hash == odf_hash("WheelVelocToV") || hash == odf_hash("WheelOmegaToU") ||
                   hash == odf_hash("WheelOmegaToV")) {
            if (wheels.empty()) wheels.push_back({});  // (one without a section)
            OdfWheel& wheel = wheels.back();
            if (hash == odf_hash("WheelTexture")) {
                wheel.node = value;
            } else if (hash == odf_hash("WheelVelocToU")) {
                wheel.veloc_to_u = number(value);
            } else if (hash == odf_hash("WheelVelocToV")) {
                wheel.veloc_to_v = number(value);
            } else if (hash == odf_hash("WheelOmegaToU")) {
                wheel.omega_to_u = number(value);
            } else {
                wheel.omega_to_v = number(value);
            }
        }
    }
    std::erase_if(wheels, [](const OdfWheel& w) {
        return w.node.empty() || (w.veloc_to_u == 0 && w.veloc_to_v == 0 && w.omega_to_u == 0 && w.omega_to_v == 0);
    });
    return wheels;
}

std::vector<OdfClass> read_odf_classes(const UcfbNode& root) {
    std::vector<OdfClass> classes;
    visit_ucfb(root, [&](const UcfbNode& node, int) {
        if (node.tag != "entc" && node.tag != "ordc" && node.tag != "wpnc" && node.tag != "expc") {
            return;
        }
        OdfClass odf;
        odf.kind = node.tag;
        for (const UcfbNode& child : node.children) {
            if (child.tag == "TYPE") {
                odf.type = chunk_string(child.data);
            } else if (child.tag == "BASE") {
                odf.base = chunk_string(child.data);
            } else if (child.tag == "PROP" && child.data.size() >= 4) {
                uint32_t hash = 0;
                std::memcpy(&hash, child.data.data(), 4);
                odf.properties.emplace_back(hash, chunk_string(child.data.subspan(4)));
            }
        }
        classes.push_back(std::move(odf));
    });
    return classes;
}

} // namespace swbfo::bf2
