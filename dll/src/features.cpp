#include "features.h"
#include <cmath>
#include <algorithm>

void Log(const char* fmt, ...);   // main.cpp

using namespace ue;

const FeatInfo FeatTable[FCount] = {
    { "God Mode / Infinite Health", "Num 1", VK_NUMPAD1, false },
    { "Infinite Stamina", "Num 2", VK_NUMPAD2, false },
    { "No Hunger", "Num 3", VK_NUMPAD3, false },
    { "No Thirst", "Num 4", VK_NUMPAD4, false },
    { "No Infection (merged into No Status Effects)", "", 0, false },
    { "Infinite Ammo + No Reload + Full Auto", "Num 6", VK_NUMPAD6, false },
    { "No Weapon Durability Loss", "Num 7", VK_NUMPAD7, false },
    { "Infinite Flashlight Battery", "Num 8", VK_NUMPAD8, false },
    { "No Encumbrance (merged into No Status Effects)", "", 0, false },
    { "Speed Hack", "Num 0", VK_NUMPAD0, false },
    { "Hostile Aimbot (hold Right Click)", "Num .", VK_DECIMAL, false },
    { "High Jump", "Num +", VK_ADD, false },
    { "No Status Effects (bleed, infection, cold, tired, weight)", "Num /", VK_DIVIDE, false },
    { "Perfect Accuracy (no spread, no recoil)", "Num *", VK_MULTIPLY, false },
    { "Instant Movement", "Num -", VK_SUBTRACT, false },
    { "Skill Points", "Ctrl+Num 1", VK_NUMPAD1, true },
    { "Infinite Item Durability", "Ctrl+Num 3", VK_NUMPAD3, true },
    { "Items Never Run Out", "Ctrl+Num 5", VK_NUMPAD5, true },
    { "Freeze Time at Hour", "Ctrl+Num 6", VK_NUMPAD6, true },
    { "XP Multiplier", "Ctrl+Num 7", VK_NUMPAD7, true },
    { "Vehicle: Infinite Fuel & No Damage", "Ctrl+Num 8", VK_NUMPAD8, true },
    { "ESP (head dots)", "Ctrl+Num 0", VK_NUMPAD0, true },
    { "Fly Hack (Space up / LCtrl down)", "Ctrl+Num +", VK_ADD, true },
    { "Free Trade (take without giving)", "Ctrl+Num -", VK_SUBTRACT, true },
    { "Invisible to Zombies/Hostiles", "Ctrl+Num .", VK_DECIMAL, true },
    { "Clear Fog", "Ctrl+Num 2", VK_NUMPAD2, true },
};

static const float InstantAccel = 200000.f, InstantYawRate = 100000.f, FlyVerticalSpeed = 800.f;
static const int SLOT_STRIDE = 0x40, SLOT_NAME = 0x08, SLOT_AMOUNT = 0x10, SLOT_DUR = 0x20;   // S_Slots
static const int SC_COMPTOWORLD = 0x1C0;
static const uint8_t MOVE_Falling = 3, MOVE_Flying = 5;

static float F(addr a) { return R<float>(a); }
static void SetF(addr a, float v) { if (R<float>(a) != v) W(a, v); }
static void Fill(addr a, int off, float max) { if (a && max > 0 && F(a + off) < max) W(a + off, max); }
static bool GetBit(addr a, uint8_t m) { return (R<uint8_t>(a) & m) != 0; }
static void SetBit(addr a, uint8_t m, bool on)
{
    uint8_t b = R<uint8_t>(a), v = on ? (b | m) : (b & ~m);
    if (v != b) W(a, v);
}

bool Features::Attach(Game& g)
{
    auto c = FindClasses({ "BP_CharacterBase_C", "BP_WeaponBase_C", "BP_AttributeComponent_C", "Character", "CharacterMovementComponent",
                           "ProgressionComponent_C", "Inventory_Component_C", "EBBarrel", "BP_HmzPlayerController_C" });
    if (c.size() < 9) return false;
    clsChar = c["BP_CharacterBase_C"]; clsWeapon = c["BP_WeaponBase_C"];
    addr attr = c["BP_AttributeComponent_C"], mv = c["CharacterMovementComponent"];
    chMove = Off(c["Character"], "CharacterMovement");
    mvWalk = Off(mv, "MaxWalkSpeed"); mvJump = Off(mv, "JumpZVelocity"); mvAccel = Off(mv, "MaxAcceleration");
    mvBrake = Off(mv, "BrakingDecelerationWalking"); mvRotRate = Off(mv, "RotationRate"); mvMode = Off(mv, "MovementMode");
    mvMaxFly = Off(mv, "MaxFlySpeed"); mvBrakeFly = Off(mv, "BrakingDecelerationFlying"); mvVelocity = Off(mv, "Velocity");
    chFallDmg = Off(clsChar, "FallDamage_Enabled"); chSpread = Off(clsChar, "CurrentSpacing");
    chAttr = Off(clsChar, "BP_AttributeComponent"); chWeapon = Off(clsChar, "EquippedWeapon"); chAmmo = Off(clsChar, "AmmoCurrent");
    chSoftLim = Off(clsChar, "EncumneredSoftLimit"); chHardLim = Off(clsChar, "EncumberedHardLimit");
    chInv = Off(clsChar, "Inventory_Component"); chBodyTemp = Off(clsChar, "BodyTempStatus");
    chSprintNoise = Off(clsChar, "SprintingNoise"); chJogNoise = Off(clsChar, "JoggingNoise");
    aHealth = Off(attr, "health"); aStamina = Off(attr, "Stamina"); aHunger = Off(attr, "Hunger"); aThirst = Off(attr, "Thirst");
    aInfection = Off(attr, "infection"); aMax = Off(attr, "MaxAttributeValue"); aMaxStamina = Off(attr, "MaxStamina");
    aBattery = Off(attr, "Battery"); aInfMeter = Off(attr, "InfectionMeter");
    aBitten = BoolOff(attr, "BittenRecently?", mBitten);
    aBodyCond = Off(attr, "BodyCondition"); aPlayerStates = Off(attr, "PlayerStates"); aActiveAttrs = Off(attr, "ActiveAttributes");
    aBodyTemp = Off(attr, "BodyTempStatus"); aHypo = Off(attr, "HypoProgress"); aBleedDrain = Off(attr, "BleedDrainValue");
    aIgnoreBleed = BoolOff(attr, "IgnoreBleed?", mIgnoreBleed); aInjured = BoolOff(attr, "IsInjured", mInjured);
    aExtraDrain = BoolOff(attr, "ExtraHealthDrain", mExtraDrain);
    wAmmoMax = Off(clsWeapon, "AmmoMax"); wAmmo = Off(clsWeapon, "AmmoCurrent"); wDur = Off(clsWeapon, "CurrentDurability");
    wMaxDur = Off(clsWeapon, "MaxDurability"); wBarrel = Off(clsWeapon, "EBBarrel"); wSpreadBase = Off(clsWeapon, "SpreadBase");
    wSpreadMult = Off(clsWeapon, "SpreadMultiplier"); brSpread = Off(c["EBBarrel"], "Spread");
    wSimAmmo = Off(clsWeapon, "SimAmmo"); wReserve = Off(clsWeapon, "AmmoInReserve"); wReserveMax = Off(clsWeapon, "AmmoInReserveMax");
    chReserve = Off(clsChar, "AmmoReserve"); brUnlimited = BoolOff(c["EBBarrel"], "CycleAmmoUnlimited", brUnlimitedMask);
    brFireMode = Off(c["EBBarrel"], "FireMode"); brRateMin = Off(c["EBBarrel"], "FireRateMin"); brRateMax = Off(c["EBBarrel"], "FireRateMax");
    wRecoil = Off(clsWeapon, "WeaponRecoil"); wSway = Off(clsWeapon, "SwayMultiplier"); wShake = Off(clsWeapon, "CameraShake");
    pcProg = Off(c["BP_HmzPlayerController_C"], "ProgressionComponent");
    pgSkillPoints = Off(c["ProgressionComponent_C"], "SkillPoints"); pgCatPoints = Off(c["ProgressionComponent_C"], "SkillPoints_New");
    pgXp = Off(c["ProgressionComponent_C"], "XP_Current");
    invSlots = Off(c["Inventory_Component_C"], "inventory"); invQuick = Off(c["Inventory_Component_C"], "quickslots");
    for (const char* t : { "Attributes.Health.Bleeding", "Attributes.Health.CommonCold", "Attributes.Health.Hypo",
                           "Attributes.Infection", "Attributes.InfectionBuildup" })
        if (int i = FindName(t); i >= 0) badTags.push_back(i);
    tagTempNormal = FindName("Attributes.Temperature.Normal");
    tagBleeding = FindName("Attributes.Health.Bleeding");
    tagCold = FindName("Attributes.Health.CommonCold");
    tagHypo = FindName("Attributes.Health.Hypo");
    chEncLevel = Off(clsChar, "EncumberedLevel"); chEncMaxStam = Off(clsChar, "EncumberedMaxStam");
    // ClearBleeding only arms a 60 s timer; EventClearBleeding is what removes the tag and refreshes the HUD.
    fnClearBleeding = FindFunction(attr, "EventClearBleeding");
    fnClearInfectionBuildup = FindFunction(attr, "ClearInfectionBuildup");
    fnForceClearCold = FindFunction(attr, "ForceClearCold");
    fnClearHypo = FindFunction(attr, "ClearHypo");
    fnOnRepBodyCondition = FindFunction(attr, "OnRep_BodyCondition");
    fnOnRepBodyTemp = FindFunction(attr, "OnRep_BodyTempstatus");
    fnOnRepInfection = FindFunction(attr, "OnRep_Infection");
    fnHandleWeight = FindFunction(clsChar, "HandleWeight");
    aEnergy = Off(attr, "Energy"); aFatigue = Off(attr, "Fatigue");
    fnClearFatigue = FindFunction(attr, "ClearFatigue"); fnOnRepEnergy = FindFunction(attr, "OnRep_Energy");
    if (auto k = FindClasses({ "KismetSystemLibrary" }); k.count("KismetSystemLibrary"))
    {
        addr ksl = k["KismetSystemLibrary"];
        kslCdo = FindObject("Default__KismetSystemLibrary", ksl);
        fnLineTrace = FindFunction(ksl, "LineTraceSingle");
        addr hr = FindObject("HitResult", 0, "ScriptStruct");
        if (fnLineTrace && kslCdo && hr)
        {
            ltWorld = Off(fnLineTrace, "WorldContextObject"); ltStart = Off(fnLineTrace, "Start"); ltEnd = Off(fnLineTrace, "End");
            ltChannel = Off(fnLineTrace, "TraceChannel"); ltHit = Off(fnLineTrace, "OutHit"); ltIgnoreSelf = Off(fnLineTrace, "bIgnoreSelf");
            ltRet = Off(fnLineTrace, "ReturnValue"); ltSize = R<uint16_t>(fnLineTrace + 0xB6);   // UFunction::ParmsSize
            hrActor = Off(hr, "Actor"); hrDistance = Off(hr, "Distance");
            if (min(min(ltWorld, ltStart), min(min(ltEnd, ltChannel), min(min(ltHit, ltIgnoreSelf), min(ltRet, min(hrActor, hrDistance))))) < 0 || ltSize < 0xED)
                fnLineTrace = 0;   // layout not as expected: visibility check stays off
        }
        else fnLineTrace = 0;
    }
    zRadius = Off(g.clsZeek, "PerceptionRadius"); zLose = Off(g.clsZeek, "PerceptionLoseRadius");
    Log("aimbot line trace: %s", fnLineTrace ? "ready" : "unavailable");
    attached = chMove >= 0 && chAttr >= 0 && mvWalk >= 0;
    return attached;
}

void Features::SetOn(int f, bool on)
{
    if (f == FJump && on && s.on[FFly]) return;          // fly locks jump
    if (f == FFly && on) s.on[FJump] = false;
    s.on[f] = on;
}

void Features::ForgetCharacter()
{
    speedLast = speedBase = jumpLast = jumpBase = 0;
    fallOrig = -1; softOrig = hardOrig = -1; bleedSaved = moveSaved = noiseSaved = false;
    { std::lock_guard<std::mutex> lk(accMu); spreadOrig.clear(); }
    itemSnap.clear(); sightOrig.clear(); xpLast = -1; aimTarget = 0;
    memcpy(wasOn, s.on, sizeof wasOn);   // keep the toggles, don't run Off() on dead objects
    noFallUntil = 0; noFallActive = false;
}

addr Features::Weapon(addr ch)
{
    addr w = P(ch + chWeapon);
    return w && Inherits(Cls(w), clsWeapon) ? w : 0;
}

// ---- Per frame ----
void Features::Tick(Game& g, float w, float h, bool inputOk)
{
    addr ch = g.Char();
    if (!attached || !ch) return;
    if (s.on[FFly]) s.on[FJump] = false;

    // Transitions: switching something off restores what it changed.
    for (int f = 0; f < FCount; f++)
    {
        if (wasOn[f] && !s.on[f]) TurnOff(g, f);
        wasOn[f] = s.on[f];
    }

    if (s.on[FAmmo]) Ammo(ch);
    if (s.on[FFly]) Fly(ch, inputOk);
    if (s.on[FAimbot] && inputOk && (GetAsyncKeyState(VK_RBUTTON) & 0x8000)) Aimbot(g, ch, w, h);
    else aimTarget = 0;

    ULONGLONG now = GetTickCount64();
    if (now - lastSlow >= 50) { lastSlow = now; Slow(g, ch); }
}

void Features::Slow(Game& g, addr ch)
{
    addr a = P(ch + chAttr);
    addr mv = P(ch + chMove);
    float amax = a ? F(a + aMax) : 0;

    if (pendingSeason >= 0) { ApplySeason(pendingSeason); pendingSeason = -1; }
    ULONGLONG now = GetTickCount64();
    if (now < noFallUntil) { W<uint8_t>(ch + chFallDmg, 0); noFallActive = true; }
    else if (noFallActive && !s.on[FJump]) { W<uint8_t>(ch + chFallDmg, 1); noFallActive = false; }


    if (s.on[FWeaponDur])
        if (addr wp = Weapon(ch))
        {
            float mx = F(wp + wMaxDur);
            if (mx > 0 && F(wp + wDur) < mx) W(wp + wDur, mx);
        }
    if (s.on[FBattery] && a && F(a + aBattery) < 100.f) W(a + aBattery, 100.f);
    if (s.on[FSpeed] && mv)
    {
        float cur = F(mv + mvWalk);
        if (cur > 0)
        {
            if (fabsf(cur - speedLast) > 0.01f) speedBase = cur;   // game changed it (walk/sprint/crouch): new base
            float target = speedBase * s.speedMult;
            if (fabsf(cur - target) > 0.01f) W(mv + mvWalk, target);
            speedLast = target;
        }
    }
    if (s.on[FJump] && mv)
    {
        float cur = F(mv + mvJump);
        if (cur > 0)
        {
            if (fabsf(cur - jumpLast) > 0.01f) jumpBase = cur;
            float target = jumpBase * s.jumpMult;
            if (fabsf(cur - target) > 0.01f) W(mv + mvJump, target);
            jumpLast = target;
            if (fallOrig < 0) fallOrig = R<uint8_t>(ch + chFallDmg);   // big jumps would kill on landing
            W<uint8_t>(ch + chFallDmg, 0);
        }
    }
    if (s.on[FInstantMove] && mv)
    {
        if (!moveSaved) { moveOrig[0] = F(mv + mvAccel); moveOrig[1] = F(mv + mvBrake); moveOrig[2] = F(mv + mvRotRate + 4); moveSaved = true; }
        SetF(mv + mvAccel, InstantAccel); SetF(mv + mvBrake, InstantAccel); SetF(mv + mvRotRate + 4, InstantYawRate);
    }
    if (s.on[FSkill]) SetSkillPoints(g, s.skillValue);
    if (s.on[FItemDur]) RepairInventory(ch);
    if (s.on[FItemsKeep]) KeepItemCounts(ch);
    if (s.on[FFreezeTime]) HoldTimeOfDay(s.timeHour * 100.f);
    if (s.on[FXp]) MultiplyXp(g, s.xpMult);
    if (s.on[FVehicle]) MaintainVehicle(g);
    if (s.on[FFreeTrade]) ApplyFreeTrade();
    if (s.on[FInvisible]) BlindHostiles(g, ch);
}

// ---- Status effects (game thread, called from the ProcessEvent hook) ----
// The HUD indicators (bleeding, infection buildup, cold, encumbered) are switched on by events and only switched
// off by the game's own cure functions / OnRep notifies, so those are called here instead of just editing memory.
static bool HasTag(addr container, int name)
{
    addr data = P(container);
    int n = R<int>(container + 8);
    for (int i = 0; name >= 0 && data && i < n && i < 256; i++)
        if (R<int>(data + (addr)i * 8) == name) return true;
    return false;
}

// Removes the bad tags from a container's explicit tag array in place; true if anything was removed.
bool Features::StripTags(addr container)
{
    addr data = P(container);
    int n = R<int>(container + 8);
    if (!data || n <= 0 || n > 256) return false;
    std::vector<uint64_t> tags(n), kept;
    if (!Read(data, tags.data(), n * 8)) return false;
    for (uint64_t t : tags)
        if (std::find(badTags.begin(), badTags.end(), (int)(uint32_t)t) == badTags.end()) kept.push_back(t);
    if (kept.size() == tags.size()) return false;
    if (!kept.empty()) Write(data, kept.data(), kept.size() * 8);
    W(container + 8, (int)kept.size());
    return true;
}

void Features::GameThreadTick(Game& g, ProcessEventFn pe)
{
    addr ch = g.Char();
    if (!attached || !ch || !pe) return;
    addr a = P(ch + chAttr);
    if (!a) return;

    // Vitals: pinned at full on the game thread itself, so they never visibly tick down between writes.
    float amax = F(a + aMax) > 0 ? F(a + aMax) : 100.f;
    if (s.on[FGod]) SetF(a + aHealth, amax);
    if (s.on[FStamina]) SetF(a + aStamina, F(a + aMaxStamina) > 0 ? F(a + aMaxStamina) : 100.f);
    if (s.on[FHunger]) SetF(a + aHunger, amax);
    if (s.on[FThirst]) SetF(a + aThirst, amax);
    // Accuracy right after the game's own per-tick spread / crosshair update, so no shot ever sees its value.
    if (s.on[FAccuracy]) { std::lock_guard<std::mutex> lk(accMu); Accuracy(ch); }

    if (carRepairPending.exchange(false)) RepairNearbyCars(g, pe);
    if (s.on[FClearFog] || fogSaved) ClearFog(pe, s.on[FClearFog]);

    ULONGLONG now = GetTickCount64();
    if (s.on[FAimbot] && s.aimVisCheck && fnLineTrace && now - lastVis >= 50) { lastVis = now; UpdateVisibility(g, pe); }
    if (now - lastGameTick < 100) return;
    lastGameTick = now;
    auto call = [&](addr obj, addr fn) {
        alignas(16) uint8_t parms[64] = {};   // every function used here takes no parameters
        if (fn) pe((void*)obj, (void*)fn, parms);
    };
    if (weightRefresh) { weightRefresh = false; call(ch, fnHandleWeight); }
    if (!s.on[FImmunity]) return;

    // Infection: buildup meter (green indicator) and the infection bar itself.
    if (F(a + aInfMeter) > 0) call(a, fnClearInfectionBuildup);
    if (F(a + aInfection) < amax) { W(a + aInfection, amax); call(a, fnOnRepInfection); }
    if (aBitten >= 0) SetBit(a + aBitten, mBitten, false);

    // Bleeding (red indicator), common cold, hypothermia.
    if (HasTag(a + aBodyCond, tagBleeding) || GetBit(a + aExtraDrain, mExtraDrain))
    {
        call(a, fnClearBleeding);
        Log("bleeding: EventClearBleeding called (fn %p), tag still present after: %d", (void*)fnClearBleeding, HasTag(a + aBodyCond, tagBleeding));
    }
    if (HasTag(a + aBodyCond, tagCold)) call(a, fnForceClearCold);
    if (HasTag(a + aBodyCond, tagHypo) || F(a + aHypo) > 0) { SetF(a + aHypo, 0.f); call(a, fnClearHypo); }
    // Anything the cure functions left behind: strip it and let the game refresh its UI.
    if (StripTags(a + aBodyCond)) call(a, fnOnRepBodyCondition);
    StripTags(a + aPlayerStates);
    StripTags(a + aActiveAttrs);
    if (tagTempNormal >= 0 && (R<int>(a + aBodyTemp) != tagTempNormal || R<int>(ch + chBodyTemp) != tagTempNormal))
    {
        W(a + aBodyTemp, tagTempNormal); W(a + aBodyTemp + 4, 0);
        W(ch + chBodyTemp, tagTempNormal); W(ch + chBodyTemp + 4, 0);
        call(a, fnOnRepBodyTemp);
    }
    if (!bleedSaved) { bleedDrainOrig = F(a + aBleedDrain); ignoreBleedOrig = GetBit(a + aIgnoreBleed, mIgnoreBleed); bleedSaved = true; }
    SetF(a + aBleedDrain, 0.f);
    SetBit(a + aIgnoreBleed, mIgnoreBleed, true);
    SetBit(a + aInjured, mInjured, false);
    SetBit(a + aExtraDrain, mExtraDrain, false);

    // Tired (moon icon): fatigued only while Energy is 0; ClearFatigue resets Fatigue and refreshes the HUD.
    if (aEnergy >= 0 && F(a + aEnergy) < 10.f) { W(a + aEnergy, 10.f); call(a, fnOnRepEnergy); }
    if (aFatigue >= 0 && F(a + aFatigue) > 0.f) call(a, fnClearFatigue);
    // Encumbrance: raise the limits, then let HandleWeight recompute the level (KG icon) and the stamina cap.
    if (softOrig < 0) { softOrig = F(ch + chSoftLim); hardOrig = F(ch + chHardLim); }
    SetF(ch + chSoftLim, 9999.f);
    SetF(ch + chHardLim, 9999.f);
    // (EncumberedMaxStam keeps a stale value while unencumbered, so only the level decides.)
    if (R<int>(ch + chEncLevel) != 0 && now - lastWeightCall > 2000)
    {
        lastWeightCall = now;
        call(ch, fnHandleWeight);
    }
}

void Features::TurnOff(Game& g, int f)
{
    addr ch = g.Char();
    addr mv = ch ? P(ch + chMove) : 0, a = ch ? P(ch + chAttr) : 0;
    switch (f)
    {
    case FSpeed:
        if (mv && speedBase > 0 && fabsf(F(mv + mvWalk) - speedLast) < 0.01f) W(mv + mvWalk, speedBase);
        speedLast = speedBase = 0;
        break;
    case FJump:
        if (mv && jumpBase > 0 && fabsf(F(mv + mvJump) - jumpLast) < 0.01f) W(mv + mvJump, jumpBase);
        jumpLast = jumpBase = 0;
        if (ch && fallOrig >= 0) W<uint8_t>(ch + chFallDmg, (uint8_t)fallOrig);
        fallOrig = -1;
        break;
    case FImmunity:
        if (a && bleedSaved) { W(a + aBleedDrain, bleedDrainOrig); SetBit(a + aIgnoreBleed, mIgnoreBleed, ignoreBleedOrig); }
        bleedSaved = false;
        if (ch && softOrig >= 0) { W(ch + chSoftLim, softOrig); W(ch + chHardLim, hardOrig); }
        softOrig = hardOrig = -1;
        weightRefresh = true;   // game thread re-runs HandleWeight with the real limits
        break;
    case FAccuracy:
    {
        std::lock_guard<std::mutex> lk(accMu);
        for (auto& [wp, o] : spreadOrig)
            if (Inherits(Cls(wp), clsWeapon))   // skip weapons destroyed since
            {
                W(wp + wSpreadBase, o.spreadBase); W(wp + wSpreadMult, o.spreadMult);
                if (wRecoil >= 0) { W(wp + wRecoil, o.recoilX); W(wp + wRecoil + 4, o.recoilY); }
                if (wSway >= 0) W(wp + wSway, o.sway);
                if (wShake >= 0) W(wp + wShake, o.shake);
            }
        spreadOrig.clear();
        break;
    }
    case FInstantMove:
        if (mv && moveSaved) { W(mv + mvAccel, moveOrig[0]); W(mv + mvBrake, moveOrig[1]); W(mv + mvRotRate + 4, moveOrig[2]); }
        moveSaved = false;
        break;
    case FItemsKeep: itemSnap.clear(); break;
    case FXp: xpLast = -1; break;
    case FFly:
        if (mv) W<uint8_t>(mv + mvMode, MOVE_Falling);   // back to normal movement
        noFallUntil = GetTickCount64() + 6000;
        break;
    case FFreeTrade: SetTradePatch(false); break;
    case FInvisible: RestoreSight(ch); break;
    case FAimbot: aimTarget = 0; break;
    case FClearFog:   // parameters back now (also on unload); the game thread restores volumetric fog
        if (fogSaved && fogSky && Cls(fogSky) == fogSkyCls) { W(fogSky + skyFogClear, fogClearOrig); W(fogSky + skyFogCloudy, fogCloudyOrig); }
        break;
    case FAmmo:
        for (auto& [barrel, o] : barrelOrig)
            if (Cls(barrel))   // skip barrels destroyed since
            {
                if (brUnlimited >= 0) SetBit(barrel + brUnlimited, brUnlimitedMask, o.unlimited);
                if (brFireMode >= 0) W<uint8_t>(barrel + brFireMode, o.fireMode);
                if (brRateMin >= 0) { W(barrel + brRateMin, o.rateMin); W(barrel + brRateMax, o.rateMax); }
            }
        barrelOrig.clear();
        break;
    }
}

void Features::TurnAllOff(Game& g)
{
    for (int f = 0; f < FCount; f++)
        if (wasOn[f]) TurnOff(g, f);
    memset(wasOn, 0, sizeof wasOn);
    addr ch = g.Char();
    if (ch && (noFallActive || GetTickCount64() < noFallUntil)) W<uint8_t>(ch + chFallDmg, 1);   // grace window must not outlive us
    noFallUntil = 0; noFallActive = false;
}

// ---- Combat ----
// Infinite ammo + no reload + full auto, every frame so the magazine never reaches zero during full-auto fire:
// the character's live count, the weapon's copy and its SimAmmo (what the fire logic checks), the reserve,
// and the barrel's own ammo cycle (CycleAmmoUnlimited) so it never raises AmmoDepleted.
void Features::Ammo(addr ch)
{
    addr wp = Weapon(ch);
    if (!wp) return;
    int mx = R<int>(wp + wAmmoMax);   // magazine size; 0 for melee
    if (mx <= 0) return;
    if (R<int>(ch + chAmmo) < mx) W(ch + chAmmo, mx);
    if (R<int>(wp + wAmmo) < mx) W(wp + wAmmo, mx);
    if (wSimAmmo >= 0 && R<int>(wp + wSimAmmo) < mx) W(wp + wSimAmmo, mx);
    if (wReserve >= 0 && wReserveMax >= 0)
    {
        int rmax = max(R<int>(wp + wReserveMax), mx);
        if (R<int>(wp + wReserve) < rmax) W(wp + wReserve, rmax);
        if (chReserve >= 0 && R<int>(ch + chReserve) < rmax) W(ch + chReserve, rmax);
    }
    addr barrel = P(wp + wBarrel);
    if (!barrel || brUnlimited < 0 || brFireMode < 0 || brRateMin < 0) return;
    if (!barrelOrig.count(barrel))
        barrelOrig[barrel] = { GetBit(barrel + brUnlimited, brUnlimitedMask), R<uint8_t>(barrel + brFireMode), F(barrel + brRateMin), F(barrel + brRateMax) };
    SetBit(barrel + brUnlimited, brUnlimitedMask, true);
    // Full auto for every gun: the construction script maps Automatic to EBBarrel.FireMode (0 full auto, 1 semi),
    // and the barrel's FireRate (shots/s) also paces bolt/pump guns; at least 10/s, faster guns keep their own.
    if (R<uint8_t>(barrel + brFireMode) != 0) W<uint8_t>(barrel + brFireMode, 0);
    const float minRate = 10.f;
    if (F(barrel + brRateMin) < minRate) W(barrel + brRateMin, minRate);
    if (F(barrel + brRateMax) < minRate) W(barrel + brRateMax, minRate);
}

// Spread: the character recomputes EBBarrel.Spread every frame as (situation) * SpreadBase * SpreadMultiplier,
// so zeroing the two weapon factors removes it without racing the game.
// Recoil: every shot calls PlayerController.InitRecoil(WeaponRecoil, ..., RecoilModifier) and starts the weapon's
// CameraShake; a zero recoil vector, no shake class and no aim sway leave the aim exactly where it was.
void Features::Accuracy(addr ch)
{
    if (F(ch + chSpread) > 0) W(ch + chSpread, 0.f);   // crosshair bloom
    addr wp = Weapon(ch);
    if (!wp) return;
    if (!spreadOrig.count(wp))
        spreadOrig[wp] = { F(wp + wSpreadBase), F(wp + wSpreadMult), wRecoil >= 0 ? F(wp + wRecoil) : 0, wRecoil >= 0 ? F(wp + wRecoil + 4) : 0,
                           wSway >= 0 ? F(wp + wSway) : 0, wShake >= 0 ? P(wp + wShake) : 0 };
    SetF(wp + wSpreadBase, 0.f); SetF(wp + wSpreadMult, 0.f);
    if (wRecoil >= 0) { SetF(wp + wRecoil, 0.f); SetF(wp + wRecoil + 4, 0.f); }
    if (wSway >= 0) SetF(wp + wSway, 0.f);
    if (wShake >= 0 && P(wp + wShake)) W<addr>(wp + wShake, 0);
    addr barrel = P(wp + wBarrel);
    if (barrel) SetF(barrel + brSpread, 0.f);
}

bool Features::ScreenToClientScaled(float sx, float sy, float w, float h, POINT& pt)
{
    RECT rc;
    if (!hwnd || !GetClientRect(hwnd, &rc) || rc.right <= 0 || w <= 0) return false;
    pt.x = (LONG)(sx * rc.right / w);
    pt.y = (LONG)(sy * rc.bottom / h);
    return ClientToScreen(hwnd, &pt) != 0;
}

// While right mouse is held with a gun, keeps the cursor (the game aims at it) on the nearest live hostile's head
// within ESP range. With the visibility check on, only hostiles with a clear line of fire are picked, so a zombie
// inside a building never wins over one in the open just because it is closer.
void Features::Aimbot(Game& g, addr ch, float w, float h)
{
    addr wp = Weapon(ch);
    float me[3];
    memcpy(me, g.me, sizeof me);   // world position, also correct while seated in a vehicle
    if (!wp || R<int>(wp + wAmmoMax) <= 0 || !g.camOk) { aimTarget = 0; return; }
    float range = s.espRange * 100.f;   // metres -> cm
    bool check = s.aimVisCheck && fnLineTrace;

    // Candidates on screen and in range; published for the game thread's line traces.
    struct Cand { AimCand c; float d2, sx, sy; };
    std::vector<Cand> cands;
    for (const auto& t : g.Targets())
    {
        Cand k{};
        k.c.actor = t.actor;
        if (!g.HostileAlive(t) || !g.Loc(t.actor, k.c.pos)) continue;
        float dx = k.c.pos[0] - me[0], dy = k.c.pos[1] - me[1], dz = k.c.pos[2] - me[2];
        k.d2 = dx * dx + dy * dy + dz * dz;
        if (k.d2 > range * range) continue;
        g.AimPoint(t, k.c.pos, k.c.head);
        if (!Game::WorldToScreen(g.cam, k.c.head, w, h, k.sx, k.sy)) continue;
        cands.push_back(k);
    }
    std::unordered_map<addr, bool> vis;
    if (check)
    {
        std::lock_guard<std::mutex> lk(visMu);
        visCands.clear();
        for (const Cand& k : cands) visCands.push_back(k.c);
        vis = visible;
    }
    auto ok = [&](addr actor) { if (!check) return true; auto it = vis.find(actor); return it != vis.end() && it->second; };

    const Cand* pick = nullptr;
    for (const Cand& k : cands)   // keep the current target while it stays valid
        if (k.c.actor == aimTarget && ok(k.c.actor)) { pick = &k; break; }
    if (!pick)
        for (const Cand& k : cands)
            if (ok(k.c.actor) && (!pick || k.d2 < pick->d2)) pick = &k;
    aimTarget = pick ? pick->c.actor : 0;
    POINT pt;
    if (pick && setCursorPos && ScreenToClientScaled(pick->sx, pick->sy, w, h, pt)) setCursorPos(pt.x, pt.y);
}

// Game thread: line-of-fire test for every published candidate (head, then body) from roughly gun height.
void Features::UpdateVisibility(Game& g, ProcessEventFn pe)
{
    std::vector<AimCand> cands;
    {
        std::lock_guard<std::mutex> lk(visMu);
        cands = visCands;
    }
    addr ch = g.Char();
    float from[3];
    memcpy(from, g.me, sizeof from);   // render thread's world position (vehicle-aware)
    from[2] += 40.f;
    std::unordered_map<addr, bool> res;
    for (size_t i = 0; i < cands.size() && i < 32; i++)
        res[cands[i].actor] = ClearShot(pe, ch, from, cands[i].head, cands[i].actor) || ClearShot(pe, ch, from, cands[i].pos, cands[i].actor);
    std::lock_guard<std::mutex> lk(visMu);
    visible = std::move(res);
}

// UKismetSystemLibrary::LineTraceSingle on the Visibility channel, ignoring the player.
bool Features::ClearShot(ProcessEventFn pe, addr ch, const float from[3], const float to[3], addr target)
{
    std::vector<uint8_t> p(ltSize + 16, 0);
    *(addr*)&p[ltWorld] = ch;
    memcpy(&p[ltStart], from, 12);
    memcpy(&p[ltEnd], to, 12);
    p[ltChannel] = 0;      // ETraceTypeQuery::TraceTypeQuery1 = Visibility
    p[ltIgnoreSelf] = 1;
    pe((void*)kslCdo, (void*)fnLineTrace, p.data());
    if (!p[ltRet]) return true;                                                   // nothing in the way
    if (*(int*)&p[ltHit + hrActor] == R<int>(target + 0xC)) return true;          // hit the target itself (weak ptr index)
    float dx = to[0] - from[0], dy = to[1] - from[1], dz = to[2] - from[2];
    return *(float*)&p[ltHit + hrDistance] >= sqrtf(dx * dx + dy * dy + dz * dz) - 50.f;   // blocked only at the target
}
// ---- Movement ----
void Features::Fly(addr ch, bool inputOk)
{
    addr mv = P(ch + chMove);
    if (!mv) return;
    if (R<uint8_t>(mv + mvMode) != MOVE_Flying) W<uint8_t>(mv + mvMode, MOVE_Flying);
    // Horizontal fly speed follows the (possibly speed-hacked) walk speed; brake hard so hovering is stable.
    float fly = max(F(mv + mvWalk) * 1.5f, 600.f);
    if (fabsf(F(mv + mvMaxFly) - fly) > 1.f) W(mv + mvMaxFly, fly);
    if (F(mv + mvBrakeFly) < 4000.f) W(mv + mvBrakeFly, 4000.f);
    bool up = inputOk && (GetAsyncKeyState(VK_SPACE) & 0x8000);
    bool down = inputOk && (GetAsyncKeyState(VK_LCONTROL) & 0x8000);
    W(mv + mvVelocity + 8, up ? FlyVerticalSpeed : down ? -FlyVerticalSpeed : 0.f);
}

// ---- Progression / inventory ----
// Unspent points: a total plus TArray<Struct_SkillCategoryPoints {Category byte, Points int @+4, Experience int @+8}>.
void Features::SetSkillPoints(Game& g, int v)
{
    addr prog = P(g.PC() + pcProg);
    if (!prog) return;
    if (R<int>(prog + pgSkillPoints) != v) W(prog + pgSkillPoints, v);
    addr data = P(prog + pgCatPoints);
    int n = R<int>(prog + pgCatPoints + 8);
    for (int i = 0; data && i < n && i < 16; i++)
        if (R<int>(data + i * 0xC + 4) != v) W(data + i * 0xC + 4, v);
}

void Features::MultiplyXp(Game& g, float mult)
{
    addr prog = P(g.PC() + pcProg);
    if (!prog) return;
    float cur = F(prog + pgXp);
    if (xpLast >= 0 && cur > xpLast && mult != 1.f)
    {
        cur = xpLast + (cur - xpLast) * mult;
        W(prog + pgXp, cur);
    }
    xpLast = cur;   // a drop means a level-up reset: just follow it
}

std::vector<addr> Features::InventorySlots(addr ch)
{
    std::vector<addr> r;
    addr inv = P(ch + chInv);
    if (!inv) return r;
    for (int arrOff : { invSlots, invQuick })
    {
        addr d = P(inv + arrOff);
        int n = R<int>(inv + arrOff + 8);
        for (int i = 0; d && i < n && i < 256; i++) r.push_back(d + (addr)i * SLOT_STRIDE);
    }
    return r;
}

void Features::RepairInventory(addr ch)
{
    for (addr sl : InventorySlots(ch))
    {
        float d = F(sl + SLOT_DUR);
        if (d > 0 && d < 100.f) W(sl + SLOT_DUR, 100.f);
    }
}

// Restores any stack that shrank while holding the same item (materials, consumables, ammo boxes).
void Features::KeepItemCounts(addr ch)
{
    for (addr sl : InventorySlots(ch))
    {
        int name = R<int>(sl + SLOT_NAME), amount = R<int>(sl + SLOT_AMOUNT);
        auto it = itemSnap.find(sl);
        if (it != itemSnap.end() && it->second.first == name && amount > 0 && amount < it->second.second) W(sl + SLOT_AMOUNT, it->second.second);
        else itemSnap[sl] = { name, amount };
    }
}

// ---- World ----
void Features::ResolveWorld()
{
    if (clsSky && clsCar) return;
    ULONGLONG now = GetTickCount64();
    if (now - lastWorldResolve < 10000) return;
    lastWorldResolve = now;
    auto c = FindClasses({ "Ultra_Dynamic_Sky_C", "BP_CarMaster_C" });
    if (!clsSky && c.count("Ultra_Dynamic_Sky_C"))
    {
        addr v = c["Ultra_Dynamic_Sky_C"];
        skyTime = Off(v, "Time of Day");
        skyDateCtlSeason = Off(v, "Date Controls UDW Season");
        clsSky = v;
    }
    if (!clsCar && c.count("BP_CarMaster_C"))
    {
        addr v = c["BP_CarMaster_C"];
        carFuel = Off(v, "CurrentFuel"); carFuelMax = Off(v, "MaxFuel");
        carHealth = Off(v, "HealthCurrent"); carHealthMax = Off(v, "HealthMax");
        fnCarOnRepHealth = FindFunction(v, "OnRep_HealthCurrent"); fnCarOnRepFuel = FindFunction(v, "OnRep_CurrentFuel");
        carComp = Off(v, "BP_CarComp");
        clsCar = v;
    }
}

// Free repair: every vehicle within 5 m gets full health and fuel, every fitted part back to 100 % and every empty
// part slot (fan belt, starter, missing tyre...) filled with a new part, all without items. The OnRep notifies refresh
// the car's HUD, damage smoke, health-based speed clamp and wheel/part state, as the game's own code does.
void Features::RepairNearbyCars(Game& g, ProcessEventFn pe)
{
    if (!clsCar) { lastWorldResolve = 0; ResolveWorld(); }
    float me[3];
    if (!clsCar || !g.Loc(g.Char(), me)) { Log("vehicle repair: no vehicle class loaded"); return; }
    std::vector<addr> cars;
    std::unordered_map<addr, bool> isCar;
    ForEachObject([&](addr o) {
        addr c = Cls(o);
        auto it = isCar.find(c);
        bool yes = it != isCar.end() ? it->second : (isCar[c] = Inherits(c, clsCar));
        if (yes && ObjName(o).rfind("Default__", 0) != 0) cars.push_back(o);
        return true;
    });
    int fixed = 0;
    for (addr car : cars)
    {
        float p[3];
        if (!g.Loc(car, p)) continue;
        float dx = p[0] - me[0], dy = p[1] - me[1], dz = p[2] - me[2];
        if (dx * dx + dy * dy + dz * dz > 500.f * 500.f) continue;   // 5 m: only the car next to the player
        float hmax = F(car + carHealthMax), fmax = F(car + carFuelMax);
        alignas(16) uint8_t parms[64] = {};
        if (hmax > 0) { W(car + carHealth, hmax); if (fnCarOnRepHealth) pe((void*)car, (void*)fnCarOnRepHealth, parms); }
        if (fmax > 0) { W(car + carFuel, fmax); if (fnCarOnRepFuel) pe((void*)car, (void*)fnCarOnRepFuel, parms); }
        if (addr comp = carComp >= 0 ? P(car + carComp) : 0) FixCarParts(comp, pe);
        fixed++;
    }
    Log("vehicle repair: %d of %d vehicles within 5 m repaired and refuelled", fixed, (int)cars.size());
}

// Part slots of BP_CarComp_C: struct {FName item row, float durability, float max durability}.
void Features::FixCarParts(addr comp, ProcessEventFn pe)
{
    struct Part { const char* field; const char* row; const char* onRep; };
    static const Part parts[] = {
        { "Battery", "CarBattery", nullptr }, { "starter", "StarterMotor", "OnRep_Starter" },
        { "FuelPump", "FuelPump", nullptr }, { "fanbelt", "fanbelt", "OnRep_FanBelt" },
        { "Tire_FL", "CarTire", "OnRep_Tire_FL" }, { "Tire_FR", "CarTire", "OnRep_Tire_FR" },
        { "Tire_RL", "CarTire", "OnRep_Tire_RL" }, { "Tire_RR", "CarTire", "OnRep_Tire_RR" },
    };
    addr cls = Cls(comp);
    for (const Part& p : parts)
    {
        int off = Off(cls, p.field);
        if (off < 0) continue;
        addr slot = comp + off;
        if (R<int>(slot) == 0)   // empty slot: fit a new part
        {
            int row = FindName(p.row);
            if (row < 0) continue;
            W(slot, row); W(slot + 4, 0);
        }
        float mx = F(slot + 0xC) > 0 ? F(slot + 0xC) : 100.f;
        W(slot + 0xC, mx);
        W(slot + 8, mx);
        if (addr fn = p.onRep ? FindFunction(cls, p.onRep) : 0)
        {
            alignas(16) uint8_t parms[64] = {};
            pe((void*)comp, (void*)fn, parms);
        }
    }
}

// Ultra Dynamic Sky recomputes the height fog density every tick from "Fog Density Clear/Cloudy" and the cloud
// coverage, so the season does not matter while it stays cloudy. Clear Fog zeroes those two parameters and pushes
// density 0 / no volumetric fog through the component's own setters (render state updates); off restores them.
void Features::ClearFog(ProcessEventFn pe, bool on)
{
    ULONGLONG now = GetTickCount64();
    if (now - lastFog < 200 && on) return;
    lastFog = now;
    if (!fogSkyCls && now - lastFogResolve > 5000)
    {
        lastFogResolve = now;
        auto c = FindClasses({ "Ultra_Dynamic_Sky_C", "ExponentialHeightFogComponent" });
        if (c.count("Ultra_Dynamic_Sky_C") && c.count("ExponentialHeightFogComponent"))
        {
            addr fc = c["ExponentialHeightFogComponent"];
            skyFogComp = Off(c["Ultra_Dynamic_Sky_C"], "HeightFog");
            skyFogClear = Off(c["Ultra_Dynamic_Sky_C"], "Fog Density Clear");
            skyFogCloudy = Off(c["Ultra_Dynamic_Sky_C"], "Fog Density Cloudy");
            fcDensity = Off(fc, "FogDensity");
            fcVolumetric = BoolOff(fc, "bEnableVolumetricFog", fcVolumetricMask);
            fnSetFogDensity = FindFunction(fc, "SetFogDensity");
            fnSetVolumetricFog = FindFunction(fc, "SetVolumetricFog");
            if (skyFogComp >= 0 && skyFogClear >= 0 && skyFogCloudy >= 0 && fcDensity >= 0) fogSkyCls = c["Ultra_Dynamic_Sky_C"];
        }
    }
    if (!fogSkyCls) return;
    if (!fogSky || Cls(fogSky) != fogSkyCls) { fogSky = FindInstance(fogSkyCls); fogSaved = false; }
    addr comp = fogSky ? P(fogSky + skyFogComp) : 0;
    if (!comp) return;
    alignas(16) uint8_t parms[16] = {};
    if (on)
    {
        if (!fogSaved)
        {
            fogClearOrig = F(fogSky + skyFogClear); fogCloudyOrig = F(fogSky + skyFogCloudy);
            fogVolumetricOrig = fcVolumetric >= 0 && GetBit(comp + fcVolumetric, fcVolumetricMask);
            fogSaved = true;
        }
        SetF(fogSky + skyFogClear, 0.f);
        SetF(fogSky + skyFogCloudy, 0.f);
        if (fnSetFogDensity && F(comp + fcDensity) > 0.f) { *(float*)parms = 0.f; pe((void*)comp, (void*)fnSetFogDensity, parms); }
        if (fnSetVolumetricFog && fcVolumetric >= 0 && GetBit(comp + fcVolumetric, fcVolumetricMask)) { parms[0] = 0; pe((void*)comp, (void*)fnSetVolumetricFog, parms); }
    }
    else if (fogSaved)   // switched off: the sky's next update brings its own density back
    {
        W(fogSky + skyFogClear, fogClearOrig);
        W(fogSky + skyFogCloudy, fogCloudyOrig);
        if (fnSetVolumetricFog && fogVolumetricOrig) { parms[0] = 1; pe((void*)comp, (void*)fnSetVolumetricFog, parms); }
        fogSaved = false;
    }
}

void Features::HoldTimeOfDay(float hhmm)
{
    ResolveWorld();
    if (!clsSky) return;
    if (!sky || Cls(sky) != clsSky) sky = FindInstance(clsSky);
    if (sky && fabsf(F(sky + skyTime) - hhmm) > 0.5f) W(sky + skyTime, hhmm);
}

void Features::MaintainVehicle(Game& g)
{
    ResolveWorld();
    addr car = P(g.PC() + g.pcPawn);
    if (!clsCar || !car || !Inherits(Cls(car), clsCar)) return;
    float fmax = F(car + carFuelMax), hmax = F(car + carHealthMax);
    if (fmax > 0 && F(car + carFuel) < fmax) W(car + carFuel, fmax);
    if (hmax > 0 && F(car + carHealth) < hmax) W(car + carHealth, hmax);
}

// UDS_Season: 0 Spring, 1 Summer, 2 Autumn, 3 Winter. Written to the game state, the weather and the level script.
void Features::ApplySeason(int season)
{
    if (!clsGameState || !clsUdw || !clsLevelScript)
    {
        auto c = FindClasses({ "BP_GameStateBase_C", "Ultra_Dynamic_Weather_C", "LevelScriptActor" });
        if (!clsGameState && c.count("BP_GameStateBase_C")) { gsSeason = Off(c["BP_GameStateBase_C"], "Season"); clsGameState = c["BP_GameStateBase_C"]; }
        if (!clsUdw && c.count("Ultra_Dynamic_Weather_C"))
        {
            addr v = c["Ultra_Dynamic_Weather_C"];
            udwSeason = Off(v, "Season");
            for (const char* n : { "Rain / Snow", "Current Rain / Snow", "Global Rain / Snow", "New Rain / Snow", "Current Snow Percentage",
                                   "Global Snow Percentage", "Material Snow Coverage", "Current Material Snow Coverage", "Global Material Snow Coverage" })
                if (int o = Off(v, n); o >= 0) udwSnowOffs.push_back(o);
            clsUdw = v;
        }
        if (!clsLevelScript && c.count("LevelScriptActor"))   // per-map level script keeps its own "Seasons" counter
            if (addr ls = FindInstanceInheriting(c["LevelScriptActor"], "Seasons")) { clsLevelScript = Cls(ls); lsSeasons = Off(clsLevelScript, "Seasons"); }
    }
    uint8_t sb = (uint8_t)season;
    if (addr gs = clsGameState ? FindInstance(clsGameState) : 0) W(gs + gsSeason, sb);
    if (addr ls = clsLevelScript ? FindInstance(clsLevelScript) : 0) W(ls + lsSeasons, season);
    // Stop the sky's calendar from pushing its own season back onto the weather at the next day change.
    ResolveWorld();
    if (clsSky && skyDateCtlSeason >= 0)
    {
        if (!sky || Cls(sky) != clsSky) sky = FindInstance(clsSky);
        if (sky) W<uint8_t>(sky + skyDateCtlSeason, 0);
    }
    if (addr udw = clsUdw ? FindInstance(clsUdw) : 0)
    {
        W(udw + udwSeason, sb);
        float snow = season == 3 ? 1.f : 0.f;   // winter brings snow; other seasons melt it immediately
        for (int o : udwSnowOffs) W(udw + o, snow);
    }
}

// UI_HMZQuest_C.CalculateFreeTrade only enables the trade button when something is both given AND taken, and when
// PlayerValue >= TraderValue. Two same-size bytecode patches swap a local-variable FField pointer so the button only
// needs "something taken"; prices are also zeroed as a fallback. The server side does no value check.
void Features::ResolveTrade()
{
    ULONGLONG now = GetTickCount64();
    if (clsTradeUi || now - lastTradeResolve < 5000) return;
    lastTradeResolve = now;
    auto c = FindClasses({ "UI_HMZQuest_C" });
    if (!c.count("UI_HMZQuest_C")) return;
    addr v = c["UI_HMZQuest_C"];
    trDiscount = Off(v, "Trade_Discount"); trValueMult = Off(v, "Trade Value Multiplier"); trPlayerCost = Off(v, "Trade_PlayerCost");
    clsTradeUi = v;
    addr fn = FindFunction(v, "CalculateFreeTrade");
    if (!fn) return;
    addr both = Field(fn, "CallFunc_BooleanAND_ReturnValue");               // give && take
    addr ge = Field(fn, "CallFunc_GreaterEqual_IntInt_ReturnValue");        // PlayerValue >= TraderValue
    addr takeOnly = Field(fn, "CallFunc_Array_IsValidIndex_ReturnValue_5"); // take not empty
    addr script = P(fn + 0x60);
    int n = R<int>(fn + 0x68);
    if (!both || !ge || !takeOnly || !script || n <= 0 || n > 1000000) return;
    std::vector<uint8_t> sc(n);
    if (!Read(script, sc.data(), n)) return;
    std::vector<Patch> r;
    for (int i = 0; i + 10 <= n; i++)
    {
        addr p = *(addr*)&sc[i + 1];
        // EX_JumpIfNot(0x07) <u32> EX_LocalVariable(0x00) <both>
        if (p == both && sc[i] == 0x00 && i >= 5 && sc[i - 5] == 0x07) r.push_back({ script + i + 1, both, takeOnly });
        // ...SetIsEnabled( EX_LocalVariable(0x00) <ge> EX_EndFunctionParms(0x16) )
        if (p == ge && sc[i] == 0x00 && sc[i + 9] == 0x16) r.push_back({ script + i + 1, ge, takeOnly });
    }
    if (r.size() == 2) tradePatches = r;   // only patch when both sites match exactly
    freeTradePatched = tradePatches.size() == 2;
}

void Features::SetTradePatch(bool on)
{
    for (const Patch& p : tradePatches)
    {
        addr want = on ? p.patched : p.orig;
        if (P(p.at) != want) W(p.at, want);
    }
}

void Features::ApplyFreeTrade()
{
    ResolveTrade();
    if (!clsTradeUi) return;
    SetTradePatch(true);
    ULONGLONG now = GetTickCount64();
    if (now - lastTradeScan > 1000) { tradeUis = FindInstances(clsTradeUi); lastTradeScan = now; }
    for (addr w : tradeUis)
    {
        if (Cls(w) != clsTradeUi) continue;
        SetF(w + trDiscount, 0.f);
        SetF(w + trValueMult, 0.f);
        if (F(w + trPlayerCost) < 100000.f) W(w + trPlayerCost, 100000.f);
    }
}

// ---- Invisibility: native AI perception radius (ZeekPawn / NativeAnimal / NativeHumanNPC) ----
void Features::BlindHostiles(Game& g, addr ch)
{
    if (anRadius < 0 && g.clsNativeAnimal) { anRadius = Off(g.clsNativeAnimal, "PerceptionRadius"); anLose = Off(g.clsNativeAnimal, "PerceptionLoseRadius"); }
    if (hnRadius < 0 && g.clsNativeHuman) { hnRadius = Off(g.clsNativeHuman, "PerceptionRadius"); hnLose = Off(g.clsNativeHuman, "PerceptionLoseRadius"); }
    for (const auto& t : g.Targets())
    {
        int r = -1, l = -1;
        if (t.kind == KZombie) { r = zRadius; l = zLose; }
        else if (t.kind == KPredator) { r = anRadius; l = anLose; }
        else if (t.kind == KHuman) { r = hnRadius; l = hnLose; }
        if (r < 0) continue;
        float cur = F(t.actor + r);
        if (cur <= 0) continue;
        if (!sightOrig.count(t.actor)) sightOrig[t.actor] = { Cls(t.actor), r, l, cur, F(t.actor + l) };
        W(t.actor + r, 0.f);
        W(t.actor + l, 0.f);
    }
    if (!noiseSaved) { noiseOrig[0] = F(ch + chSprintNoise); noiseOrig[1] = F(ch + chJogNoise); noiseSaved = true; }
    SetF(ch + chSprintNoise, 0.f);
    SetF(ch + chJogNoise, 0.f);
}

void Features::RestoreSight(addr ch)
{
    for (auto& [actor, o] : sightOrig)
    {
        if (Cls(actor) != o.cls) continue;   // actor gone / memory reused
        W(actor + o.radiusOff, o.radius);
        W(actor + o.loseOff, o.lose);
    }
    sightOrig.clear();
    if (noiseSaved && ch) { W(ch + chSprintNoise, noiseOrig[0]); W(ch + chJogNoise, noiseOrig[1]); }
    noiseSaved = false;
}
