#include "game.h"
#include <cmath>
#include <algorithm>

using namespace ue;

const char* const KindName[KCount] = { "Zombie", "Predator", "Dog", "Bandit" };
static const float HeadZ[KCount] = { 60.f, 25.f, 25.f, 60.f };

// Not reflected; verified for this UE4.27 build (same values as the external trainer).
static const int SC_COMPTOWORLD = 0x1C0, SK_SPACEBASES = 0x4B0, SM_BONEINFO = 0x1D0, BONEINFO_STRIDE = 12;
static const int LEVEL_ACTORS = 0x98;

static bool Bit(addr a, uint8_t mask) { return (R<uint8_t>(a) & mask) != 0; }

bool Game::Attach()
{
    auto c = FindClasses({ "BP_HmzPlayerController_C", "BP_CharacterBase_C", "Controller", "ZeekPawn", "BP_PawnZombie_C",
                           "Actor", "SceneComponent", "PlayerController", "PlayerCameraManager", "SkinnedMeshComponent", "World" });
    if (c.size() < 11) return false;
    clsPC = c["BP_HmzPlayerController_C"]; clsChar = c["BP_CharacterBase_C"];
    clsZeek = c["ZeekPawn"]; clsZombieBP = c["BP_PawnZombie_C"];
    pcPawn = Off(c["Controller"], "Pawn");
    pcControlRot = Off(c["Controller"], "ControlRotation");
    pcCam = Off(c["PlayerController"], "PlayerCameraManager");
    camPov = Off(c["PlayerCameraManager"], "CameraCachePrivate") + 0x10;   // FCameraCacheEntry.POV
    acRoot = Off(c["Actor"], "RootComponent");
    scLoc = Off(c["SceneComponent"], "RelativeLocation");
    skMesh = Off(c["SkinnedMeshComponent"], "SkeletalMesh");
    int nd = Off(c["World"], "NetDriver");
    if (nd >= 0) worldNetDriver = nd;
    chSettingsMenu = BoolOff(clsChar, "SettingsMenuOpen", chSettingsMenuMask);
    zDead = BoolOff(clsZeek, "bZeekDead", zDeadMask);
    zHealth = Off(clsZombieBP, "health");
    pcObjOffsets = ObjectPropOffsets(clsPC);
    attached = pcPawn >= 0 && pcCam >= 0 && acRoot >= 0 && scLoc >= 0;
    return attached;
}

addr Game::Character()
{
    auto isChar = [&](addr o) { return o && Inherits(Cls(o), clsChar); };
    if (!pc || Cls(pc) != clsPC)
    {
        pc = character = 0;
        ULONGLONG now = GetTickCount64();
        if (now - lastPcScan < 2000) return 0;
        lastPcScan = now;
        pc = FindInstance(clsPC);
        if (!pc) return 0;
    }
    addr pawn = P(pc + pcPawn);
    if (isChar(pawn)) return character = pawn;
    if (isChar(character)) return character;      // driving: the pawn is the vehicle
    for (int off : pcObjOffsets)
        if (isChar(P(pc + off))) return character = P(pc + off);
    return 0;
}

bool Game::PauseMenuOpen()
{
    return character && chSettingsMenu >= 0 && Bit(character + chSettingsMenu, chSettingsMenuMask);
}

void Game::Tick()
{
    inWorld = Character() != 0;
    addr level = pc ? Outer(pc) : 0;
    addr world = level ? Outer(level) : 0;
    singleplayer = world && P(world + worldNetDriver) == 0;
    if (!inWorld) { targets.clear(); return; }
    ULONGLONG now = GetTickCount64();
    if (now - lastTargets >= 200) { lastTargets = now; RefreshTargets(); }
}

// ---- Hostile classes (blueprints only exist once something of that type has spawned) ----
void Game::ResolveHostileClasses()
{
    if (clsPredator && clsGDog && clsGDogCompanion && clsKaiHuman && clsQuestNpc) return;
    ULONGLONG now = GetTickCount64();
    if (now - lastHostileResolve < 10000) return;
    lastHostileResolve = now;
    auto c = FindClasses({ "NativeAnimal", "BP_PredatorMaster_C", "BP_GDog_C", "BP_GDog_Companion_C", "NativeHumanNPC", "BP_KaiHumanAI_Base_C", "BP_HumanQuest_Base_C" });
    if (!clsQuestNpc && c.count("BP_HumanQuest_Base_C")) clsQuestNpc = c["BP_HumanQuest_Base_C"];
    if (!clsNativeAnimal && c.count("NativeAnimal")) clsNativeAnimal = c["NativeAnimal"];
    if (!clsNativeHuman && c.count("NativeHumanNPC")) clsNativeHuman = c["NativeHumanNPC"];
    if (!clsPredator && c.count("BP_PredatorMaster_C") && c.count("NativeAnimal"))
    {
        prDead = BoolOff(c["NativeAnimal"], "bAnimalDead", prDeadMask);
        prHealth = Off(c["BP_PredatorMaster_C"], "health");
        clsPredator = c["BP_PredatorMaster_C"];
    }
    if (!clsGDog && c.count("BP_GDog_C"))
    {
        addr v = c["BP_GDog_C"];
        dgDead = BoolOff(v, "Dead", dgDeadMask);
        dgHealth = Off(v, "health");
        dgHostile = BoolOff(v, "Hostile?", dgHostileMask);
        dgMaxHealth = Off(v, "MaxHealth");
        clsGDog = v;
    }
    if (!clsGDogCompanion && c.count("BP_GDog_Companion_C")) clsGDogCompanion = c["BP_GDog_Companion_C"];
    if (!clsKaiHuman && c.count("BP_KaiHumanAI_Base_C") && c.count("NativeHumanNPC"))
    {
        addr v = c["BP_KaiHumanAI_Base_C"];
        huHostile = BoolOff(c["NativeHumanNPC"], "bHostileNPC", huHostileMask);
        huAlive = BoolOff(v, "IsAlive", huAliveMask);
        huFriendly = BoolOff(v, "PlayerFriendly", huFriendlyMask);
        // Bandits keep health in NativeHumanNPC.NPCData.health, a Vector2D (current and max, smaller = current).
        if (addr npcData = Field(c["NativeHumanNPC"], "NPCData"))
            if (int inner = Off(P(npcData + 0x78), "health"); inner >= 0) huHealth = R<int>(npcData + 0x4C) + inner;
        clsKaiHuman = v;
    }
    classKind.clear();   // re-classify now that more classes are known
}

int Game::Classify(addr cls)
{
    auto it = classKind.find(cls);
    if (it != classKind.end()) return it->second;
    int k = -1;
    if (clsQuestNpc && Inherits(cls, clsQuestNpc)) k = -1;   // traders / quest givers / recruits: never a target
    else if (Inherits(cls, clsZeek)) k = KZombie;
    else if (clsPredator && Inherits(cls, clsPredator)) k = KPredator;
    else if (clsGDog && Inherits(cls, clsGDog) && !(clsGDogCompanion && Inherits(cls, clsGDogCompanion))) k = KDog;
    else if (clsKaiHuman && Inherits(cls, clsKaiHuman)) k = KHuman;
    classKind[cls] = k;
    return k;
}

int Game::MeshOffset(addr cls)
{
    auto it = meshOff.find(cls);
    if (it != meshOff.end()) return it->second;
    int off = Off(cls, "ZeekMesh");
    if (off < 0) off = Off(cls, "Mesh");
    return meshOff[cls] = off;
}

// Best aim bone of a skeletal mesh by name: head > *_head > *head* > neck > spine_03 > spine.
int Game::AimBone(addr sm)
{
    auto it = aimBone.find(sm);
    if (it != aimBone.end()) return it->second;
    addr p = P(sm + SM_BONEINFO);
    int n = R<int>(sm + SM_BONEINFO + 8), best = -1, bestRank = 99;
    for (int i = 0; p && i < n && i < 1000; i++)
    {
        std::string b = FName(R<int>(p + (addr)i * BONEINFO_STRIDE));
        std::transform(b.begin(), b.end(), b.begin(), ::tolower);
        auto ends = [&](const char* s) { size_t l = strlen(s); return b.size() >= l && b.compare(b.size() - l, l, s) == 0; };
        int rank = b == "head" ? 0 : ends("_head") || ends(" head") ? 1 : b.find("head") != std::string::npos ? 2
                 : b.find("neck") != std::string::npos ? 3 : b.find("spine_03") != std::string::npos || b.find("spine3") != std::string::npos ? 4
                 : b.find("spine") != std::string::npos ? 5 : 99;
        if (rank < bestRank) { bestRank = rank; best = i; }
    }
    return aimBone[sm] = best;
}

void Game::RefreshTargets()
{
    ResolveHostileClasses();
    addr level = Outer(pc);
    addr arr = P(level + LEVEL_ACTORS);
    int n = R<int>(level + LEVEL_ACTORS + 8);
    targets.clear();
    if (hpMax.size() > 4000) hpMax.clear();   // actors come and go; start over now and then
    if (!arr || n <= 0 || n > 500000) return;
    std::vector<addr> actors(n);
    if (!Read(arr, actors.data(), n * sizeof(addr))) return;
    for (addr a : actors)
    {
        if (!a) continue;
        addr cls = Cls(a);
        int k = Classify(cls);
        if (k < 0) continue;
        Target t{ a, k, MeshOffset(cls) };
        if (t.meshOff >= 0)
        {
            addr sm = P(P(a + t.meshOff) + skMesh);
            if (sm) AimBone(sm);
        }
        targets.push_back(t);
    }
}

bool Game::HostileAlive(const Target& t)
{
    addr a = t.actor;
    if (!Cls(a)) return false;
    switch (t.kind)
    {
    case KZombie:
        if (Bit(a + zDead, zDeadMask)) return false;
        return !Inherits(Cls(a), clsZombieBP) || R<float>(a + zHealth) > 0.f;
    case KPredator:
        return !Bit(a + prDead, prDeadMask) && R<float>(a + prHealth) > 0.f;
    case KDog:
        return Bit(a + dgHostile, dgHostileMask) && !Bit(a + dgDead, dgDeadMask) && R<float>(a + dgHealth) > 0.f;
    case KHuman:
        return Bit(a + huAlive, huAliveMask) && Bit(a + huHostile, huHostileMask) && !Bit(a + huFriendly, huFriendlyMask);
    }
    return false;
}

float Game::Health(const Target& t, float& maxOut)
{
    addr a = t.actor;
    maxOut = -1;
    switch (t.kind)
    {
    case KZombie: return zHealth >= 0 && Inherits(Cls(a), clsZombieBP) ? R<float>(a + zHealth) : -1;
    case KPredator: return prHealth >= 0 ? R<float>(a + prHealth) : -1;
    case KDog:
        if (dgMaxHealth >= 0) maxOut = R<float>(a + dgMaxHealth);
        return dgHealth >= 0 ? R<float>(a + dgHealth) : -1;
    case KHuman:
    {
        if (huHealth < 0) return -1;
        float x = R<float>(a + huHealth), y = R<float>(a + huHealth + 4);
        if (x <= 0 && y <= 0) return -1;
        maxOut = max(x, y);
        return min(x, y) > 0 ? min(x, y) : max(x, y);
    }
    }
    return -1;
}

bool Game::Loc(addr actor, float out[3])
{
    addr root = P(actor + acRoot);
    return root && Read(root + scLoc, out, 12);
}

// Bone position = ComponentToWorld * ComponentSpaceTransforms[bone].Translation.
bool Game::HeadBone(const Target& t, float out[3])
{
    if (t.meshOff < 0) return false;
    addr mc = P(t.actor + t.meshOff);
    addr sm = mc ? P(mc + skMesh) : 0;
    if (!sm) return false;
    auto it = aimBone.find(sm);
    if (it == aimBone.end() || it->second < 0) return false;
    int bone = it->second;
    addr arr = P(mc + SK_SPACEBASES);
    if (!arr || R<int>(mc + SK_SPACEBASES + 8) <= bone) return false;
    float b[12], c[12];   // FTransform: Rotation(4) Translation(3)+pad Scale3D(3)+pad
    if (!Read(arr + (addr)bone * 48, b, 48) || !Read(mc + SC_COMPTOWORLD, c, 48)) return false;
    double bx = b[4] * c[8], by = b[5] * c[9], bz = b[6] * c[10];
    double qx = c[0], qy = c[1], qz = c[2], qw = c[3];
    double cx = qy * bz - qz * by, cy = qz * bx - qx * bz, cz = qx * by - qy * bx;      // v' = v + 2w(q×v) + 2q×(q×v)
    double cx2 = qy * cz - qz * cy, cy2 = qz * cx - qx * cz, cz2 = qx * cy - qy * cx;
    out[0] = (float)(bx + 2 * (qw * cx + cx2) + c[4]);
    out[1] = (float)(by + 2 * (qw * cy + cy2) + c[5]);
    out[2] = (float)(bz + 2 * (qw * cz + cz2) + c[6]);
    return true;
}

bool Game::AimPoint(const Target& t, const float pos[3], float out[3])
{
    if (HeadBone(t, out) && fabsf(out[0] - pos[0]) + fabsf(out[1] - pos[1]) + fabsf(out[2] - pos[2]) < 500.f) return true;
    memcpy(out, pos, 12);
    out[2] += HeadZ[t.kind];
    return false;
}

bool Game::WorldToScreen(const Camera& c, const float p[3], float w, float h, float& sx, float& sy)
{
    const double d2r = 3.14159265358979 / 180;
    double pi = c.rot[0] * d2r, yw = c.rot[1] * d2r;
    double dx = p[0] - c.loc[0], dy = p[1] - c.loc[1], dz = p[2] - c.loc[2];
    double fx = cos(pi) * cos(yw), fy = cos(pi) * sin(yw), fz = sin(pi);
    double rx = -sin(yw), ry = cos(yw);
    double ux = -sin(pi) * cos(yw), uy = -sin(pi) * sin(yw), uz = cos(pi);
    double z = dx * fx + dy * fy + dz * fz;
    if (z < 1) return false;
    double k = (w / 2.0) / tan(c.fov * d2r / 2);
    sx = (float)(w / 2.0 + (dx * rx + dy * ry) * k / z);
    sy = (float)(h / 2.0 - (dx * ux + dy * uy + dz * uz) * k / z);
    return sx >= 0 && sy >= 0 && sx < w && sy < h;
}

void Game::Frame(float w, float h, float range)
{
    enemies.clear();
    camOk = false;
    if (!inWorld) return;
    addr mgr = P(pc + pcCam);
    camOk = mgr && Read(mgr + camPov, &cam, sizeof cam) && cam.fov > 5 && cam.fov < 170;
    if (!camOk) return;
    // In a vehicle the character is attached to its seat (RelativeLocation is seat-relative), so the possessed pawn
    // (the vehicle) gives the real world position.
    addr pawn = P(pc + pcPawn);
    if (!(pawn && pawn != character && Loc(pawn, me)) && !Loc(character, me)) memcpy(me, cam.loc, sizeof me);
    // Same source as the game's own compass (C_Manager-Compass: ControlRotation.Yaw / 360, no offset).
    float yaw = pcControlRot >= 0 ? R<float>(pc + pcControlRot + 4) : cam.rot[1];
    heading = fmodf(fmodf(yaw, 360.f) + 360.f, 360.f);
    const double d2r = 3.14159265358979 / 180;
    double yw = cam.rot[1] * d2r;
    for (const Target& t : targets)
    {
        if (!HostileAlive(t)) continue;
        Enemy e{};
        e.kind = t.kind;
        if (!Loc(t.actor, e.pos)) continue;
        float dx = e.pos[0] - me[0], dy = e.pos[1] - me[1], dz = e.pos[2] - me[2];
        e.dist = sqrtf(dx * dx + dy * dy + dz * dz) / 100.f;
        if (e.dist > range) continue;
        AimPoint(t, e.pos, e.head);
        float realMax;
        e.hp = Health(t, realMax);
        if (e.hp >= 0)
        {
            float& mx = hpMax[t.actor];
            if (e.hp > mx) mx = e.hp;   // zombies and animals spawn at full health
            if (realMax > mx) mx = realMax;
            e.hpFrac = mx > 0 ? e.hp / mx : -1;
        }
        e.onScreen = WorldToScreen(cam, e.head, w, h, e.sx, e.sy);
        e.fwd = (float)(dx * cos(yw) + dy * sin(yw)) / 100.f;
        e.right = (float)(-dx * sin(yw) + dy * cos(yw)) / 100.f;
        enemies.push_back(e);
    }
    std::sort(enemies.begin(), enemies.end(), [](const Enemy& a, const Enemy& b) { return a.dist < b.dist; });
}
