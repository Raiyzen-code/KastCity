#pragma once
// KastCity Independent Core Foundation (kc::)
// Built directly on ViceHook SDK for KastCity HUD, Phone/CarPlay, and native modules.
#include <cstdint>
#include <string>

namespace kc {

inline constexpr const char* kBrand   = "KASTCITY";
inline constexpr const char* kEdition = "VIP";

struct Palette {
    const char* name;
    uint32_t primary;
    uint32_t secondary;
};

inline constexpr Palette kPalettes[] = {
    {"KastCity Cyber", 0x38BDF8FF, 0xFF2E93FF},
    {"Vice Violet",    0xA66BFFFF, 0xFF5FA8FF},
    {"Neon Pulse",     0xFF3EA5FF, 0x2EE6FFFF},
    {"Ocean Drive",    0x2EE6FFFF, 0xFF3EA5FF},
    {"Sunset Gold",    0xFFB547FF, 0xFF5E7EFF},
    {"Emerald VIP",    0x22C55EFF, 0x38BDF8FF},
};
inline constexpr int kPaletteCount = static_cast<int>(sizeof(kPalettes) / sizeof(kPalettes[0]));

struct Telemetry {
    int health = 0;
    int maxHealth = 100;
    int armor = 0;
    int wanted = 0;
    bool inVehicle = false;
    int speedKmh = 0;
    int vehHealthPct = 100;
    int vehFuelPct = 100;
    int clockHour = 12;
    int clockMinute = 0;
};

}  // namespace kc
