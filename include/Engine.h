#pragma once

// The gape, its timing, the anus colour and the RaceMenu overrides - done in the DLL with RaceMenu's own C++
// interface (no Papyrus), so a busy script engine can't slow them down. The gape script then only listens for
// climax events. If RaceMenu doesn't offer an interface, that part stays with the script as before.
namespace Engine {
    void Install();                       // SKSE load: the worker thread
    void Connect();                       // after all plugins loaded: ask RaceMenu for its interfaces
    void Reset();                         // a save was loaded
    int Mode();                           // 0 = script does everything, 1 = gape here, 3 = gape + colour here
    void RegisterFuncs(RE::BSScript::IVirtualMachine* vm);
    bool TestGape(RE::Actor* a, float dil);       // an after-sex gape now (Testing page)
    float GapeOf(RE::FormID id);                  // the gape morph we last set (-1 = not ours)
    struct During { float depth = -100.0f, hole = 0.0f, ring = 0.0f, off = -1.0f; bool held = false; };   // while he is taken: how deep, hole size, rim pull, how far the shaft is off the hole's centre (-1 = not measured), kept in by the hold
    During DuringOf(RE::FormID id);
    // 2.5o: his belly bulge right now (SkyrimNet / Bridge): showing, which shape, how far up (sections, 0-8), the most this
    // round, super deep, how strong, the stomach, the partner, an imprint lingering afterwards
    struct Bulge { bool on = false; int shape = 0; float reach = 0.0f, roundMax = 0.0f; bool deep = false, roundDeep = false;
                   float amount = 0.0f, belly = 0.0f, imprint = 0.0f; RE::FormID partner = 0; double since = 0.0; };
    Bulge BulgeOf(RE::FormID id);
    std::string LastDeepRoll();                   // 2.5s: "X's scene went super deep (30% chance)" - the last roll
    bool TestBulge(RE::Actor* a, int shape);      // Testing page: show the belly bulge on him for 8 s (shape 1-11, During::BulgeShape)
    bool SetLooseNow(RE::Actor* a, float v);      // lasting looseness, right now (false = no RaceMenu interface)
    std::string Status();                         // one line: what is connected
    // RaceMenu node overrides (no Papyrus); false = not available, use the old way
    bool NodeFloat(RE::Actor* a, const char* node, int key, float value);
    bool NodeRemove(RE::Actor* a, const char* node, int key, int index);
    bool NodeString(RE::Actor* a, const char* node, int key, int index, const std::string& s, bool persist);   // 2.7.4 (false = no RaceMenu interface)
    std::vector<std::pair<RE::Actor*, RE::Actor*>> TakenNow(RE::Actor* giver, double within);   // 2.7.4: (receiver, giver) pairs; giver null = any
    bool AddOverlaysNow(RE::Actor* a);                                                                          // 2.7.4
    bool NodeScale(RE::Actor* a, bool female, const char* node, const char* name, float scale, bool remove);   // 2.7.4: RaceMenu node scale + update
    bool RingDirect();
    void BodyMorph(RE::Actor* a, const char* name, const char* key, float v);
    void ClearMorphKey(RE::Actor* a, const char* key);
    void UpdateBody(RE::Actor* a);
    void GuideMouth(RE::Actor* beast, RE::Actor* bottom, const RE::NiPoint3& lips, const RE::NiPoint3& inward, const RE::NiPoint3& down, float d1, float sc);   // 2.7a
    bool BeastTip(RE::Actor* a, RE::NiPoint3& tip);   // 2.7a: a beast's own schlong tip                // 2.6y: RaceMenu's model update for his body morphs
    void CumOverlay(RE::Actor* a, int level, int col, float alpha);
    bool BondGlow(RE::Actor* a, float strength);  // 2.6j: a thrall's faint red skin glow (0 = off; false = no RaceMenu interface)
    bool BlushBoost(RE::Actor* a, float add);   // 2.6j: OBlush's face blush this much stronger (0 = back to its own); false = no OBlush blush on him   // 2.6i: cum overlay round his anus (0 = off, 1 film, 2 dripping)   // 2.6i: every body morph under this key, gone
    // 2.7.2 performance (General page): who is looked at how often, body rebuilds per tick, the colour pass, a timing line
    struct PerfSettings {
        float fast = 200.0f;        // someone this close to him (units): every tick
        float slowWithin = 1500.0f;      // this close to you: the slow tick; further (and nothing going on): left alone
        float slowEvery = 0.5f;     // the slow tick (s)
        bool dressed = true;        // still dressed: slow tick even with someone close
        int rebuilds = 2;           // body rebuilds per tick for men not being taken (0 = all at once)
        bool colourSmart = true;    // colour pass: only men showing, only on a change
        float colourFull = 120.0f;  // ... men showing looked at again this often anyway (s); dressed men only when they undress
        bool log = true;            // timing line in the log once a minute
        bool profile = false;       // 2.7.6d: ... and what each part of the update took (for finding what is slow on a setup)
        bool direct = true;         // 2.7.4: the rim's opening and pout moved with its bones (no body rebuilds); off = Classic (morphs)
        int bulgeRate = 12;         // 2.7.4b: belly bulge body updates a second at most (12 = every update, as before - the default: it follows his strokes)
        bool fitGirth = false;      // 2.7.4 (Direct, experimental, off): the bones open the hole further round a thick partner - PPA does it better with a higher "widest he can open"
        bool live = true;           // 2.7.5 (testing): Anatomica's own body shapes written straight into the body (no RaceMenu rebuilds)
        int liveScope = 1;          // 2.7.5c: blended every frame for: 0 your scene, 1 + your followers, 2 everyone
        int liveSmoothMax = 2;      // 2.7.5c: ... at most this many men
        float liveReach = 25.0f;    // 2.7.5c: full update rate within this (metres), twice a second past it
        bool liveNormals = true;    // 2.7.6: the lighting turned with the stretched surface (a round belly lit as round)
        bool liveSkipTiny = true;   // 2.7.6c: a frame's write skipped when the shapes barely changed since the last one
        int liveMaxRate = 0;        // 2.7.6c: the smoothest men written at most this many times a second (0 = every frame)
        float liveJiggle = 0.0f;    // 2.7.6: soft settle (2.7.9u: off by default - the spring lagged every stroke and the moving bulge showed small; it's full when still) - the smoothest men's shapes on a spring (0 = none, 1 = most wobble)
        bool handPress = false;     // (2.8.4: off by default)      // 2.7.7: hands (and fingers) press dents into his butt instead of sinking through it (live shapes)
        float handPressMax = 2.5f;  // ... pressed in at most this far (units)
        float handPressSoft = 1.2f; // ... how far round the hand the skin is drawn in with it (units)
        bool handLift = false;      // (2.8.3: off by default for release - being reworked)       // 2.7.7f: a hand the animation sinks deeper than that is lifted back onto his skin
        float handLiftMax = 4.0f;   // ... by at most this far (units)
        bool handRest = false;      // (2.8.3: off by default for release - being reworked)       // 2.7.9w: a hand the animation holds just above his skin is brought down onto it, its palm laid along it
        float handRestMax = 6.0f;   // ... from at most this far above (units) (2.7.9z: 6 - the thigh pose held it 2.5-4 above)
        float handTurnMax = 0.0f;   // 2.7.9z: the hand turned at the wrist to lie along his skin, at most this many degrees (2.7.9z2: 0 by default - the animation's own angle looked right)
    };
    PerfSettings& Perf();
    bool PerfSection();                           // its menu section (true = changed)
    // 2.7.9p: the menu reorganised - Performance and Hands are their own pages, the bulge's live settings are drawn on the During sex page,
    // the log tools on the Testing page; and every Performance setting is kept between game starts (Performance.ini)
    void __stdcall PerformancePage();
    void __stdcall HandsPage();
    void __stdcall PoseCorrectionsPage();
    bool BulgeLiveSection();
    void ToolsSection();
    void SavePerfIni();
    void LoadPerfIni();
    std::vector<RE::FormID> DuringIds();          // 2.6i: the men the During-sex update has seen this session
    float MorphSum(RE::Actor* a, const char* name);   // 2.5v: a body morph, all its keys added up   // 2.5v: a RaceMenu body morph (no model update)                    // the skin-blend ring is coloured here, straight on its material
}
