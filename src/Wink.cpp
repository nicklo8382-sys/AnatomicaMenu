#include "Wink.h"
#include "Drip.h"
#include "Colour.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <random>
#include <thread>
#include <unordered_map>

// ---------------------------------------------------------------------------
//  After-sex motion of the open anus, done with the anus bones every frame.
//
//  The gape is the "Anatomica Gape" body morph, which is exactly "the four NPC xx Anus2 bones moved
//  outward by 2 units x gape". Moving those bones INWARD by 2 x gape x closure narrows it smoothly,
//  at frame rate (the Papyrus script can only change morphs a few times a second).
//
//  Two layers, both scaled by the current gape (so they fade out as it closes):
//   * breathing - a slow, irregular tighten/relax of ~15% (three out-of-step sine waves; the sides
//                 and the top/bottom slightly out of sync so the shape changes a little)
//   * clench    - every few seconds (the script decides when) a quick partial squeeze (~40% closed
//                 in 0.25 s) that lets go slowly over ~1.6 s, like a muscle twitch
//  Only after the scene: the script sends gape 0 while the actor is in a scene (PPA owns the bones
//  then). When there is nothing to do the bones are put back exactly where they were.
// ---------------------------------------------------------------------------
namespace {
    using clock = std::chrono::steady_clock;

    // 2.8.1: newer CommonLib takes the update data by reference, older by pointer - a template, so only the form the
    // headers have is compiled
    template <class T>
    void UpdWorld(T* n, RE::NiUpdateData& d) {
        if constexpr (requires { n->UpdateWorldData(&d); }) n->UpdateWorldData(&d);
        else n->UpdateWorldData(d);
    }

    // opening directions in the actor's (skin) space - same as the gape morph was built with
    const RE::NiPoint3 kF1{0.99999964f, -0.00066655f, -0.00053324f};
    const RE::NiPoint3 kF2{-0.00040875f, -0.92233755f, 0.38638488f};
    constexpr float kA = 2.0f;  // morph units per unit of gape

    enum Bone { LB, RB, LT, RT, kBones };
    const char* kBoneNames[kBones] = {"NPC LB Anus2", "NPC RB Anus2", "NPC LT Anus2", "NPC RT Anus2"};
    // 2.7.4c Direct moves the Anus1 bones (the Anus2 bones' parents): CBPC's anus opening rewrites the Anus2 bones every
    // frame, so a move put on them was gone before the frame was drawn (0% in the log - the jitter). Nothing is skinned
    // to Anus1, so moving it moves the Anus2 bones - and the rim - exactly as moving them did, under whatever CBPC adds.
    const char* kDirectNames[kBones] = {"NPC LB Anus1", "NPC RB Anus1", "NPC LT Anus1", "NPC RT Anus1"};
    // the butt bones hang off the lower Anus2 bones: they are moved back by the same amount, so the cheeks stay put
    const char* kButtRoot[2] = {"CME L PreButtRoot", "CME R PreButtRoot"};

    RE::NiPoint3 Dir(int b) {
        switch (b) {
            case LB: return {-kF1.x, -kF1.y, -kF1.z};
            case RB: return kF1;
            case RT: return kF2;
            default: return {-kF2.x, -kF2.y, -kF2.z};
        }
    }

    struct State {
        float gTarget = 0.0f;    // gape from the script (0 while in a scene)
        float g = 0.0f;          // smoothed gape used for the bones
        float time = 0.0f;       // running clock for the breathing
        float phase[3] = {};     // per-actor random phases, so actors don't breathe in sync
        float clenchT = -1.0f;   // seconds into the current clench, -1 = none
        float clenchAmp = 0.0f;
        float tender = 0.0f;     // after-sex reddening (Colour), for the "sensitive" option
        float sinceSet = 0.0f;   // seconds since the script last sent the gape
        bool touched = false;    // bones currently offset by us
        bool logged = false;
        RE::NiPoint3 rest[kBones];
        // 2.7.4 Direct: the opening carried by the bones themselves (instead of the body morphs)
        bool direct = false;
        float openT = 0.0f, open = 0.0f, poutT = 0.0f, pout = 0.0f, sinceDirect = 0.0f;
        float asked = 0.0f;   // 2.7.4e: what the bones carry outward now, on average (after the breathing / clench pull in)
        float fitT[kBones]{}, fit[kBones]{};   // 2.7.4d: each bone's own extra opening (the shaft's shape on its side)
        RE::NiPoint3 off[kBones];              // what each bone should be moved by now, in his skin space
        RE::NiPoint3 base[kBones], wrote[kBones], wroteW[kBones];
        RE::NiPoint3 bBase[2], bWrote[2];   // 2.7.4c: the butt roots (held back)
        bool dTouched = false, dLogged = false;
        int frames = 0, kept = 0, survived = 0; float diagT = 0.0f;   // 2.7.4b: does our move stay on the bones?
    };
    // the Pout morph: the rim drawn out along the canal, 0.86 units on average per 1.0 (out of the body)
    const RE::NiPoint3 kOut{0.0f, -0.7660f, -0.6428f};
    constexpr float kP = 1.22f;   // bone units per 1.0 of Pout (the rim's vertices follow the bones at ~0.7)
    std::atomic<int> g_directN{0};

    std::mutex g_lock;
    std::unordered_map<RE::FormID, State> g_states;
    void CountDirect() { int n = 0; for (auto& [id, st] : g_states) if (st.direct) ++n; g_directN = n; }   // (under g_lock)
    std::mt19937 g_rng{std::random_device{}()};

    constexpr float kAttack = 0.25f, kHoldTop = 0.08f, kRelease = 1.6f;
    constexpr float kClenchEnd = kAttack + kHoldTop + kRelease;

    float SmootherStep(float x) {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * x * (x * (x * 6.0f - 15.0f) + 10.0f);
    }

    // settings from AnatomicaGape.esp (written by the menu)
    float GlobalOr(RE::FormID id, float def) {
        if (auto* dh = RE::TESDataHandler::GetSingleton())
            if (auto* g = dh->LookupForm<RE::TESGlobal>(id, "AnatomicaGape.esp")) return g->value;
        return def;
    }

    // slow irregular 0..1 wave: three sines that never line up
    float Breath(const State& s, float offset) {
        constexpr float tau = 6.2831853f;
        const float t = s.time;
        const float v = 0.5f * std::sin(tau * 0.21f * t + s.phase[0] + offset) +
                        0.3f * std::sin(tau * 0.34f * t + s.phase[1] + 1.7f * offset) +
                        0.2f * std::sin(tau * 0.09f * t + s.phase[2]);
        return 0.5f + 0.5f * v;
    }

    float Clench(const State& s) {
        if (s.clenchT < 0.0f) return 0.0f;
        const float t = s.clenchT;
        if (t < kAttack) return s.clenchAmp * SmootherStep(t / kAttack);
        if (t < kAttack + kHoldTop) return s.clenchAmp;
        return s.clenchAmp * (1.0f - SmootherStep((t - kAttack - kHoldTop) / kRelease));
    }

    // closure per bone (0 = as the gape morph has it, 1 = fully shut)
    void Closure(const State& s, float breathAmp, float out[kBones]) {
        const float cl = Clench(s);
        const float side = breathAmp * Breath(s, 0.0f);
        const float slit = breathAmp * Breath(s, 0.6f);   // top/bottom a little out of step with the sides
        out[LB] = out[RB] = std::min(0.95f, side + cl);
        out[LT] = out[RT] = std::min(0.95f, slit + cl * 0.85f);
    }

    RE::NiPoint3 Mul(const RE::NiMatrix3& m, const RE::NiPoint3& v) {
        return {m.entry[0][0] * v.x + m.entry[0][1] * v.y + m.entry[0][2] * v.z,
                m.entry[1][0] * v.x + m.entry[1][1] * v.y + m.entry[1][2] * v.z,
                m.entry[2][0] * v.x + m.entry[2][1] * v.y + m.entry[2][2] * v.z};
    }
    RE::NiPoint3 MulT(const RE::NiMatrix3& m, const RE::NiPoint3& v) {
        return {m.entry[0][0] * v.x + m.entry[1][0] * v.y + m.entry[2][0] * v.z,
                m.entry[0][1] * v.x + m.entry[1][1] * v.y + m.entry[2][1] * v.z,
                m.entry[0][2] * v.x + m.entry[1][2] * v.y + m.entry[2][2] * v.z};
    }

    std::atomic<float> g_sensBreath{0.4f}, g_sensClench{0.5f};

    // runs on the game thread
    void Apply(float dt) {
        const float breathAmp = std::clamp(GlobalOr(0x812, 0.15f), 0.0f, 0.6f);
        const float breathSpeed = std::clamp(GlobalOr(0x813, 1.0f), 0.1f, 4.0f);
        std::lock_guard lk(g_lock);
        for (auto it = g_states.begin(); it != g_states.end();) {
            auto& s = it->second;
            s.sinceSet += dt;
            s.time += dt * breathSpeed * (1.0f - g_sensBreath * s.tender);   // slower breathing while tender
            // follow the script's gape smoothly (it only updates a few times a second)
            const float k = 1.0f - std::exp(-dt / 0.15f);
            s.g += (s.gTarget - s.g) * k;
            if (s.clenchT >= 0.0f) {
                s.clenchT += dt;
                if (s.clenchT >= kClenchEnd) s.clenchT = -1.0f;
            }
            const bool stale = s.sinceSet > 3.0f;   // script stopped talking to us
            if (stale) s.gTarget = 0.0f, s.clenchT = -1.0f;

            float c[kBones];
            Closure(s, breathAmp, c);
            if (s.direct) {   // 2.7.4: the bones are written when he is posed (OnPosed); here only what they should carry
                s.sinceDirect += dt;
                // 2.7.4b: the gape engine sends a new target every 80 ms - eased over a little longer than that, so the
                // bones glide instead of stepping 12 times a second
                s.open += (s.openT - s.open) * (1.0f - std::exp(-dt / 0.14f));
                s.pout += (s.poutT - s.pout) * (1.0f - std::exp(-dt / 0.10f));
                for (int b = 0; b < kBones; ++b) s.fit[b] += (s.fitT[b] - s.fit[b]) * (1.0f - std::exp(-dt / 0.14f));
                s.diagT += dt;
                if (s.diagT > 10.0f) {
                    if (s.frames > 30)
                        logger::info("Anatomica direct: {:08X} - the rim's bones were as we left them on {:.0f}% of frames ({} frames; a low "
                                     "number = something else rewrites them)", it->first, 100.0f * s.kept / s.frames, s.frames);
                    s.diagT = 0.0f; s.frames = s.kept = s.survived = 0;
                }
                s.asked = 0.0f;
                for (int b = 0; b < kBones; ++b) {
                    const float amt = kA * (s.open + s.fit[b] - s.g * c[b]);   // out by the opening (and its side's fit), in by the breathing / clench
                    s.asked += amt / kBones;
                    const RE::NiPoint3 d = Dir(b);
                    s.off[b] = {d.x * amt + kOut.x * kP * s.pout, d.y * amt + kOut.y * kP * s.pout, d.z * amt + kOut.z * kP * s.pout};
                }
                if (s.sinceDirect > 3.0f) {   // nobody asked for a while: let it go back (OnPosed puts the bones back)
                    s.openT = 0.0f; s.poutT = 0.0f;
                    for (auto& f : s.fitT) f = 0.0f;
                    if (s.open < 0.002f && std::abs(s.pout) < 0.002f && !s.dTouched) { s.direct = false; CountDirect(); }
                }
                ++it;
                continue;
            }
            const bool active = s.g > 0.002f && (c[LB] > 0.0005f || c[LT] > 0.0005f);
            if (!active && !s.touched) {          // nothing to do: don't even look the bones up
                if (stale) { it = g_states.erase(it); continue; }
                ++it;
                continue;
            }
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(it->first);
            RE::NiAVObject* root = actor ? actor->Get3D(false) : nullptr;
            RE::NiAVObject* nodes[kBones] = {};
            bool ok = root != nullptr;
            for (int b = 0; ok && b < kBones; ++b) {
                nodes[b] = root->GetObjectByName(kBoneNames[b]);
                ok = nodes[b] && nodes[b]->parent;
            }
            if (!ok) {
                if (!s.logged) {
                    logger::warn("Anatomica motion: {:08X} has no 3D or no NPC xx Anus2 bones", it->first);
                    s.logged = true;
                }
                s.touched = false;
                if (stale || !actor) { it = g_states.erase(it); continue; }
                ++it;
                continue;
            }
            if (active) {
                if (!s.touched) {
                    logger::info("Anatomica motion: moving the anus bones of {} (gape {:.2f})", actor->GetName(), s.g);
                    for (int b = 0; b < kBones; ++b) s.rest[b] = nodes[b]->local.translate;
                    s.touched = true;
                }
                const auto& rw = root->world;
                for (int b = 0; b < kBones; ++b) {
                    const float amt = -kA * s.g * c[b];
                    const RE::NiPoint3 d = Dir(b);
                    RE::NiPoint3 w = Mul(rw.rotate, RE::NiPoint3{d.x * amt, d.y * amt, d.z * amt});
                    w.x *= rw.scale; w.y *= rw.scale; w.z *= rw.scale;
                    const auto& pw = nodes[b]->parent->world;
                    RE::NiPoint3 l = MulT(pw.rotate, w);
                    const float inv = pw.scale > 1e-6f ? 1.0f / pw.scale : 1.0f;
                    nodes[b]->local.translate = {s.rest[b].x + l.x * inv, s.rest[b].y + l.y * inv, s.rest[b].z + l.z * inv};
                }
            } else if (s.touched) {
                for (int b = 0; b < kBones; ++b) nodes[b]->local.translate = s.rest[b];
                s.touched = false;
                logger::info("Anatomica motion: anus bones of {} back at rest", actor->GetName());
            }
            if (stale && !s.touched) { it = g_states.erase(it); continue; }
            ++it;
        }
    }


    void Loop() {
        auto last = clock::now();
        for (;;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
            auto now = clock::now();
            float dt = std::chrono::duration<float>(now - last).count();
            last = now;
            {
                std::lock_guard lk(g_lock);
                if (g_states.empty()) continue;
            }
            auto* ui = RE::UI::GetSingleton();
            if (ui && ui->GameIsPaused()) continue;
            dt = std::min(dt, 0.1f);
            if (auto* tasks = SKSE::GetTaskInterface()) tasks->AddTask([dt]() { Apply(dt); });
        }
    }

    // ---- Papyrus: AnatomicaNative ----
    void SetGape(RE::StaticFunctionTag*, RE::Actor* a, float g) {
        if (!a) return;
        const float tender = Colour::TenderLevel(a->GetFormID());   // before our own lock (Colour has its own)
        g_sensBreath = Colour::SensBreath();
        g_sensClench = Colour::SensClench();
        std::lock_guard lk(g_lock);
        auto found = g_states.find(a->GetFormID());
        if (found == g_states.end() && g < 0.01f) return;   // closed and untracked: nothing to do
        if (found == g_states.end()) {
            logger::info("Anatomica motion: after-sex gape {:.2f} on {}", g, a->GetName());
            auto& n = g_states[a->GetFormID()];
            std::uniform_real_distribution<float> ph(0.0f, 6.2831853f);
            for (auto& p : n.phase) p = ph(g_rng);
        }
        auto& s = g_states[a->GetFormID()];
        s.gTarget = std::max(0.0f, g);
        s.sinceSet = 0.0f;
        s.tender = tender;
    }
    // "Blink" from the script = time for a clench
    void Blink(RE::StaticFunctionTag*, RE::Actor* a) {
        if (!a) return;
        float amp = 0.0f;
        {
            std::lock_guard lk(g_lock);
            auto it = g_states.find(a->GetFormID());
            if (it == g_states.end()) return;
            auto& s = it->second;
            if (s.clenchT >= 0.0f) return;
            const float strength = std::clamp(GlobalOr(0x811, 0.4f), 0.0f, 0.9f);
            std::uniform_real_distribution<float> var(0.7f, 1.0f);
            s.clenchAmp = std::min(0.95f, strength * var(g_rng) * (1.0f + g_sensClench * s.tender));   // sharper while tender
            s.clenchT = 0.0f;
            amp = s.clenchAmp;
        }
        logger::info("Anatomica motion: clench on {} ({:.0f}% closed)", a->GetName(), amp * 100.0f);
        Drip::OnClench(a->GetFormID(), amp);   // a clench pushes cum out (after our lock)
    }
    bool IsBlinking(RE::StaticFunctionTag*, RE::Actor* a) {
        if (!a) return false;
        std::lock_guard lk(g_lock);
        auto it = g_states.find(a->GetFormID());
        return it != g_states.end() && it->second.clenchT >= 0.0f;
    }
    int Version(RE::StaticFunctionTag*) { return 2; }

    bool RegisterFuncs(RE::BSScript::IVirtualMachine* vm) {
        vm->RegisterFunction("SetGape"sv, "AnatomicaNative"sv, SetGape);
        vm->RegisterFunction("Blink"sv, "AnatomicaNative"sv, Blink);
        vm->RegisterFunction("IsBlinking"sv, "AnatomicaNative"sv, IsBlinking);
        vm->RegisterFunction("Version"sv, "AnatomicaNative"sv, Version);
        Colour::RegisterFuncs(vm);
        return true;
    }
}

namespace Wink {
    void Register() {
        const bool ok = SKSE::GetPapyrusInterface()->Register(RegisterFuncs);
        logger::info("Anatomica motion: Papyrus functions (AnatomicaNative) {}", ok ? "registered" : "FAILED to register");
        std::thread(Loop).detach();
    }
    void SetGapeNow(RE::Actor* a, float g) { SetGape(nullptr, a, g); }
    void BlinkNow(RE::Actor* a) { Blink(nullptr, a); }
    bool TestClench(RE::Actor* a) {
        if (!a) return false;
        {
            std::lock_guard lk(g_lock);
            if (g_states.find(a->GetFormID()) == g_states.end()) return false;
        }
        Blink(nullptr, a);
        return true;
    }
    float ClosureNow(RE::FormID id) {
        std::lock_guard lk(g_lock);
        auto it = g_states.find(id);
        return it == g_states.end() ? 0.0f : Clench(it->second);
    }
    float GapeOf(RE::FormID id) {
        std::lock_guard lk(g_lock);
        auto it = g_states.find(id);
        return it == g_states.end() ? 0.0f : it->second.g;
    }

    // ---- 2.7.4 Direct ------------------------------------------------------------------------------------------
    void SetDirect(RE::Actor* a, float open, float pout, float wink) {
        if (!a) return;
        const float tender = Colour::TenderLevel(a->GetFormID());
        g_sensBreath = Colour::SensBreath();
        g_sensClench = Colour::SensClench();
        std::lock_guard lk(g_lock);
        auto found = g_states.find(a->GetFormID());
        if (found == g_states.end() && open < 0.002f && std::abs(pout) < 0.002f && wink < 0.01f) return;
        auto& s = g_states[a->GetFormID()];
        if (found == g_states.end()) {
            std::uniform_real_distribution<float> ph(0.0f, 6.2831853f);
            for (auto& p : s.phase) p = ph(g_rng);
        }
        if (!s.direct) {
            s.direct = true; CountDirect();
            if (s.touched) s.touched = false;   // (the old way's offsets: OnPosed takes the bones as it finds them)
            if (!s.dLogged) { s.dLogged = true; logger::info("Anatomica direct: moving the rim of {} with its bones (no body rebuilds)", a->GetName()); }
        }
        s.openT = std::clamp(open, 0.0f, 5.0f);
        s.poutT = std::clamp(pout, -2.0f, 2.0f);
        s.gTarget = std::max(0.0f, wink);
        s.sinceSet = 0.0f;
        s.sinceDirect = 0.0f;
        s.tender = tender;
    }
    void SetDirectFit(RE::Actor* a, const RE::NiPoint3& rt, const RE::NiPoint3& up, const float fit[4]) {
        if (!a) return;
        auto* root = a->Get3D(false);
        if (!root) return;
        const RE::NiPoint3 dirs[4] = {rt, up, {-rt.x, -rt.y, -rt.z}, {-up.x, -up.y, -up.z}};
        std::lock_guard lk(g_lock);
        auto it = g_states.find(a->GetFormID());
        if (it == g_states.end() || !it->second.direct) return;
        for (int b = 0; b < kBones; ++b) {   // each bone takes the side it opens towards
            const RE::NiPoint3 w = Mul(root->world.rotate, Dir(b));
            int best = 0; float bd = -2.0f;
            for (int k = 0; k < 4; ++k) {
                const float d = w.x * dirs[k].x + w.y * dirs[k].y + w.z * dirs[k].z;
                if (d > bd) { bd = d; best = k; }
            }
            it->second.fitT[b] = std::clamp(fit[best], 0.0f, 4.0f);
        }
    }
    void StopDirect(RE::FormID id) {
        std::lock_guard lk(g_lock);
        auto it = g_states.find(id);
        if (it == g_states.end()) return;
        it->second.openT = 0.0f; it->second.poutT = 0.0f; it->second.sinceDirect = 10.0f;
    }
    bool AnyDirect() { return g_directN.load(std::memory_order_relaxed) > 0; }
    float DirectAsked(RE::FormID id) {
        std::lock_guard lk(g_lock);
        auto it = g_states.find(id);
        return (it == g_states.end() || !it->second.direct) ? 0.0f : it->second.asked;
    }
    float DirectOpen(RE::FormID id) {
        std::lock_guard lk(g_lock);
        auto it = g_states.find(id);
        return (it == g_states.end() || !it->second.direct) ? 0.0f : it->second.open;
    }
    // Right after the game has posed him (his animation update). Whatever is on the bones now is the pose (the
    // animation, PPA, physics) - unless it is exactly what we wrote last time, in which case nobody touched them and
    // what was under it still counts. Our move goes on top, and the bones' world transforms follow at once.
    void OnPosed(RE::Actor* a) {
        if (!a) return;
        std::lock_guard lk(g_lock);
        auto it = g_states.find(a->GetFormID());
        if (it == g_states.end() || !it->second.direct) return;
        auto& s = it->second;
        RE::NiAVObject* root = a->Get3D(false);
        RE::NiAVObject* nodes[kBones] = {};
        bool ok = root != nullptr;
        for (int b = 0; ok && b < kBones; ++b) { nodes[b] = root->GetObjectByName(kDirectNames[b]); ok = nodes[b] && nodes[b]->parent; }
        if (!ok) { s.dTouched = false; return; }
        RE::NiAVObject* butt[2] = {root->GetObjectByName(kButtRoot[0]), root->GetObjectByName(kButtRoot[1])};
        auto same = [](const RE::NiPoint3& x, const RE::NiPoint3& y) { return std::abs(x.x - y.x) < 1e-4f && std::abs(x.y - y.y) < 1e-4f && std::abs(x.z - y.z) < 1e-4f; };
        bool any = false;
        for (int b = 0; b < kBones; ++b) if (std::abs(s.off[b].x) + std::abs(s.off[b].y) + std::abs(s.off[b].z) > 1e-4f) { any = true; break; }
        const auto& rw = root->world;
        RE::NiUpdateData ud{};
        if (s.dTouched) {   // 2.7.4b: was last frame's move still on the bones when it was drawn, and is it still there now?
            ++s.frames;
            if (same(nodes[0]->world.translate, s.wroteW[0])) ++s.survived;
            if (same(nodes[0]->local.translate, s.wrote[0])) ++s.kept;
        }
        for (int b = 0; b < kBones; ++b) {
            const RE::NiPoint3 cur = nodes[b]->local.translate;
            if (!s.dTouched || !same(cur, s.wrote[b])) s.base[b] = cur;   // freshly posed (or first time): that is the pose
            RE::NiPoint3 l{};
            if (any) {
                RE::NiPoint3 w = Mul(rw.rotate, s.off[b]);
                w.x *= rw.scale; w.y *= rw.scale; w.z *= rw.scale;
                const auto& pw = nodes[b]->parent->world;
                l = MulT(pw.rotate, w);
                const float inv = pw.scale > 1e-6f ? 1.0f / pw.scale : 1.0f;
                l.x *= inv; l.y *= inv; l.z *= inv;
            }
            const RE::NiPoint3 want{s.base[b].x + l.x, s.base[b].y + l.y, s.base[b].z + l.z};
            if (!same(want, cur)) { nodes[b]->local.translate = want; UpdWorld(nodes[b], ud); }
            s.wrote[b] = want;
            s.wroteW[b] = nodes[b]->world.translate;
        }
        // 2.7.4c: the butt roots back by the move of the bone they hang off (LB / RB), in their parent's frame
        for (int k = 0; k < 2; ++k) {
            auto* n = butt[k];
            if (!n || !n->parent) continue;
            const RE::NiPoint3 cur = n->local.translate;
            if (!s.dTouched || !same(cur, s.bWrote[k])) s.bBase[k] = cur;
            RE::NiPoint3 l{};
            if (any) {
                const RE::NiPoint3& o = s.off[k == 0 ? LB : RB];
                RE::NiPoint3 w = Mul(rw.rotate, RE::NiPoint3{-o.x, -o.y, -o.z});
                w.x *= rw.scale; w.y *= rw.scale; w.z *= rw.scale;
                const auto& pw = n->parent->world;
                l = MulT(pw.rotate, w);
                const float inv = pw.scale > 1e-6f ? 1.0f / pw.scale : 1.0f;
                l.x *= inv; l.y *= inv; l.z *= inv;
            }
            const RE::NiPoint3 want{s.bBase[k].x + l.x, s.bBase[k].y + l.y, s.bBase[k].z + l.z};
            if (!same(want, cur)) { n->local.translate = want; UpdWorld(n, ud); }
            s.bWrote[k] = want;
        }
        s.dTouched = any;
        if (!any && s.openT <= 0.0f && std::abs(s.poutT) <= 0.0f && s.sinceDirect > 3.0f) { s.direct = false; CountDirect(); }
    }

    void Reset() {
        // a save was loaded: bones come fresh from the new 3D, forget everything
        {
            std::lock_guard lk(g_lock);
            g_states.clear();
            g_directN = 0;
        }
        Colour::Reset();
    }
}
