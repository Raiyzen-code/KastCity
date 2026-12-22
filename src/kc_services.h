#pragma once
// KastCity Independent Core Services (kc::)
// Unified ViceHook-native Player, Vehicle, World, and Telemetry API shared by
// KastCity HUD v2, 2D Phone / CarPlay, and future standalone KastCity modules.
#include "kc_core.h"
#include "kastcity.h"

namespace kc {

// Unified live telemetry snapshot (player + vehicle + fuel + clock)
Telemetry sampleTelemetry();

namespace player {
    bool fullRecovery();
    bool clearWanted();
}

namespace vehicle {
    Vehicle current();
    bool repair(Vehicle v);
    bool clean(Vehicle v);
    bool flip(Vehicle v);
    bool boost(Vehicle v, float deltaMs = 18.0f);
    void applyDriveMode(Vehicle v, int mode, bool forceTopSpeed = false);
    int  clearNearbyTraffic(float radius = 75.0f, int maxCount = 40);
    bool callValet();
}

namespace world {
    void setTime(int hour, int minute);
}

namespace sfx {
    enum class Sound { Nav, Select, Off, Back, Open, Close };
    void play(Sound s, bool enabled);
}

namespace perf {
    struct VramSnapshot {
        bool   valid = false;
        double usedMb = 0.0;
        double budgetMb = 0.0;
        double sharedMb = 0.0;
        double sharedBudgetMb = 0.0;
        float  usagePct = 0.0f;
        float  sharedPct = 0.0f;
        bool   guardActive = false;
        int    profile = 0;         // 0=Kapali, 1=Akilli, 2=Dusuk VRAM (6 GB)
        bool   ecoQosActive = false;
    };

    int          buildMenu();
    void         tick(double now, float dt);
    void         syncSystemSettings();
    VramSnapshot snapshot(bool forceSample = false);
    void         triggerManualCleanup();
    void         showSystemStatus();
    void         applyLowSpecPreset();
    void         resetAllSettings();
    void         shutdown(bool processTerminating);
}

}  // namespace kc
