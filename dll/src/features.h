// Player / combat / movement / world cheats ported from the external trainer. Ticked from the Present hook.
#pragma once
#include "game.h"
#include <mutex>
#include <atomic>

enum Feat
{
    // numpad column (same hotkeys as the external trainer)
    FGod, FStamina, FHunger, FThirst, FNoInfection, FAmmo, FWeaponDur, FBattery, FEncumbrance,
    FSpeed, FAimbot, FJump, FImmunity, FAccuracy, FInstantMove,
    // Ctrl+numpad column
    FSkill, FItemDur, FItemsKeep, FFreezeTime, FXp, FVehicle, FEsp, FFly, FFreeTrade, FInvisible,
    FClearFog,
    FCount
};

struct FeatInfo { const char* name; const char* key; int vk; bool ctrl; };   // vk 0: hidden (merged) feature
using ProcessEventFn = void(__fastcall*)(void* obj, void* fn, void* parms);
extern const FeatInfo FeatTable[FCount];

struct Settings
{
    bool on[FCount] = {};
    float speedMult = 2.f, jumpMult = 3.f, timeHour = 12.f, xpMult = 5.f;
    int skillValue = 50, season = 1;
    // overlay
    bool espDist = true, nearPanel = true, arrows = true, radar = true, aimVisCheck = true;
    float espRange = 150.f, nearRadius = 50.f, warnRadius = 10.f;
    // loot / vehicle ESP
    bool lootEsp = false, lootGround = true, lootContainers = true, lootUnsearched = false, vehicleEsp = false, traderEsp = false;
    float lootRange = 30.f, vehicleRange = 150.f;
    bool compass = true, compassEnemies = true;
    bool espHealthText = true;   // hostile health number under the head dot
    char lootSearch[128] = {};   // comma separated terms, empty = everything
};

class Features
{
public:
    Settings s;

    bool Attach(Game& g);                       // resolve offsets; false until the classes are loaded
    // Per-frame work. w/h: backbuffer size; inputOk: game window focused and menu closed.
    void Tick(Game& g, float w, float h, bool inputOk);
    // Game-thread work (status effects through the game's own cure functions); pe = unhooked ProcessEvent.
    void GameThreadTick(Game& g, ProcessEventFn pe);
    void SetOn(int f, bool on);                 // handles exclusivity (fly locks jump)
    void QueueSeason() { pendingSeason = s.season; }
    void QueueCarRepair() { carRepairPending = true; }   // done on the game thread
    void TurnAllOff(Game& g);                   // restore everything (unload / multiplayer)
    void ForgetCharacter();                     // new world: saved originals belong to dead objects

    bool attached = false;
    bool freeTradePatched = false;
    BOOL(WINAPI* setCursorPos)(int, int) = nullptr;   // unhooked SetCursorPos
    HWND hwnd = nullptr;

private:
    void TurnOff(Game& g, int f);
    bool StripTags(ue::addr container);
    void Slow(Game& g, ue::addr ch);            // 20 Hz group (what the trainer's worker thread did)
    void Aimbot(Game& g, ue::addr ch, float w, float h);
    void Accuracy(ue::addr ch);
    void Ammo(ue::addr ch);
    void Fly(ue::addr ch, bool inputOk);
    ue::addr Weapon(ue::addr ch);
    bool ScreenToClientScaled(float sx, float sy, float w, float h, POINT& pt);
    void UpdateVisibility(Game& g, ProcessEventFn pe);
    bool ClearShot(ProcessEventFn pe, ue::addr ch, const float from[3], const float to[3], ue::addr target);

    // world helpers
    void ResolveWorld();
    void HoldTimeOfDay(float hhmm);
    void RepairNearbyCars(Game& g, ProcessEventFn pe);
    void ClearFog(ProcessEventFn pe, bool on);   // game thread
    void FixCarParts(ue::addr comp, ProcessEventFn pe);
    void MaintainVehicle(Game& g);
    void ApplySeason(int season);
    void ResolveTrade();
    void SetTradePatch(bool on);
    void ApplyFreeTrade();
    void BlindHostiles(Game& g, ue::addr ch);
    void RestoreSight(ue::addr ch);
    void SetSkillPoints(Game& g, int v);
    void MultiplyXp(Game& g, float mult);
    void RepairInventory(ue::addr ch);
    void KeepItemCounts(ue::addr ch);
    std::vector<ue::addr> InventorySlots(ue::addr ch);

    bool wasOn[FCount] = {};
    ULONGLONG lastSlow = 0, noFallUntil = 0;
    bool noFallActive = false;
    int pendingSeason = -1;
    std::atomic<bool> carRepairPending{ false };

    // offsets
    ue::addr clsChar = 0, clsWeapon = 0;
    int chAttr, chWeapon, chAmmo, chMove, chSoftLim, chHardLim, chFallDmg, chSpread, chInv, chBodyTemp, chSprintNoise, chJogNoise;
    int mvWalk, mvJump, mvAccel, mvBrake, mvRotRate, mvMode, mvMaxFly, mvBrakeFly, mvVelocity;
    int aHealth, aStamina, aHunger, aThirst, aInfection, aMax, aMaxStamina, aBattery, aInfMeter;
    int aBodyCond, aPlayerStates, aActiveAttrs, aBodyTemp, aHypo, aBleedDrain, aIgnoreBleed, aInjured, aExtraDrain;
    uint8_t mIgnoreBleed, mInjured, mExtraDrain, mBitten = 0;
    int aBitten = -1;
    int brFireMode = -1, brRateMin = -1, brRateMax = -1;
    int wSimAmmo = -1, wReserve = -1, wReserveMax = -1, chReserve = -1, brUnlimited = -1;
    uint8_t brUnlimitedMask = 0;
    struct BarrelOrig { bool unlimited; uint8_t fireMode; float rateMin, rateMax; };
    std::unordered_map<ue::addr, BarrelOrig> barrelOrig;   // barrel -> values before Infinite Ammo
    int wAmmoMax, wAmmo, wDur, wMaxDur, wBarrel, wSpreadBase, wSpreadMult, brSpread, wRecoil = -1, wSway = -1, wShake = -1;
    int pcProg, pgSkillPoints, pgCatPoints, pgXp, invSlots, invQuick;
    std::vector<int> badTags;
    int tagTempNormal = -1, tagBleeding = -1, tagCold = -1, tagHypo = -1;
    int chEncLevel = -1, chEncMaxStam = -1, aEnergy = -1, aFatigue = -1;
    ue::addr fnClearFatigue = 0, fnOnRepEnergy = 0;
    ue::addr fnClearBleeding = 0, fnClearInfectionBuildup = 0, fnForceClearCold = 0, fnClearHypo = 0;
    ue::addr fnOnRepBodyCondition = 0, fnOnRepBodyTemp = 0, fnOnRepInfection = 0, fnHandleWeight = 0;
    ULONGLONG lastGameTick = 0, lastWeightCall = 0;
    bool weightRefresh = false;

    // saved originals
    float speedLast = 0, speedBase = 0, jumpLast = 0, jumpBase = 0;
    int fallOrig = -1;
    float softOrig = -1, hardOrig = -1;
    bool bleedSaved = false; float bleedDrainOrig = 0; bool ignoreBleedOrig = false;
    bool moveSaved = false; float moveOrig[3] = {};
    struct WeaponOrig { float spreadBase, spreadMult, recoilX, recoilY, sway; ue::addr shake; };
    std::mutex accMu;   // spreadOrig: written on the game thread, restored from the render thread
    std::unordered_map<ue::addr, WeaponOrig> spreadOrig;                       // weapon -> values before Perfect Accuracy
    std::unordered_map<ue::addr, std::pair<int, int>> itemSnap;                // slot -> {item name, amount}
    float xpLast = -1;
    struct SightSave { ue::addr cls; int radiusOff, loseOff; float radius, lose; };
    std::unordered_map<ue::addr, SightSave> sightOrig;
    bool noiseSaved = false; float noiseOrig[2] = {};
    ue::addr aimTarget = 0;
    // aimbot visibility: candidates from the render thread, results from the game thread's line traces
    struct AimCand { ue::addr actor; float pos[3], head[3]; };
    std::mutex visMu;
    std::vector<AimCand> visCands;
    std::unordered_map<ue::addr, bool> visible;
    ue::addr kslCdo = 0, fnLineTrace = 0;
    int ltWorld = -1, ltStart = -1, ltEnd = -1, ltChannel = -1, ltHit = -1, ltIgnoreSelf = -1, ltRet = -1, ltSize = 0, hrActor = -1, hrDistance = -1;
    ULONGLONG lastVis = 0;

    // lazily resolved world classes
    ue::addr clsSky = 0, clsCar = 0, sky = 0, clsGameState = 0, clsUdw = 0, clsLevelScript = 0, clsTradeUi = 0;
    int skyTime = -1, skyDateCtlSeason = -1, carFuel, carFuelMax, carHealth, carHealthMax;
    ue::addr fnCarOnRepHealth = 0, fnCarOnRepFuel = 0;
    // clear fog: Ultra Dynamic Sky fog parameters and its height fog component
    ue::addr fogSkyCls = 0, fogSky = 0, fnSetFogDensity = 0, fnSetVolumetricFog = 0;
    int skyFogComp = -1, skyFogClear = -1, skyFogCloudy = -1, fcDensity = -1, fcVolumetric = -1;
    uint8_t fcVolumetricMask = 0;
    bool fogSaved = false, fogVolumetricOrig = false;
    float fogClearOrig = 0, fogCloudyOrig = 0;
    ULONGLONG lastFog = 0, lastFogResolve = 0;
    int carComp = -1;   // BP_CarMaster_C.BP_CarComp (parts: battery, starter, fuel pump, fan belt, tyres)
    int gsSeason, udwSeason, lsSeasons, trDiscount, trValueMult, trPlayerCost;
    int zRadius = -1, zLose, anRadius = -1, anLose, hnRadius = -1, hnLose;
    std::vector<int> udwSnowOffs;
    ULONGLONG lastWorldResolve = 0, lastSeasonResolve = 0, lastTradeResolve = 0, lastTradeScan = 0;
    std::vector<ue::addr> tradeUis;
    struct Patch { ue::addr at, orig, patched; };
    std::vector<Patch> tradePatches;
};
