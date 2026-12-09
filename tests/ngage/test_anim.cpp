// Compressed animation playback: fixed-point ANPX and legacy ANPV must agree.
#include "Quaternion.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using fx::int32;
using fx::uint32;
#ifndef __always_inline
#define __always_inline inline
#endif
inline Real RealFromFileFloat(uint32 bits) { return fx::FromFloatBits(bits); }
#include "../../src/liberty/animation/AnimBlendSequence.h"

static int failures;
void fx::OverflowTrap(const char *what) { std::printf("overflow: %s\n", what); failures++; }
CAnimBlendSequence::CAnimBlendSequence() : type(0), numFrames(0), keyFrames(nullptr) {}
CAnimBlendSequence::~CAnimBlendSequence() {}

static void check(bool ok, const char *what) {
    if(!ok) { std::printf("FAIL: %s\n", what); failures++; }
}
static void u16(std::vector<uint8_t> &v, uint16_t x) {
    v.push_back(x & 255); v.push_back(x >> 8);
}
static void u32(std::vector<uint8_t> &v, uint32_t x) {
    for(int i = 0; i < 4; i++) v.push_back((x >> (8 * i)) & 255);
}
static void value(std::vector<uint8_t> &v, float x, bool fixed) {
    uint32_t bits;
    if(fixed) bits = (uint32_t)(int32_t)(x * 65536.0f);
    else std::memcpy(&bits, &x, sizeof(bits));
    u32(v, bits);
}
static bool same(const CVector &a, const CVector &b) {
    return a.x.raw == b.x.raw && a.y.raw == b.y.raw && a.z.raw == b.z.raw;
}
static bool same(const CQuaternion &a, const CQuaternion &b) {
    return a.x.raw == b.x.raw && a.y.raw == b.y.raw && a.z.raw == b.z.raw && a.w.raw == b.w.raw;
}

static std::vector<uint8_t> stream(bool fixed) {
    std::vector<uint8_t> v;
    value(v, 0.25f, fixed); value(v, 2.0f, fixed);
    value(v, 130.0f, fixed); value(v, -150.0f, fixed); value(v, 200.0f, fixed);
    value(v, 1.0f, fixed); value(v, 2.0f, fixed); value(v, 3.0f, fixed);
    u16(v, 1000); u16(v, 2000); u16(v, 3000);
    v.push_back(1); v.push_back(2); v.push_back(3);
    for(float x : { -140.0f, 160.0f, -210.0f }) {
        v.push_back(128); u16(v, 32768); value(v, x, fixed);
    }
    v.push_back(255); u16(v, 256);
    v.push_back(128); u16(v, 4000);
    v.push_back(128); u16(v, 5000);
    v.push_back(128); u16(v, 6000);
    v.push_back(128); u16(v, 128);
    v.push_back(1); v.push_back(255);
    v.push_back(32);
    return v;
}

int main() {
    const int flags = CAnimBlendPlayer::KF_ROT | CAnimBlendPlayer::KF_TRANS |
        CAnimBlendPlayer::FLAGS_HAS_TRANS_LARGE | CAnimBlendPlayer::FLAGS_HAS_ROT_Y |
        CAnimBlendPlayer::FLAGS_HAS_ROT_P | CAnimBlendPlayer::FLAGS_HAS_ROT_R |
        CAnimBlendPlayer::FLAGS_HAS_TRANS_ANY;
    std::vector<uint8_t> fixed = stream(true), legacy = stream(false);
    CAnimBlendSequence a, b;
    a.type = flags | ANIM_FIXED_VALUES; a.keyFrames = fixed.data(); a.numFrames = 3;
    b.type = flags; b.keyFrames = legacy.data(); b.numFrames = 3;
    auto ai = a.GetInitData(), bi = b.GetInitData();
    check(ai.endTime.raw == 2 * 65536 && ai.endTime.raw == bi.endTime.raw, "end time");
    check(same(ai.startTranslation, bi.startTranslation) && same(ai.endTranslation, bi.endTranslation), "metadata translations");
    check(ai.startTranslation.x.raw == 130 * 65536 && ai.endTranslation.z.raw == 3 * 65536, "metadata expected values");
    CAnimBlendPlayer p{}, q{};
    p.Init(a.keyFrames, a.type, a.numFrames); q.Init(b.keyFrames, b.type, b.numFrames);
    for(int frame = 0; frame < 5; frame++) {
        check(p.curFrame == q.curFrame && p.readOffset == q.readOffset, "frame position");
        check(p.nextDeltaTime.raw == q.nextDeltaTime.raw, "frame time");
        check(same(p.currentRotation, q.currentRotation) && same(p.nextRotation, q.nextRotation), "rotations");
        check(same(p.currentTranslation, q.currentTranslation) && same(p.nextTranslation, q.nextTranslation), "translations");
        if(frame == 1) {
            check(p.nextTranslation.x.raw == -140 * 65536 && p.nextTranslation.y.raw == 160 * 65536 &&
                p.nextTranslation.z.raw == -210 * 65536, "absolute translation escapes");
            check(p.nextDeltaTime.raw == 65536, "extended time and quaternion sign");
        }
        p.AdvanceFrame(); q.AdvanceFrame();
    }
    std::printf(failures ? "FAILED %d\n" : "ALL PASS\n", failures);
    return failures != 0;
}
