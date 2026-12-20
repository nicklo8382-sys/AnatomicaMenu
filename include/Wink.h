#pragma once
#include "PCH.h"

namespace Wink {
    // Registers the AnatomicaNative Papyrus functions and starts the per-frame bone updater.
    void Register();
    // Forget all actors (save loaded / new game).
    void Reset();
    // current after-sex gape the movement code is following (0 if untracked) - for the Status page
    float GapeOf(RE::FormID id);
    // how far a clench has closed him right now (0-1): the gape engine takes it off the gape morph, because the anus
    // bones are also driven by physics mods (CBPC / SMP), which overwrite a clench done on the bones alone
    float ClosureNow(RE::FormID id);
    // Testing page: a clench right now (only for a man the movement code is already following)
    bool TestClench(RE::Actor* a);
    // the DLL gape engine talks to the movement code directly (same as the script's SetGape / Blink)
    void SetGapeNow(RE::Actor* a, float g);
    void BlinkNow(RE::Actor* a);

    // 2.7.4 Direct: the whole visible opening moved with the four rim bones instead of the Anatomica Gape / Pout body
    // morphs (no body rebuilds). open = gape units (1.0 = the bones 2 units out, exactly what the Gape morph does),
    // pout = the Pout morph's amount (+ out / - in along the canal), wink = the after-sex gape the breathing / clench
    // work on (the same value SetGapeNow gets). Sent every tick while there is something to show; stops after 3 s.
    void SetDirect(RE::Actor* a, float open, float pout, float wink);
    void StopDirect(RE::FormID id);                // back to the morphs (the bones put back where they were)
    void OnPosed(RE::Actor* a);                    // the actor's animation update has just posed him: the bones now
    bool AnyDirect();                              // anyone being moved this way (cheap, every frame)
    float DirectOpen(RE::FormID id);               // the opening the bones carry right now (gape units)
    float DirectAsked(RE::FormID id);   // 2.7.4e: the outward move the bones carry now (mesh units, after breathing / clench)
    // 2.7.4d: each side opened to his partner's shaft on that side (right, up, left, down of his hole - world directions
    // rt / up), gape units per side; on top of SetDirect's even opening
    void SetDirectFit(RE::Actor* a, const RE::NiPoint3& rt, const RE::NiPoint3& up, const float fit[4]);
}
