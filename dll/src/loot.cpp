#include "loot.h"
#include <algorithm>
#include <cmath>
#include <cctype>

using namespace ue;

static const int SLOT_STRIDE = 0x40, SLOT_NAME = 0x08, SLOT_AMOUNT = 0x10;   // S_Slots (same as the player inventory)
static const int LEVEL_ACTORS = 0x98;

std::string Loot::Pretty(const std::string& raw)
{
    std::string s = raw;
    auto cut = [&](const char* pre, const char* suf) {
        if (pre && s.rfind(pre, 0) == 0) s = s.substr(strlen(pre));
        size_t l = suf ? strlen(suf) : 0;
        if (suf && s.size() > l && s.compare(s.size() - l, l, suf) == 0) s.resize(s.size() - l);
    };
    cut(nullptr, "_C");
    cut("BP_", nullptr);
    cut(nullptr, "Container");
    cut(nullptr, "_");
    if (s.rfind("AbanVeh_", 0) == 0) s = "Wreck " + s.substr(8);
    if (s.rfind("Container", 0) == 0 && s.size() > 9) s = s.substr(9);
    std::string out;
    for (size_t i = 0; i < s.size(); i++)   // split CamelCase and underscores into words
    {
        char c = s[i];
        if (c == '_') { if (!out.empty() && out.back() != ' ') out += ' '; continue; }
        bool boundary = i > 0 && isupper((unsigned char)c) && (islower((unsigned char)s[i - 1]) ||
                        (i + 1 < s.size() && islower((unsigned char)s[i + 1]) && isupper((unsigned char)s[i - 1])));
        if (boundary && !out.empty() && out.back() != ' ') out += ' ';
        out += c;
    }
    return out.empty() ? raw : out;
}

bool Loot::Resolve()
{
    if (resolved && clsQuestNpc) return true;
    ULONGLONG now = GetTickCount64();
    if (now - lastResolve < 5000) return resolved;
    lastResolve = now;
    auto c = FindClasses({ "Pickup_Master_C", "BP_MasterContainer_C", "BP_CarMaster_C", "Inventory_Component_C", "BP_HumanQuest_Base_C" });
    if (!clsQuestNpc && c.count("BP_HumanQuest_Base_C"))   // traders only load near settlements
    {
        clsQuestNpc = c["BP_HumanQuest_Base_C"];
        qnIsTrader = BoolOff(clsQuestNpc, "IsTrader?", qnIsTraderMask);
    }
    if (!clsPickup && c.count("Pickup_Master_C")) { clsPickup = c["Pickup_Master_C"]; pkItem = Off(clsPickup, "Item"); }
    if (!clsContainer && c.count("BP_MasterContainer_C"))
    {
        clsContainer = c["BP_MasterContainer_C"];
        ctInv = Off(clsContainer, "Inventory_Compoent");   // (sic)
        ctLooted = BoolOff(clsContainer, "RandomLootExecuted?", ctLootedMask);
    }
    if (invSlots < 0 && c.count("Inventory_Component_C")) invSlots = Off(c["Inventory_Component_C"], "inventory");
    if (!clsCar && c.count("BP_CarMaster_C"))
    {
        clsCar = c["BP_CarMaster_C"];
        carHealth = Off(clsCar, "HealthCurrent"); carHealthMax = Off(clsCar, "HealthMax");
        carFuel = Off(clsCar, "CurrentFuel"); carFuelMax = Off(clsCar, "MaxFuel");
    }
    resolved = clsPickup && clsContainer && clsCar && invSlots >= 0;
    kindCache.clear();
    return resolved;
}

int Loot::KindOf(addr cls)
{
    auto it = kindCache.find(cls);
    if (it != kindCache.end()) return it->second;
    int k = -1;
    if (clsPickup && Inherits(cls, clsPickup)) k = LGround;
    else if (clsContainer && Inherits(cls, clsContainer)) k = LContainer;
    else if (clsCar && Inherits(cls, clsCar)) k = LVehicle;
    else if (clsQuestNpc && Inherits(cls, clsQuestNpc)) k = LTrader;
    return kindCache[cls] = k;
}

// Once a second: which actors in the level are loot / vehicles (classification is cached per class).
void Loot::Rescan(Game& g)
{
    addr level = Outer(g.PC());
    addr arr = P(level + LEVEL_ACTORS);
    int n = R<int>(level + LEVEL_ACTORS + 8);
    tracked.clear();
    if (!arr || n <= 0 || n > 500000) return;
    std::vector<addr> actors(n);
    if (!Read(arr, actors.data(), n * sizeof(addr))) return;
    for (addr a : actors)
    {
        if (!a) continue;
        addr cls = Cls(a);
        int k = KindOf(cls);
        if (k < 0) continue;
        auto lc = labelCache.find(cls);
        if (lc == labelCache.end())
        {
            std::string raw = ObjName(cls), label = Pretty(raw);
            if (k == LTrader)   // "BP_QuestTrader_Weapons_C" -> "Trader Weapons", other quest NPCs keep a short name
            {
                if (raw.rfind("BP_QuestTrader_", 0) == 0) label = "Trader " + Pretty(raw.substr(15));
                else if (raw.find("Recruit") != std::string::npos) label = "Recruit NPC";
                else label = "Quest NPC";
            }
            lc = labelCache.emplace(cls, label).first;
        }
        tracked.push_back({ a, k, lc->second });
    }
}

void Loot::Frame(Game& g, float w, float h, float lootRange, float vehicleRange, bool wantLoot, bool wantVehicles, bool wantTraders)
{
    views.clear();
    if (!g.inWorld || !g.camOk || !(wantLoot || wantVehicles || wantTraders) || !Resolve()) return;
    ULONGLONG now = GetTickCount64();
    if (now - lastScan >= 1000) { lastScan = now; Rescan(g); }

    for (const Tracked& t : tracked)
    {
        bool veh = t.kind == LVehicle || t.kind == LTrader;   // both use the vehicle / trader range
        if (t.kind == LVehicle ? !wantVehicles : t.kind == LTrader ? !wantTraders : !wantLoot) continue;
        LootView v{};
        v.kind = t.kind;
        if (Cls(t.actor) == 0 || !g.Loc(t.actor, v.pos)) continue;
        float dx = v.pos[0] - g.me[0], dy = v.pos[1] - g.me[1], dz = v.pos[2] - g.me[2];
        v.dist = sqrtf(dx * dx + dy * dy + dz * dz) / 100.f;
        if (v.dist > (veh ? vehicleRange : lootRange)) continue;

        if (t.kind == LGround)
        {
            addr slot = t.actor + pkItem;
            int amount = R<int>(slot + SLOT_AMOUNT);
            std::string name = FName(R<int>(slot + SLOT_NAME));
            if (name.empty() || name == "None") continue;
            v.label = Pretty(name);
            v.items.push_back({ v.label, max(amount, 1) });
        }
        else if (t.kind == LContainer)
        {
            v.label = t.label;
            v.searched = ctLooted >= 0 && (R<uint8_t>(t.actor + ctLooted) & ctLootedMask);
            addr inv = P(t.actor + ctInv);
            addr data = inv ? P(inv + invSlots) : 0;
            int count = inv ? R<int>(inv + invSlots + 8) : 0;
            for (int i = 0; data && i < count && i < 64; i++)
            {
                addr slot = data + (addr)i * SLOT_STRIDE;
                int amount = R<int>(slot + SLOT_AMOUNT);
                std::string name = FName(R<int>(slot + SLOT_NAME));
                if (amount > 0 && !name.empty() && name != "None") v.items.push_back({ Pretty(name), amount });
            }
            if (!v.items.empty()) v.searched = true;
        }
        else if (t.kind == LTrader)
        {
            v.label = t.label;
            if (qnIsTrader >= 0 && (R<uint8_t>(t.actor + qnIsTrader) & qnIsTraderMask) && v.label == "Quest NPC") v.label = "Trader";
        }
        else
        {
            v.label = t.label;
            float hm = R<float>(t.actor + carHealthMax), fm = R<float>(t.actor + carFuelMax);
            v.hp = hm > 0 ? R<float>(t.actor + carHealth) / hm : 0;
            v.fuel = fm > 0 ? R<float>(t.actor + carFuel) / fm : 0;
        }
        float lift[3] = { v.pos[0], v.pos[1], v.pos[2] + (veh ? 120.f : 20.f) };
        v.onScreen = Game::WorldToScreen(g.cam, lift, w, h, v.sx, v.sy);
        views.push_back(std::move(v));
    }
    std::sort(views.begin(), views.end(), [](const LootView& a, const LootView& b) { return a.dist < b.dist; });
}
