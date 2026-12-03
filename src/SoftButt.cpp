#include "SoftButt.h"
#include "Lang.h"
#include "Colour.h"
#include "SKSEMenuFramework.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

namespace {
    std::atomic<int> g_who{0};        // 0 off, 1 only you, 2 you and your followers, 3 every man
    int g_cbpcWho = -1;               // what CBPCMasterConfig_HIMBO.txt says now (-1 = not read yet)
    std::string g_note;
    constexpr const char* kEsp = "AnatomicaSoftButt.esp";
    constexpr const char* kCbpc = "Data/SKSE/Plugins/CBPCMasterConfig_HIMBO.txt";

    RE::TESObjectARMO* Item() {
        static RE::TESObjectARMO* armo = nullptr;
        static bool tried = false;
        if (!tried) {
            tried = true;
            if (auto* dh = RE::TESDataHandler::GetSingleton()) armo = dh->LookupForm<RE::TESObjectARMO>(0x801, kEsp);
            logger::info("Anatomica soft butt: {}", armo ? "AnatomicaSoftButt.esp found" : "AnatomicaSoftButt.esp not loaded (option not installed)");
        }
        return armo;
    }
    bool Wants(RE::Actor* a, RE::Actor* player, int who) {
        if (who <= 0 || !a) return false;
        const auto* npc = a->GetActorBase();
        if (!npc || npc->GetSex() != RE::SEX::kMale || a->IsDead()) return false;
        if (a == player) return true;
        if (who == 1) return false;
        if (who == 2) return a->IsPlayerTeammate();
        return true;
    }
    int CountOf(RE::Actor* a, RE::TESObjectARMO* armo) {
        auto inv = a->GetInventory([armo](RE::TESBoundObject& o) { return &o == armo; });
        int n = 0;
        for (auto& [obj, data] : inv) n += data.first;
        return n;
    }
    bool Worn(RE::Actor* a, RE::TESObjectARMO* armo) {
        auto changes = a->GetInventoryChanges();
        if (!changes || !changes->entryList) return false;
        for (auto* e : *changes->entryList)
            if (e && e->object == armo && e->IsWorn()) return true;
        return false;
    }
    // CBPC: the men who wear the soft butt are taken off CBPC's male butt jiggle (read when the game starts)
    // 2.7.1: since 2.7.0 men's bounce comes from the conditioned file CBPConfig_zAnatomicaMale.txt (CBPC keeps one alias
    // per bone, so the old MaleLButt alias is gone from the master file and the old way changed nothing). Now the men who
    // wear the soft butt get a copy of that file with the butt's amplitude at 0, under a higher priority and a narrower
    // condition: CBPConfig_zAnatomicaMaleSoftButt.txt (you / every man) and ...SoftButtFollowers.txt (your followers).
    // An install from before 2.7.0 (MaleLButt in the master file) is still changed the old way
    constexpr const char* kMen = "Data/SKSE/Plugins/CBPConfig_zAnatomicaMale.txt";
    constexpr const char* kSoftYou = "Data/SKSE/Plugins/CBPConfig_zAnatomicaMaleSoftButt.txt";
    constexpr const char* kSoftFol = "Data/SKSE/Plugins/CBPConfig_zAnatomicaMaleSoftButtFollowers.txt";
    constexpr const char* kNever = "IsFemale() AND NOT IsFemale()";

    std::string CbpcCond(int who) {   // (the old master-file way)
        switch (who) {
            case 1: return "NOT IsFemale() AND NOT ActorFormId(00000014)";
            case 2: return "NOT IsFemale() AND NOT ActorFormId(00000014) AND NOT IsPlayerTeammate()";
            case 3: return "NOT IsFemale() AND IsFemale()";   // never: no man has CBPC's butt jiggle
            default: return "NOT IsFemale()";
        }
    }
    bool LegacyMaster() {
        std::ifstream f(kCbpc);
        for (std::string l; f && std::getline(f, l);)
            if (l.rfind("NPC L Butt=MaleLButt=", 0) == 0) return true;
        return false;
    }
    std::vector<std::string> ReadLines(const char* path) {
        std::vector<std::string> L;
        std::ifstream f(path);
        for (std::string l; f && std::getline(f, l);) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            L.push_back(l);
        }
        return L;
    }
    std::string MenCond(const std::vector<std::string>& men) {
        for (auto& l : men)
            if (l.rfind("Conditions", 0) == 0) {
                const auto eq = l.find('=');
                if (eq != std::string::npos) {
                    std::string c = l.substr(eq + 1);
                    while (!c.empty() && c.front() == ' ') c.erase(c.begin());
                    return c;
                }
            }
        return "NOT IsFemale()";
    }
    bool WriteSoft(const char* path, const std::vector<std::string>& men, const std::string& cond, int who) {
        std::ofstream o(path, std::ios::trunc);
        if (!o) return false;
        for (auto& l : men) {
            if (l.rfind("Conditions", 0) == 0) {
                o << "Conditions = " << cond << "\n";
                continue;
            }
            if (l.rfind("Priority", 0) == 0) {
                o << "Priority = 60\n";
                o << "# Anatomica soft butt (who=" << who << "): written by the Anatomica menu (Jiggle page) - the men who wear the soft\n";
                o << "# butt keep every other bounce setting of CBPConfig_zAnatomicaMale.txt; their butt is left to SMP.\n";
                continue;
            }
            if (l.rfind("LButt.amplitude", 0) == 0 || l.rfind("RButt.amplitude", 0) == 0) {
                o << l.substr(0, l.find(' ')) << " 0 0\n";
                continue;
            }
            o << l << "\n";
        }
        return static_cast<bool>(o);
    }
    bool NeverSoft(const char* path) {   // a soft file no longer wanted: kept, but for nobody
        if (!std::filesystem::exists(path)) return true;
        auto L = ReadLines(path);
        std::ofstream o(path, std::ios::trunc);
        if (!o) return false;
        for (auto& l : L) {
            if (l.rfind("Conditions", 0) == 0) l = std::string("Conditions = ") + kNever;
            else if (l.rfind("# Anatomica soft butt (who=", 0) == 0) l = "# Anatomica soft butt (who=0): off - this file applies to nobody.";
            o << l << "\n";
        }
        return static_cast<bool>(o);
    }
    int ReadSoftWho(const char* path) {
        for (auto& l : ReadLines(path)) {
            const auto p = l.find("# Anatomica soft butt (who=");
            if (p == 0 && l.size() > 27) return std::clamp(l[27] - '0', 0, 3);
        }
        return 0;
    }
    int ReadCbpc() {
        if (std::filesystem::exists(kMen))
            return std::max(ReadSoftWho(kSoftYou), ReadSoftWho(kSoftFol));
        std::ifstream f(kCbpc);
        if (!f) return -2;   // no Anatomica CBPC option installed
        for (std::string l; std::getline(f, l);) {
            if (l.rfind("NPC L Butt=MaleLButt=", 0) != 0) continue;
            const std::string c = l.substr(std::string("NPC L Butt=MaleLButt=").size());
            for (int w = 3; w >= 0; --w) if (c.rfind(CbpcCond(w), 0) == 0 && (w != 0 || c.find("AND") == std::string::npos)) return w;
        }
        return 0;
    }
    bool WriteCbpc(int who) {
        if (std::filesystem::exists(kMen)) {   // 2.7.1
            const auto men = ReadLines(kMen);
            const std::string mc = MenCond(men);
            bool ok = true;
            if (who == 1 || who == 2) ok &= WriteSoft(kSoftYou, men, mc + " AND ActorFormId(00000014)", who);
            else if (who == 3) ok &= WriteSoft(kSoftYou, men, mc, who);
            else ok &= NeverSoft(kSoftYou);
            if (who == 2) ok &= WriteSoft(kSoftFol, men, mc + " AND IsPlayerTeammate()", who);
            else ok &= NeverSoft(kSoftFol);
            logger::info("Anatomica soft butt: CBPC men's files written for who={} ({})", who, ok ? "ok" : "could not write");
            return ok;
        }
        if (!LegacyMaster()) return false;
        std::ifstream f(kCbpc);
        if (!f) return false;
        std::vector<std::string> L;
        for (std::string l; std::getline(f, l);) {
            if (l.rfind("NPC L Butt=MaleLButt=", 0) == 0) l = "NPC L Butt=MaleLButt=" + CbpcCond(who);
            else if (l.rfind("NPC R Butt=MaleRButt=", 0) == 0) l = "NPC R Butt=MaleRButt=" + CbpcCond(who);
            if (!l.empty() && l.back() == '\r') l.pop_back();
            L.push_back(l);
        }
        f.close();
        std::ofstream o(kCbpc, std::ios::trunc);
        if (!o) return false;
        for (auto& l : L) o << l << "\n";
        return static_cast<bool>(o);
    }
    // 2.6e: FSMP (Faster HDT-SMP) is what runs the physics - without it the soft butt does nothing, and the men it would be
    // on must keep CBPC's butt jiggle
    bool Fsmp() {
        static int s = -1;
        if (s < 0) s = (REX::W32::GetModuleHandleW(L"hdtSMP64.dll") != nullptr) ? 1 : 0;
        return s == 1;
    }
    void Help(const char* t) {
        ImGuiMCP::SameLine();
        Tr::TextDisabled("(?)");
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::BeginTooltip();
            ImGuiMCP::PushTextWrapPos(ImGuiMCP::GetFontSize() * 30.0f);
            Tr::TextUnformatted(t);
            ImGuiMCP::PopTextWrapPos();
            ImGuiMCP::EndTooltip();
        }
    }
}

namespace SoftButt {
    void Ini(CSimpleIniA& ini, bool save) {
        if (save) ini.SetLongValue("SoftButt", "Who", g_who.load());
        else g_who = std::clamp(static_cast<int>(ini.GetLongValue("SoftButt", "Who", g_who.load())), 0, 3);
    }

    void Tick(RE::Actor* player, const std::vector<RE::Actor*>& men) {
        static bool checked = false;
        if (!checked) {   // 2.6e: no FSMP - the men picked keep (or get back) CBPC's butt jiggle
            checked = true;
            if (!Fsmp()) {
                const int c = ReadCbpc();
                if (c > 0 && WriteCbpc(0)) {
                    g_cbpcWho = 0;
                    logger::info("Anatomica soft butt: FSMP (hdtSMP64.dll) not loaded - CBPC's butt jiggle given back to every man (takes effect after a restart)");
                } else logger::info("Anatomica soft butt: FSMP (hdtSMP64.dll) not loaded - soft butt off");
            }
        }
        auto* armo = Item();
        if (!armo) return;
        const int who = Fsmp() ? g_who.load() : 0;
        auto* em = RE::ActorEquipManager::GetSingleton();
        if (!em) return;
        std::vector<RE::Actor*> all{player};
        for (auto* a : men) if (a && a != player) all.push_back(a);
        for (auto* a : all) {
            if (!a || !a->Is3DLoaded()) continue;
            const bool want = Wants(a, player, who);
            const int have = CountOf(a, armo);
            if (want) {
                if (have == 0) a->AddObjectToContainer(armo, nullptr, 1, nullptr);
                if (!Worn(a, armo)) em->EquipObject(a, armo, nullptr, 1, nullptr, true, true, false, true);
            } else if (have > 0) {
                if (Worn(a, armo)) em->UnequipObject(a, armo, nullptr, 1, nullptr, true, true, false, true);
                a->RemoveItem(armo, have, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            }
        }
    }

    void MenFileChanged() {   // 2.7.1: the Jiggle page rewrote CBPConfig_zAnatomicaMale.txt - the soft-butt copies follow it
        const int w = ReadCbpc();
        if (w > 0) WriteCbpc(w);
    }

    void RenderSection() {
        if (!Tr::CollapsingHeader("Soft butt (SMP physics)###softbutt")) return;
        const bool fsmp = Fsmp();
        const bool has = Item() != nullptr && fsmp;
        if (!fsmp) {
            Tr::TextColored(ImGuiMCP::ImVec4{1.0f, 0.45f, 0.4f, 1.0f},
                                  "FSMP (Faster HDT-SMP) is not installed, so the soft butt is off and every man keeps CBPC's butt jiggle.");
            ImGuiMCP::BeginDisabled();
        } else if (!has) {
            Tr::TextColored(ImGuiMCP::ImVec4{1.0f, 0.45f, 0.4f, 1.0f},
                                  "Not installed: needs the installer's \"Soft butt (SMP)\" option (AnatomicaSoftButt.esp) and FSMP.");
            ImGuiMCP::BeginDisabled();
        }
        Tr::TextColored(ImGuiMCP::ImVec4{1.0f, 0.75f, 0.3f, 1.0f},
                              "Warning: heavy on performance. Every man who gets it runs his own SMP physics - keep it to you, or "
                              "you and your followers, unless your PC has power to spare.");
        Tr::TextWrapped("SMP takes over his butt from CBPC: a softer, heavier jiggle that is pushed by hands and partners' "
                              "bodies. Off by default.");
        static const char* who[] = {"Off", "Only you", "You and your followers", "Every man (heaviest)"};
        int w = g_who.load();
        if (Tr::Combo("Who gets the soft butt", &w, who, 4)) {
            g_who = w;
            Colour::SaveNow();
            if (WriteCbpc(w)) {
                g_cbpcWho = w;
                g_note = "Saved. Restart the game: CBPC reads who it should leave alone only when the game starts (until then CBPC "
                         "and SMP both move those men's butts).";
            } else {
                g_note = "The soft butt is put on at once, but CBPConfig_zAnatomicaMale.txt (Anatomica's CBPC option) was not found - "
                         "take those men off CBPC's butt jiggle yourself, or the two will fight.";
            }
        }
        Help("Only you / you and your followers / every man nearby. The men chosen wear an invisible item (slot 61) that carries "
             "the physics; it is taken off again when they no longer count. They are also taken off CBPC's butt jiggle, which "
             "needs a game restart to take effect.");
        if (g_cbpcWho == -1) g_cbpcWho = ReadCbpc();
        if (g_cbpcWho >= 0 && g_cbpcWho != w)
            Tr::TextColored(ImGuiMCP::ImVec4{1.0f, 0.75f, 0.3f, 1.0f}, "Restart the game to finish the change (CBPC).");
        if (!g_note.empty()) Tr::TextWrapped("%s", g_note.c_str());
        if (!has) ImGuiMCP::EndDisabled();
    }
}
