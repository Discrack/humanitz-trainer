// HZInternal: in-game menu with the trainer's cheats, head-dot ESP, enemies-near panel, off-screen arrows and radar.
// Hooks IDXGISwapChain::Present (DX11) and draws with Dear ImGui. Everything is disabled outside single-player.
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <cstdio>
#include <cmath>
#include <atomic>
#include <MinHook.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>
#include "game.h"
#include "features.h"
#include "loot.h"
#include <string>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static HMODULE g_module;
static Game g_game;
static Features g_feat;
static Loot g_loot;
static Settings& S = g_feat.s;
static std::atomic<bool> g_unload{ false };
static std::atomic<bool> g_unloadRequested{ false };

// Called by HZInject (CreateRemoteThread) before loading a newer build: the next frame unloads exactly like End.
extern "C" __declspec(dllexport) DWORD WINAPI RequestUnload(LPVOID)
{
    g_unloadRequested = true;
    return 0;
}
static bool g_menuManual;      // toggled with Insert: full input capture while playing
static bool g_pauseMenu;       // the game's own Esc menu is open: menu shows next to it
static bool g_menu;            // trainer menu visible this frame
static bool g_trainerRunning;   // external trainer open: its hotkeys would toggle everything twice

static const char* const SeasonName[4] = { "Spring", "Summer", "Autumn", "Winter" };

static const ImU32 KindColor[KCount] = {
    IM_COL32(255, 60, 60, 255),    // zombie
    IM_COL32(255, 150, 30, 255),   // predator
    IM_COL32(255, 230, 40, 255),   // hostile dog
    IM_COL32(200, 80, 255, 255),   // bandit
};

// ---- Log (%LOCALAPPDATA%\HZInternal\log.txt) ----
static char g_dir[MAX_PATH];
void Log(const char* fmt, ...)
{
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s\\log.txt", g_dir);
    FILE* f = nullptr;
    if (fopen_s(&f, path, "a") || !f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a);
    fputc('\n', f);
    fclose(f);
}

// ---- Settings file (%LOCALAPPDATA%\HZInternal\settings.ini) ----
static Settings g_saved;
static void SettingsPath(char* out) { snprintf(out, MAX_PATH, "%s\\settings.ini", g_dir); }

static void LoadSettings()
{
    char path[MAX_PATH], buf[32];
    SettingsPath(path);
    S.on[FEsp] = true;   // first run default
    for (int f = 0; f < FCount; f++)
    {
        char key[8];
        snprintf(key, sizeof key, "f%d", f);
        S.on[f] = GetPrivateProfileIntA("on", key, S.on[f], path) != 0;
    }
    auto getF = [&](const char* k, float& v) {
        char def[32];
        snprintf(def, sizeof def, "%g", v);
        GetPrivateProfileStringA("values", k, def, buf, sizeof buf, path);
        v = (float)atof(buf);
    };
    auto getB = [&](const char* k, bool& v) { v = GetPrivateProfileIntA("values", k, v, path) != 0; };
    getF("speedMult", S.speedMult); getF("jumpMult", S.jumpMult); getF("timeHour", S.timeHour); getF("xpMult", S.xpMult);
    S.skillValue = GetPrivateProfileIntA("values", "skillValue", S.skillValue, path);
    S.season = GetPrivateProfileIntA("values", "season", S.season, path) & 3;
    getB("espHealthNum", S.espHealthText); getB("compass", S.compass); getB("compassEnemies", S.compassEnemies); getB("traderEsp", S.traderEsp); getB("lootEsp", S.lootEsp); getB("lootGround", S.lootGround); getB("lootContainers", S.lootContainers);
    getB("lootUnsearched", S.lootUnsearched); getB("vehicleEsp", S.vehicleEsp);
    getF("lootRange", S.lootRange); getF("vehicleRange", S.vehicleRange);
    GetPrivateProfileStringA("values", "lootSearch", "", S.lootSearch, sizeof S.lootSearch, path);
    getB("aimVisCheck", S.aimVisCheck); getB("espDist", S.espDist); getB("nearPanel", S.nearPanel); getB("arrows", S.arrows); getB("radar", S.radar);
    getF("espRange", S.espRange); getF("nearRadius", S.nearRadius); getF("warnRadius", S.warnRadius);
    S.nearRadius = min(max(S.nearRadius, 30.f), 100.f);
    if (S.on[FNoInfection] || S.on[FEncumbrance]) S.on[FImmunity] = true;   // merged into No Status Effects
    S.on[FNoInfection] = S.on[FEncumbrance] = false;
    if (S.on[FFly]) S.on[FJump] = false;
    memcpy(&g_saved, &S, sizeof S);   // byte copy so the change check below is exact
}

static void SaveSettings()
{
    char path[MAX_PATH], v[32];
    SettingsPath(path);
    for (int f = 0; f < FCount; f++)
    {
        char key[8];
        snprintf(key, sizeof key, "f%d", f);
        WritePrivateProfileStringA("on", key, S.on[f] ? "1" : "0", path);
    }
    auto putF = [&](const char* k, float x) { snprintf(v, sizeof v, "%g", x); WritePrivateProfileStringA("values", k, v, path); };
    auto putI = [&](const char* k, int x) { snprintf(v, sizeof v, "%d", x); WritePrivateProfileStringA("values", k, v, path); };
    putF("speedMult", S.speedMult); putF("jumpMult", S.jumpMult); putF("timeHour", S.timeHour); putF("xpMult", S.xpMult);
    putI("skillValue", S.skillValue); putI("season", S.season);
    putI("espHealthNum", S.espHealthText); putI("compass", S.compass); putI("compassEnemies", S.compassEnemies); putI("traderEsp", S.traderEsp); putI("lootEsp", S.lootEsp); putI("lootGround", S.lootGround); putI("lootContainers", S.lootContainers);
    putI("lootUnsearched", S.lootUnsearched); putI("vehicleEsp", S.vehicleEsp);
    putF("lootRange", S.lootRange); putF("vehicleRange", S.vehicleRange);
    WritePrivateProfileStringA("values", "lootSearch", S.lootSearch, path);
    putI("aimVisCheck", S.aimVisCheck); putI("espDist", S.espDist); putI("nearPanel", S.nearPanel); putI("arrows", S.arrows); putI("radar", S.radar);
    putF("espRange", S.espRange); putF("nearRadius", S.nearRadius); putF("warnRadius", S.warnRadius);
    memcpy(&g_saved, &S, sizeof S);   // byte copy so the change check below is exact
}

// ---- Hooks ----
using PresentFn = HRESULT(WINAPI*)(IDXGISwapChain*, UINT, UINT);
using ResizeFn = HRESULT(WINAPI*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using ClipCursorFn = BOOL(WINAPI*)(const RECT*);
using SetCursorPosFn = BOOL(WINAPI*)(int, int);
static PresentFn oPresent;
static ProcessEventFn oProcessEvent;
static ResizeFn oResize;
static ClipCursorFn oClipCursor;
static SetCursorPosFn oSetCursorPos;
static void* g_presentTarget;
static void* g_resizeTarget;

static ID3D11Device* g_dev;
static ID3D11DeviceContext* g_ctx;
static ID3D11RenderTargetView* g_rtv;
static HWND g_hwnd;
static WNDPROC oWndProc;
static bool g_imgui;

// Runs on the game thread for every UFunction call; status effects are cured from here so the game's own
// functions (and HUD updates) run on the thread they belong to.
static thread_local bool t_inProcessEvent;
static DWORD g_gameThread;
static void __fastcall hkProcessEvent(void* obj, void* fn, void* parms)
{
    oProcessEvent(obj, fn, parms);
    if (t_inProcessEvent || g_unload || !g_game.attached) return;
    // Learn the game thread from an event on one of the player's own objects (controller, character, components).
    if (!g_gameThread)
    {
        ue::addr o = (ue::addr)obj, ch = g_game.Char(), pc = g_game.PC();
        if (o && (o == ch || o == pc || (ch && ue::Outer(o) == ch) || (pc && ue::Outer(o) == pc)))
        {
            g_gameThread = GetCurrentThreadId();
            Log("game thread %lu", g_gameThread);
        }
    }
    if (GetCurrentThreadId() != g_gameThread || !g_game.inWorld || !g_game.singleplayer) return;
    t_inProcessEvent = true;
    g_feat.GameThreadTick(g_game, oProcessEvent);
    t_inProcessEvent = false;
}

// While the menu is open the game must not grab the cursor or see input.
static BOOL WINAPI hkClipCursor(const RECT* r) { return oClipCursor(g_menuManual ? nullptr : r); }
static BOOL WINAPI hkSetCursorPos(int x, int y) { return g_menuManual ? TRUE : oSetCursorPos(x, y); }

static LRESULT CALLBACK hkWndProc(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    if (g_menu && g_imgui)
    {
        ImGui_ImplWin32_WndProcHandler(h, msg, w, l);
        bool mouse = msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST;
        bool key = msg >= WM_KEYFIRST && msg <= WM_KEYLAST;
        bool hotkey = msg == WM_KEYDOWN && (w == VK_INSERT || w == VK_END || w == VK_ESCAPE);
        if (g_menuManual && !g_pauseMenu)
        {
            // Opened with Insert during play: the game must not see any input.
            if ((mouse || key || msg == WM_INPUT || msg == WM_SETCURSOR) && !hotkey)
                return msg == WM_INPUT ? DefWindowProcW(h, msg, w, l) : (msg == WM_SETCURSOR ? TRUE : 0);
        }
        else
        {
            // Next to the game's Esc menu: only take what lands on our windows, so the pause menu stays clickable.
            const ImGuiIO& io = ImGui::GetIO();
            if ((mouse && msg != WM_MOUSEMOVE && io.WantCaptureMouse) || (key && !hotkey && io.WantTextInput)) return 0;
        }
    }
    return CallWindowProcW(oWndProc, h, msg, w, l);
}

static void CreateRTV(IDXGISwapChain* sc)
{
    ID3D11Texture2D* bb = nullptr;
    if (SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb)) && bb)
    {
        g_dev->CreateRenderTargetView(bb, nullptr, &g_rtv);
        bb->Release();
    }
}

static bool InitImGui(IDXGISwapChain* sc)
{
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&g_dev))) return false;
    g_dev->GetImmediateContext(&g_ctx);
    DXGI_SWAP_CHAIN_DESC d;
    sc->GetDesc(&d);
    g_hwnd = d.OutputWindow;
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    static char ini[MAX_PATH];
    snprintf(ini, sizeof ini, "%s\\imgui.ini", g_dir);
    io.IniFilename = ini;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 6; st.FrameRounding = 4; st.GrabRounding = 4;
    st.Colors[ImGuiCol_CheckMark] = ImVec4(1.f, 0.67f, 0.16f, 1.f);
    st.Colors[ImGuiCol_SliderGrab] = ImVec4(1.f, 0.67f, 0.16f, 1.f);
    st.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.35f, 0.08f, 0.08f, 1.f);
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_dev, g_ctx);
    oWndProc = (WNDPROC)SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)hkWndProc);
    g_imgui = true;
    Log("ImGui ready, window %p", g_hwnd);
    return true;
}

// ---- Drawing ----
// ---- Loot / vehicle ESP ----
static std::string Lower(std::string s) { for (char& c : s) c = (char)tolower((unsigned char)c); return s; }

// Search box: comma separated terms, any of which may appear anywhere in the item name (case-insensitive).
static std::vector<std::string> SearchTerms()
{
    std::vector<std::string> out;
    std::string cur;
    for (const char* p = S.lootSearch;; p++)
    {
        if (*p == ',' || *p == 0)
        {
            size_t a = cur.find_first_not_of(' '), b = cur.find_last_not_of(' ');
            if (a != std::string::npos) out.push_back(Lower(cur.substr(a, b - a + 1)));
            cur.clear();
            if (!*p) break;
        }
        else cur += *p;
    }
    return out;
}

static bool Matches(const std::string& name, const std::vector<std::string>& terms)
{
    if (terms.empty()) return true;
    std::string n = Lower(name);
    for (const auto& t : terms) if (n.find(t) != std::string::npos) return true;
    return false;
}

// What a loot view shows under the current filters: matching items; false if the view is hidden entirely.
static bool LootVisible(const LootView& v, const std::vector<std::string>& terms, std::vector<const LootItem*>& shown)
{
    shown.clear();
    if (v.kind == LVehicle || v.kind == LTrader) return true;
    if (v.kind == LGround && !S.lootGround) return false;
    if (v.kind == LContainer && !S.lootContainers) return false;
    for (const LootItem& it : v.items) if (Matches(it.name, terms)) shown.push_back(&it);
    if (!shown.empty()) return true;
    return v.kind == LContainer && !v.searched && terms.empty() && S.lootUnsearched;
}

static void Label(ImDrawList* dl, float x, float y, ImU32 col, const char* text)
{
    ImVec2 ts = ImGui::CalcTextSize(text);
    ImVec2 p(x - ts.x / 2, y);
    dl->AddRectFilled(ImVec2(p.x - 3, p.y - 1), ImVec2(p.x + ts.x + 3, p.y + ts.y + 1), IM_COL32(0, 0, 0, 140), 3);
    dl->AddText(p, col, text);
}

static void DrawLoot()
{
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    auto terms = SearchTerms();
    std::vector<const LootItem*> shown;
    int drawn = 0;
    for (const LootView& v : g_loot.views)
    {
        if (!v.onScreen || drawn >= 80 || !LootVisible(v, terms, shown)) continue;
        drawn++;
        char line[160];
        float y = v.sy;
        if (v.kind == LTrader)
        {
            snprintf(line, sizeof line, "%s  %.0fm", v.label.c_str(), v.dist);
            dl->AddCircleFilled(ImVec2(v.sx, v.sy - 5), 4.f, IM_COL32(230, 120, 255, 255));
            Label(dl, v.sx, y, IM_COL32(230, 150, 255, 255), line);
            continue;
        }
        if (v.kind == LVehicle)
        {
            snprintf(line, sizeof line, "%s  HP %.0f%%  Fuel %.0f%%  %.0fm", v.label.c_str(), v.hp * 100, v.fuel * 100, v.dist);
            Label(dl, v.sx, y, IM_COL32(90, 210, 255, 255), line);
            continue;
        }
        if (v.kind == LGround)
        {
            snprintf(line, sizeof line, "%s x%d  %.0fm", v.items[0].name.c_str(), v.items[0].amount, v.dist);
            dl->AddCircleFilled(ImVec2(v.sx, v.sy - 4), 3.f, IM_COL32(120, 255, 120, 255));
            Label(dl, v.sx, y, IM_COL32(150, 255, 150, 255), line);
            continue;
        }
        if (shown.empty()) snprintf(line, sizeof line, "%s (unsearched)  %.0fm", v.label.c_str(), v.dist);
        else snprintf(line, sizeof line, "%s (%d)  %.0fm", v.label.c_str(), (int)shown.size(), v.dist);
        Label(dl, v.sx, y, shown.empty() ? IM_COL32(170, 170, 170, 220) : IM_COL32(255, 210, 90, 255), line);
        for (size_t i = 0; i < shown.size() && i < 4; i++)
        {
            y += ImGui::GetTextLineHeight() + 2;
            if (i == 3 && shown.size() > 4) snprintf(line, sizeof line, "+%d more", (int)shown.size() - 3);
            else snprintf(line, sizeof line, "%s x%d", shown[i]->name.c_str(), shown[i]->amount);
            Label(dl, v.sx, y, IM_COL32(255, 235, 170, 235), line);
        }
    }
}

static void LootTab()
{
    ImGui::Checkbox("Loot ESP", &S.lootEsp);
    ImGui::SameLine(150);
    ImGui::Checkbox("Vehicle ESP", &S.vehicleEsp);
    ImGui::SameLine(290);
    ImGui::Checkbox("Trader ESP", &S.traderEsp);
    ImGui::SetNextItemWidth(170);
    ImGui::SliderFloat("Loot range", &S.lootRange, 5.f, 100.f, "%.0f m", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(170);
    ImGui::SliderFloat("Vehicle / trader range", &S.vehicleRange, 10.f, 500.f, "%.0f m", ImGuiSliderFlags_AlwaysClamp);
    ImGui::Checkbox("Ground items", &S.lootGround);
    ImGui::SameLine(150);
    ImGui::Checkbox("Containers", &S.lootContainers);
    ImGui::SameLine(270);
    ImGui::Checkbox("Unsearched", &S.lootUnsearched);
    ImGui::SetNextItemWidth(250);
    ImGui::InputTextWithHint("Search", "e.g. ammo, rifle, bandage", S.lootSearch, sizeof S.lootSearch);
    ImGui::TextDisabled("Containers only know their contents once opened/searched.");

    if (!S.lootEsp && !S.vehicleEsp && !S.traderEsp) return;
    ImGui::SeparatorText("Nearest results");
    auto terms = SearchTerms();
    std::vector<const LootItem*> shown;
    int rows = 0;
    if (ImGui::BeginTable("loot", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
    {
        for (const LootView& v : g_loot.views)
        {
            if (rows >= 15 || !LootVisible(v, terms, shown)) continue;
            if (v.kind == LContainer && shown.empty()) continue;   // the list only shows known items
            rows++;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%.0f m", v.dist);
            ImGui::TableNextColumn();
            if (v.kind == LVehicle) ImGui::TextColored(ImVec4(0.35f, 0.82f, 1, 1), "%s", v.label.c_str());
            else if (v.kind == LTrader) ImGui::TextColored(ImVec4(0.9f, 0.6f, 1, 1), "%s", v.label.c_str());
            else if (v.kind == LGround) ImGui::TextColored(ImVec4(0.6f, 1, 0.6f, 1), "%s x%d", shown[0]->name.c_str(), shown[0]->amount);
            else
            {
                std::string s;
                for (size_t i = 0; i < shown.size() && i < 3; i++) s += (i ? ", " : "") + shown[i]->name;
                if (shown.size() > 3) s += ", ...";
                ImGui::TextColored(ImVec4(1, 0.85f, 0.4f, 1), "%s", s.c_str());
            }
            ImGui::TableNextColumn();
            if (v.kind == LVehicle) ImGui::TextDisabled("HP %.0f%% Fuel %.0f%%", v.hp * 100, v.fuel * 100);
            else ImGui::TextDisabled("%s", v.kind == LGround ? "ground" : v.kind == LTrader ? "npc" : v.label.c_str());
        }
        ImGui::EndTable();
    }
    if (!rows) ImGui::TextDisabled(terms.empty() ? "Nothing in range." : "No match in range.");
}

// ---- Compass (top centre, PUBG style): 180 degrees of heading, enemies within the near radius as pips ----
static void DrawCompass()
{
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const float width = min(560.f, io.DisplaySize.x * 0.45f), span = 180.f, pxPerDeg = width / span;
    const float cx = io.DisplaySize.x / 2, top = 14.f, h = 34.f;
    const float heading = g_game.heading;
    dl->AddRectFilled(ImVec2(cx - width / 2 - 8, top), ImVec2(cx + width / 2 + 8, top + h), IM_COL32(0, 0, 0, 110), 6);
    dl->PushClipRect(ImVec2(cx - width / 2, top), ImVec2(cx + width / 2, top + h + 30), true);
    static const char* const card[8] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
    int first = (int)floorf((heading - span / 2) / 5.f) * 5;
    for (int deg = first; deg <= heading + span / 2; deg += 5)
    {
        float x = cx + (deg - heading) * pxPerDeg;
        int d = ((deg % 360) + 360) % 360;
        if (d % 45 == 0)
        {
            const char* t = card[d / 45];
            bool major = (d % 90) == 0;
            ImU32 col = d == 0 ? IM_COL32(255, 80, 70, 255) : major ? IM_COL32(255, 255, 255, 255) : IM_COL32(230, 230, 230, 220);
            ImGui::PushFont(nullptr, major ? 20.f : 16.f);
            ImVec2 ts = ImGui::CalcTextSize(t);
            dl->AddText(ImVec2(x - ts.x / 2, top + (h - ts.y) / 2), col, t);
            ImGui::PopFont();
        }
        else if (d % 15 == 0)
        {
            char num[8];
            snprintf(num, sizeof num, "%d", d);
            ImVec2 ts = ImGui::CalcTextSize(num);
            dl->AddText(ImVec2(x - ts.x / 2, top + 3), IM_COL32(210, 210, 210, 190), num);
            dl->AddLine(ImVec2(x, top + h - 9), ImVec2(x, top + h - 2), IM_COL32(255, 255, 255, 170), 1.5f);
        }
        else dl->AddLine(ImVec2(x, top + h - 6), ImVec2(x, top + h - 2), IM_COL32(255, 255, 255, 110), 1.f);
    }
    // Hostiles within the near radius, at their bearing from the player.
    if (S.compassEnemies)
        for (const Enemy& e : g_game.enemies)
        {
            if (e.dist > S.nearRadius) continue;
            float bearing = atan2f(e.pos[1] - g_game.me[1], e.pos[0] - g_game.me[0]) * 57.29578f;
            float diff = fmodf(bearing - heading + 540.f, 360.f) - 180.f;   // -180..180
            if (fabsf(diff) > span / 2) continue;
            float x = cx + diff * pxPerDeg;
            dl->AddCircleFilled(ImVec2(x, top + h - 4), 4.5f, IM_COL32(0, 0, 0, 220));
            dl->AddCircleFilled(ImVec2(x, top + h - 4), 3.5f, KindColor[e.kind]);
        }
    dl->PopClipRect();
    // Centre marker and the exact heading.
    dl->AddTriangleFilled(ImVec2(cx, top + h + 1), ImVec2(cx - 6, top + h + 9), ImVec2(cx + 6, top + h + 9), IM_COL32(255, 200, 60, 255));
    char txt[16];
    snprintf(txt, sizeof txt, "%03.0f %s", heading, card[(int)((heading + 22.5f) / 45.f) % 8]);
    ImVec2 ts = ImGui::CalcTextSize(txt);
    dl->AddRectFilled(ImVec2(cx - ts.x / 2 - 5, top + h + 11), ImVec2(cx + ts.x / 2 + 5, top + h + 13 + ts.y), IM_COL32(0, 0, 0, 140), 3);
    dl->AddText(ImVec2(cx - ts.x / 2, top + h + 12), IM_COL32(255, 220, 120, 255), txt);
}

static void DrawArrow(ImDrawList* dl, ImVec2 c, float ang, float radius, ImU32 col)
{
    // ang: 0 = straight ahead (up on screen), clockwise positive
    float s = sinf(ang), co = cosf(ang);
    ImVec2 tip(c.x + s * (radius + 14), c.y - co * (radius + 14));
    ImVec2 l(c.x + s * radius - co * 8, c.y - co * radius - s * 8);
    ImVec2 r(c.x + s * radius + co * 8, c.y - co * radius + s * 8);
    dl->AddTriangleFilled(tip, l, r, col);
    dl->AddTriangle(tip, l, r, IM_COL32(0, 0, 0, 200), 1.5f);
}

static void DrawOverlay()
{
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const auto& en = g_game.enemies;

    if (S.on[FEsp])
        for (const Enemy& e : en)
        {
            if (!e.onScreen || e.dist > S.espRange) continue;
            float r = e.dist < 20 ? 5.f : e.dist < 60 ? 4.f : 3.f;
            dl->AddCircleFilled(ImVec2(e.sx, e.sy), r + 1.5f, IM_COL32(0, 0, 0, 220));
            dl->AddCircleFilled(ImVec2(e.sx, e.sy), r, KindColor[e.kind]);
            float below = e.sy + r + 3;

            // "12m  85 HP": distance in white, health coloured green (full) -> yellow (half) -> red (dying).
            char dist[16] = "", hp[16] = "";
            if (S.espDist) snprintf(dist, sizeof dist, S.espHealthText && e.hp >= 0 ? "%.0fm  " : "%.0fm", e.dist);
            if (S.espHealthText && e.hp >= 0) snprintf(hp, sizeof hp, "%.0f HP", e.hp);
            if (dist[0] || hp[0])
            {
                float f = e.hpFrac >= 0 ? min(max(e.hpFrac, 0.f), 1.f) : 1.f;
                ImU32 hpCol = f >= 0.5f ? IM_COL32((int)(255 * (1.f - f) * 2.f), 230, 70, 255)    // green -> yellow
                                        : IM_COL32(255, (int)(230 * f * 2.f), 50, 255);            // yellow -> red
                float w1 = ImGui::CalcTextSize(dist).x, w2 = ImGui::CalcTextSize(hp).x;
                ImVec2 p(e.sx - (w1 + w2) / 2, below);
                auto shadowed = [&](ImVec2 at, ImU32 col, const char* s) {
                    dl->AddText(ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, 230), s);
                    dl->AddText(at, col, s);
                };
                if (dist[0]) shadowed(p, IM_COL32(255, 255, 255, 230), dist);
                if (hp[0]) shadowed(ImVec2(p.x + w1, p.y), hpCol, hp);
            }
        }

    if (S.arrows)
    {
        ImVec2 c(io.DisplaySize.x / 2, io.DisplaySize.y / 2);
        for (const Enemy& e : en)
            if (!e.onScreen && e.dist <= S.nearRadius)
            {
                ImU32 col = KindColor[e.kind];
                if (e.dist > S.warnRadius) col = (col & 0x00FFFFFF) | 0x90000000;
                DrawArrow(dl, c, atan2f(e.right, e.fwd), 140.f, col);
            }
    }

    // "Behind you" warning: closest off-screen hostile within the warning radius.
    for (const Enemy& e : en)
        if (!e.onScreen && e.dist <= S.warnRadius)
        {
            char t[64];
            snprintf(t, sizeof t, "! %s BEHIND YOU  %.1f m", KindName[e.kind], e.dist);
            ImGui::PushFont(nullptr, 24.f);
            ImVec2 ts = ImGui::CalcTextSize(t);
            ImVec2 p(io.DisplaySize.x / 2 - ts.x / 2, io.DisplaySize.y * 0.18f);
            dl->AddRectFilled(ImVec2(p.x - 10, p.y - 4), ImVec2(p.x + ts.x + 10, p.y + ts.y + 4), IM_COL32(120, 0, 0, 170), 6);
            dl->AddText(p, IM_COL32(255, 255, 255, 255), t);
            ImGui::PopFont();
            break;
        }

    if (S.nearPanel)
    {
        int count[KCount] = {}, total = 0;
        float nearest = -1;
        for (const Enemy& e : en)
            if (e.dist <= S.nearRadius) { count[e.kind]++; total++; if (nearest < 0) nearest = e.dist; }
        ImGui::SetNextWindowPos(ImVec2(16, 16), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowBgAlpha(0.55f);
        ImGuiWindowFlags f = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoNav | (g_menu ? 0 : ImGuiWindowFlags_NoInputs);
        if (ImGui::Begin("Enemies Near", nullptr, f))
        {
            ImGui::TextColored(total ? ImVec4(1, 0.4f, 0.3f, 1) : ImVec4(0.5f, 0.9f, 0.5f, 1), "Enemies near (%.0f m): %d", S.nearRadius, total);
            for (int k = 0; k < KCount; k++)
                if (count[k])
                {
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(KindColor[k]), "  %s", KindName[k]);
                    ImGui::SameLine(110);
                    ImGui::Text("%d", count[k]);
                }
            if (nearest >= 0) ImGui::Text("Nearest: %.1f m", nearest);
        }
        ImGui::End();
    }

    if (S.radar)
    {
        const float size = 200.f;
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - size - 40, 16), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(size + 16, size + 36), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.45f);
        ImGuiWindowFlags f = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoCollapse | (g_menu ? 0 : ImGuiWindowFlags_NoInputs);
        char title[48];
        snprintf(title, sizeof title, "Radar  %.0f m###Radar", S.nearRadius);
        if (ImGui::Begin(title, nullptr, f))
        {
            ImDrawList* w = ImGui::GetWindowDrawList();
            ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImVec2 c(p0.x + size / 2, p0.y + size / 2);
            float R = size / 2 - 4;
            w->AddCircleFilled(c, R, IM_COL32(10, 12, 16, 160), 64);
            w->AddCircle(c, R, IM_COL32(255, 255, 255, 80), 64, 1.5f);
            w->AddCircle(c, R / 2, IM_COL32(255, 255, 255, 40), 64);
            w->AddLine(ImVec2(c.x - R, c.y), ImVec2(c.x + R, c.y), IM_COL32(255, 255, 255, 30));
            w->AddLine(ImVec2(c.x, c.y - R), ImVec2(c.x, c.y + R), IM_COL32(255, 255, 255, 30));
            float scale = R / S.nearRadius;
            for (const Enemy& e : en)
            {
                if (e.dist > S.nearRadius) continue;
                ImVec2 p(c.x + e.right * scale, c.y - e.fwd * scale);
                w->AddCircleFilled(p, 4.5f, IM_COL32(0, 0, 0, 220));
                w->AddCircleFilled(p, 3.5f, KindColor[e.kind]);
            }
            w->AddTriangleFilled(ImVec2(c.x, c.y - 7), ImVec2(c.x - 5, c.y + 5), ImVec2(c.x + 5, c.y + 5), IM_COL32(80, 220, 120, 255));
            ImGui::Dummy(ImVec2(size, size));
        }
        ImGui::End();
    }
}

// One cheat row: checkbox + hotkey hint (+ optional value widget drawn by the caller on the same line).
static void FeatRow(int f, bool locked = false)
{
    ImGui::BeginDisabled(locked);
    bool on = S.on[f];
    if (ImGui::Checkbox(FeatTable[f].name, &on)) g_feat.SetOn(f, on);
    ImGui::EndDisabled();
    ImGui::SameLine(300);
    ImGui::TextDisabled(locked ? "LOCK (fly)" : "%s", FeatTable[f].key);
}

// Value fields stay editable only while their cheat is off (the value is locked in while it runs).
static void ValueF(int f, const char* id, float* v, float lo, float hi, const char* fmt)
{
    ImGui::BeginDisabled(S.on[f]);
    ImGui::SetNextItemWidth(170);
    ImGui::SliderFloat(id, v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
}

static void DrawMenu()
{
    ImGui::SetNextWindowPos(ImVec2(80, 120), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(420, 0), ImVec2(420, ImGui::GetIO().DisplaySize.y * 0.9f));
    if (ImGui::Begin("HumanitZ Internal", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextDisabled("Shows with the Esc menu   Insert = toggle   End = unload");
        if (!g_game.inWorld) ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "Waiting for a loaded save...");
        else if (!g_feat.attached) ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "Resolving game classes...");
        else ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.5f, 1), "Single-player  |  %d hostiles in range", (int)g_game.enemies.size());
        if (g_trainerRunning)
            ImGui::TextColored(ImVec4(1, 0.4f, 0.3f, 1), "External trainer is open: close it, or hotkeys toggle twice.");

        if (ImGui::BeginTabBar("tabs"))
        {
            if (ImGui::BeginTabItem("Player"))
            {
                for (int f : { FGod, FStamina, FHunger, FThirst, FImmunity, FBattery }) FeatRow(f);
                ImGui::SeparatorText("Movement");
                FeatRow(FSpeed);
                ValueF(FSpeed, "##speed", &S.speedMult, 0.1f, 50.f, "x %.1f");
                FeatRow(FJump, S.on[FFly]);
                ValueF(FJump, "##jump", &S.jumpMult, 1.f, 20.f, "x %.1f");
                FeatRow(FFly);
                FeatRow(FInstantMove);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Combat"))
            {
                for (int f : { FAmmo, FWeaponDur, FAccuracy, FInvisible }) FeatRow(f);
                ImGui::TextDisabled("Aimbot settings are in the ESP & Aim tab.");
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Items & World"))
            {
                FeatRow(FSkill);
                ImGui::BeginDisabled(S.on[FSkill]);
                ImGui::SetNextItemWidth(170);
                ImGui::InputInt("points", &S.skillValue);
                S.skillValue = min(max(S.skillValue, 0), 999);
                ImGui::EndDisabled();
                FeatRow(FXp);
                ValueF(FXp, "##xp", &S.xpMult, 1.f, 100.f, "x %.0f");
                FeatRow(FItemDur);
                FeatRow(FItemsKeep);
                FeatRow(FFreeTrade);
                FeatRow(FVehicle);
                if (ImGui::Button("Free repair nearby vehicles (5 m)")) g_feat.QueueCarRepair();
                ImGui::SameLine(300);
                ImGui::TextDisabled("Ctrl+Num 9");
                FeatRow(FClearFog);
                FeatRow(FFreezeTime);
                ValueF(FFreezeTime, "hour", &S.timeHour, 0.f, 23.5f, "%.1f h");
                ImGui::SeparatorText("Season");
                ImGui::SetNextItemWidth(170);
                ImGui::Combo("##season", &S.season, SeasonName, 4);
                ImGui::SameLine();
                if (ImGui::Button("Apply season")) g_feat.QueueSeason();
                ImGui::SameLine(300);
                ImGui::TextDisabled("Ctrl+Num /");
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("ESP & Aim"))
            {
                FeatRow(FEsp);
                FeatRow(FAimbot);
                ImGui::Checkbox("Skip enemies behind walls", &S.aimVisCheck);
                ImGui::Checkbox("Distance labels", &S.espDist);
                ImGui::SameLine(160);
                ImGui::Checkbox("Health number", &S.espHealthText);
                ImGui::SetNextItemWidth(170);
                ImGui::SliderFloat("ESP / aimbot range", &S.espRange, 10.f, 300.f, "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                ImGui::TextDisabled("Aimbot: hold right click with a gun.");
                ImGui::SeparatorText("Enemies near");
                ImGui::Checkbox("Panel", &S.nearPanel);
                ImGui::SameLine(110);
                ImGui::Checkbox("Arrows", &S.arrows);
                ImGui::SameLine(220);
                ImGui::Checkbox("Radar", &S.radar);
                ImGui::SetNextItemWidth(170);
                ImGui::SliderFloat("Near radius", &S.nearRadius, 30.f, 100.f, "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                ImGui::SetNextItemWidth(170);
                ImGui::SliderFloat("Behind warning", &S.warnRadius, 0.f, 30.f, S.warnRadius < 1 ? "off" : "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                ImGui::TextDisabled("Radius applies to the panel, arrows, radar and compass pips.");
                ImGui::SeparatorText("Compass");
                ImGui::Checkbox("Compass (top of screen)", &S.compass);
                ImGui::SameLine(220);
                ImGui::Checkbox("Enemies on compass", &S.compassEnemies);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Loot & Vehicles"))
            {
                LootTab();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::Spacing();
        if (ImGui::Button("Turn everything off")) for (int f = 0; f < FCount; f++) if (f != FEsp) S.on[f] = false;
    }
    ImGui::End();
}

// Numpad hotkeys, same layout as the external trainer (Ctrl = second column); only while the game has focus.
static void Hotkeys()
{
    static bool was[256];
    bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    auto pressed = [&](int vk) {
        bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        bool edge = down && !was[vk];
        was[vk] = down;
        return edge;
    };
    bool hit[256] = {};
    for (int vk : { VK_NUMPAD0, VK_NUMPAD1, VK_NUMPAD2, VK_NUMPAD3, VK_NUMPAD4, VK_NUMPAD5, VK_NUMPAD6, VK_NUMPAD7, VK_NUMPAD8,
                    VK_NUMPAD9, VK_DECIMAL, VK_ADD, VK_SUBTRACT, VK_MULTIPLY, VK_DIVIDE })
        hit[vk] = pressed(vk);
    for (int f = 0; f < FCount; f++)
        if (FeatTable[f].vk && hit[FeatTable[f].vk] && FeatTable[f].ctrl == ctrl) g_feat.SetOn(f, !S.on[f]);
    if (ctrl && hit[VK_DIVIDE]) g_feat.QueueSeason();
    if (ctrl && hit[VK_NUMPAD9]) g_feat.QueueCarRepair();
}

static HRESULT WINAPI hkPresent(IDXGISwapChain* sc, UINT sync, UINT flags)
{
    if (g_unload) return oPresent(sc, sync, flags);
    if (!g_imgui && !InitImGui(sc)) return oPresent(sc, sync, flags);

    bool focused = GetForegroundWindow() == g_hwnd;
    static bool insWas = false;
    bool ins = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
    if (ins && !insWas && focused)
    {
        g_menuManual = !g_menuManual;
        if (g_menuManual) oClipCursor(nullptr);
    }
    insWas = ins;
    if (((GetAsyncKeyState(VK_END) & 0x8000) && focused) || g_unloadRequested)
    {
        g_feat.TurnAllOff(g_game);   // restore the game before leaving
        SaveSettings();
        g_menu = g_menuManual = false;
        g_unload = true;
        return oPresent(sc, sync, flags);
    }

    ULONGLONG now = GetTickCount64();
    if (!g_game.attached)
    {
        static ULONGLONG lastTry = 0;
        if (now - lastTry > 3000) { lastTry = now; if (g_game.Attach()) Log("game classes resolved"); }
    }
    static ULONGLONG lastTrainerCheck = 0;
    if (now - lastTrainerCheck > 2000) { lastTrainerCheck = now; g_trainerRunning = FindWindowA(nullptr, "HumanitZ Trainer") != nullptr; }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    // Esc menu: the game shows its own cursor and keeps its input; Insert: we draw the cursor and take all input.
    g_pauseMenu = g_game.attached && g_game.singleplayer && g_game.PauseMenuOpen();
    g_menu = g_menuManual || g_pauseMenu;
    io.MouseDrawCursor = (g_menuManual && !g_pauseMenu) || (g_pauseMenu && io.WantCaptureMouse);
    float w = io.DisplaySize.x, h = io.DisplaySize.y;

    if (g_game.attached)
    {
        g_game.Tick();
        bool on = g_game.inWorld && g_game.singleplayer;

        // New world / different character: saved originals belong to objects that no longer exist.
        static ue::addr lastChar = 0;
        if (g_game.Char() != lastChar) { g_feat.ForgetCharacter(); lastChar = g_game.Char(); }
        // Leaving single-player for a networked session: restore everything and stop.
        static bool wasOn = false;
        if (wasOn && !on && g_game.inWorld) g_feat.TurnAllOff(g_game);
        wasOn = on;

        if (on)
        {
            if (!g_feat.attached)
            {
                static ULONGLONG lastTry = 0;
                if (now - lastTry > 3000) { lastTry = now; if (g_feat.Attach(g_game)) Log("cheat offsets resolved"); }
            }
            if (focused) Hotkeys();
            g_game.Frame(w, h, max(S.espRange, S.nearRadius));
            g_loot.Frame(g_game, w, h, S.lootRange, S.vehicleRange, S.lootEsp, S.vehicleEsp, S.traderEsp);
            g_feat.hwnd = g_hwnd;
            g_feat.setCursorPos = oSetCursorPos;
            g_feat.Tick(g_game, w, h, focused && !g_menu);
                        if (S.compass) DrawCompass();
            DrawLoot();
            DrawOverlay();
        }
        else { g_game.enemies.clear(); g_loot.views.clear(); }
        if (g_game.inWorld && !g_game.singleplayer && g_menu)
        {
            ImGui::SetNextWindowPos(ImVec2(80, 80), ImGuiCond_Always);
            ImGui::Begin("HumanitZ Internal##mp", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
            ImGui::TextColored(ImVec4(1, 0.4f, 0.3f, 1), "Multiplayer session detected - all features disabled.");
            ImGui::End();
        }
    }
    if (g_menu && (!g_game.inWorld || g_game.singleplayer)) DrawMenu();

    static ULONGLONG lastSave = 0;
    if (now - lastSave > 1000) { lastSave = now; if (memcmp(&g_saved, &S, sizeof S) != 0) SaveSettings(); }

    ImGui::Render();
    if (!g_rtv) CreateRTV(sc);
    g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    return oPresent(sc, sync, flags);
}

static HRESULT WINAPI hkResize(IDXGISwapChain* sc, UINT n, UINT w, UINT h, DXGI_FORMAT f, UINT fl)
{
    if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
    return oResize(sc, n, w, h, f, fl);
}

// Present / ResizeBuffers addresses from a throwaway swap chain's vtable.
static bool FindSwapChainVTable(void** present, void** resize)
{
    WNDCLASSEXW wc{ sizeof wc, CS_CLASSDC, DefWindowProcW, 0, 0, GetModuleHandleW(nullptr), nullptr, nullptr, nullptr, nullptr, L"HZDummy", nullptr };
    RegisterClassExW(&wc);
    HWND w = CreateWindowW(L"HZDummy", L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
    DXGI_SWAP_CHAIN_DESC d{};
    d.BufferCount = 1; d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.OutputWindow = w; d.SampleDesc.Count = 1; d.Windowed = TRUE; d.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    IDXGISwapChain* sc = nullptr; ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr;
    D3D_FEATURE_LEVEL fl;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, &sc, &dev, &fl, &ctx);
    if (SUCCEEDED(hr))
    {
        void** vt = *(void***)sc;
        *present = vt[8];
        *resize = vt[13];
        sc->Release(); dev->Release(); ctx->Release();
    }
    DestroyWindow(w);
    UnregisterClassW(L"HZDummy", wc.hInstance);
    return SUCCEEDED(hr);
}

static DWORD WINAPI MainThread(LPVOID)
{
    Log("---- HZInternal loaded ----");
    LoadSettings();
    if (!ue::Init()) { Log("UE init failed (GNames/GObjects not found)"); FreeLibraryAndExitThread(g_module, 0); }
    Log("GNames %p  GObjects %p", (void*)ue::GNames, (void*)ue::GObjects);
    if (MH_Initialize() != MH_OK || !FindSwapChainVTable(&g_presentTarget, &g_resizeTarget))
    {
        Log("hook setup failed");
        FreeLibraryAndExitThread(g_module, 0);
    }
    MH_CreateHook(g_presentTarget, (void*)hkPresent, (void**)&oPresent);
    {
        ue::addr obj0 = ue::P(ue::P(ue::P(ue::GObjects + 0x10)));
        void* pe = ue::P(ue::P(obj0) + 0x44 * 8) ? (void*)ue::P(ue::P(obj0) + 0x44 * 8) : nullptr;
        static const uint8_t prologue[] = { 0x40, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57 };
        uint8_t got[sizeof prologue] = {};
        if (pe && ue::Read((ue::addr)pe, got, sizeof got) && memcmp(got, prologue, sizeof got) == 0)
        {
            MH_CreateHook(pe, (void*)hkProcessEvent, (void**)&oProcessEvent);
            Log("ProcessEvent hooked at %p", pe);
        }
        else Log("ProcessEvent not recognised; status effects fall back to off");
    }
    MH_CreateHook(g_resizeTarget, (void*)hkResize, (void**)&oResize);
    MH_CreateHookApi(L"user32", "ClipCursor", (void*)hkClipCursor, (void**)&oClipCursor);
    MH_CreateHookApi(L"user32", "SetCursorPos", (void*)hkSetCursorPos, (void**)&oSetCursorPos);
    MH_EnableHook(MH_ALL_HOOKS);
    Log("hooks enabled");

    while (!g_unload) Sleep(100);

    // Unload: stop drawing, give in-flight frames time to leave our code, then tear down.
    MH_DisableHook(MH_ALL_HOOKS);
    if (oWndProc) SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)oWndProc);
    Sleep(300);
    if (g_imgui)
    {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
    }
    if (g_rtv) g_rtv->Release();
    if (g_ctx) g_ctx->Release();
    if (g_dev) g_dev->Release();
    MH_Uninitialize();
    Log("unloaded");
    FreeLibraryAndExitThread(g_module, 0);
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_module = h;
        DisableThreadLibraryCalls(h);
        char local[MAX_PATH];
        GetEnvironmentVariableA("LOCALAPPDATA", local, MAX_PATH);
        snprintf(g_dir, sizeof g_dir, "%s\\HZInternal", local);
        CreateDirectoryA(g_dir, nullptr);
        if (HANDLE t = CreateThread(nullptr, 0, MainThread, nullptr, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
