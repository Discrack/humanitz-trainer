// HumanitZ game state: local player, camera, hostile actors. Runs on the render thread (Present hook).
#pragma once
#include "ue.h"

enum Kind { KZombie, KPredator, KDog, KHuman, KCount };
extern const char* const KindName[KCount];

struct Camera { float loc[3], rot[3], fov; };     // FMinimalViewInfo prefix (Location, Rotation, FOV)

struct Enemy
{
    int kind;
    float dist;          // metres from the player
    float pos[3], head[3];
    bool onScreen;
    float sx, sy;        // head screen position (valid when onScreen)
    float right, fwd;    // direction from the camera in camera space (for arrows / radar)
    float hp = -1, hpFrac = -1;   // current health and 0..1 of the highest seen (-1: unknown for this kind)
};

class Game
{
public:
    bool Attach();                      // resolve classes and offsets; false until the game has loaded them
    void Tick();                        // find player, refresh actor list (cheap; call every frame)
    void Frame(float w, float h, float range);  // rebuild `enemies` for this frame

    bool attached = false;
    bool inWorld = false;               // a player character exists
    bool singleplayer = false;          // world has no NetDriver (standalone)
    bool camOk = false;
    Camera cam{};
    float me[3]{};
    float heading = 0;                  // control rotation yaw, 0..360 (0 = north, 90 = east, like the game's compass)
    std::vector<Enemy> enemies;

    static bool WorldToScreen(const Camera& c, const float p[3], float w, float h, float& sx, float& sy);

    // ---- Shared with features.cpp ----
    struct Target { ue::addr actor; int kind; int meshOff; };

    bool Loc(ue::addr actor, float out[3]);
    bool AimPoint(const Target& t, const float pos[3], float out[3]);   // head bone, or fixed height above the capsule
    bool HostileAlive(const Target& t);
    bool PauseMenuOpen();   // the game's Esc menu (BP_CharacterBase_C.SettingsMenuOpen)
    ue::addr PC() const { return pc; }
    ue::addr Char() const { return character; }
    const std::vector<Target>& Targets() const { return targets; }
    int pcPawn = -1, pcCam = -1, camPov = -1, acRoot = -1, scLoc = -1;
    ue::addr clsZeek = 0, clsNativeAnimal = 0, clsNativeHuman = 0;

private:
    bool HeadBone(const Target& t, float out[3]);
    float Health(const Target& t, float& maxOut);   // -1 if this kind has no readable health; maxOut -1 if unknown
    ue::addr Character();
    void ResolveHostileClasses();
    int Classify(ue::addr cls);
    int MeshOffset(ue::addr cls);
    int AimBone(ue::addr skeletalMesh);
    void RefreshTargets();

    ue::addr clsPC = 0, clsChar = 0, clsZombieBP = 0;
    ue::addr clsPredator = 0, clsGDog = 0, clsGDogCompanion = 0, clsKaiHuman = 0, clsQuestNpc = 0;
    ue::addr pc = 0, character = 0;
    std::vector<int> pcObjOffsets;
    int pcControlRot = -1;
    int skMesh = -1, worldNetDriver = 0x38, chSettingsMenu = -1;
    uint8_t chSettingsMenuMask = 0;
    int zDead = -1, zHealth = -1, prDead = -1, prHealth = -1, dgDead = -1, dgHealth = -1, dgHostile = -1;
    int huHostile = -1, huAlive = -1, huFriendly = -1, huHealth = -1, dgMaxHealth = -1;
    std::unordered_map<ue::addr, float> hpMax;   // actor -> highest health seen (spawn health)
    uint8_t zDeadMask = 0, prDeadMask = 0, dgDeadMask = 0, dgHostileMask = 0, huHostileMask = 0, huAliveMask = 0, huFriendlyMask = 0;

    ULONGLONG lastPcScan = 0, lastTargets = 0, lastHostileResolve = 0;
    std::vector<Target> targets;
    std::unordered_map<ue::addr, int> classKind, meshOff, aimBone;
};
