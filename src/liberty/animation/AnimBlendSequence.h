#pragma once

#include "Quaternion.h"

#ifdef MoveMemory
#undef MoveMemory	// windows shit
#endif
struct CAnimBlendPlayer {
	enum {
		KF_ROT = 1,
		KF_TRANS = 2,
		
		FLAGS_HAS_ROT_Y = 1 << 8,
		FLAGS_HAS_ROT_P = 1 << 9,
		FLAGS_HAS_ROT_R = 1 << 10,

		FLAGS_HAS_TRANS_X = 1 << 11,
		FLAGS_HAS_TRANS_Y = 1 << 12,
		FLAGS_HAS_TRANS_Z = 1 << 13,
		FLAGS_HAS_TRANS_ANY = 7 << 11,
		FLAGS_HAS_TRANS_LARGE = 1 << 14,
		FLAGS_QUAT0_NEG = 1 << 15
	};

	int32 type;
	void* keyFrames;
	int32 curFrame;
	int32 numFrames;
	CQuaternion currentRotation;
	CQuaternion nextRotation;
	CVector currentTranslation;
	CVector nextTranslation;

	unsigned readOffset;
	unsigned readOffset_initial;

	uint16_t predicted_y, predicted_p, predicted_r;
	Real predicted_tx = 0, predicted_ty = 0, predicted_tz = 0;
	Real nextDeltaTime;
	
	template <typename T>
	T read_unaligned(uint32_t ro) {
		T rv;
		for (unsigned i = 0; i < sizeof(T); i++) {
			((uint8_t*)&rv)[i] = ((uint8_t*)keyFrames)[ro];
			ro++;
		}
		readOffset = ro;
		return rv;
	}
	template <typename T>
	__always_inline T read() {
		if (!(readOffset & (sizeof(T) -1))) {
			return read_aligned<T>();
		} else {
			return read_unaligned<T>(readOffset);
		}
	}

	template <typename T>
	__always_inline T read_aligned() {
		T rv;
		rv = *(T*)((uint8_t*)keyFrames + readOffset);
		readOffset += sizeof(T);
		return rv;
	}

	// The packed deltas' scalings: on the N-Gage shifts and a multiply instead
	// of a fixed-point division per key frame (same values to within 1/65536).
#ifdef GTA_NGAGE
	static __always_inline Real div128(int32 v) { return Real::FromRaw(v * 512); }
	static __always_inline Real div256(int32 v) { return Real::FromRaw(v * 256); }
	// v/127 for |v| <= 127: 65536/127 in Q16 is 33818640.25
	static __always_inline Real div127(int32 v) { return Real::FromRaw((int32)(((int64)v * 33818640 + 0x8000) >> 16)); }
#else
	static __always_inline Real div128(int32 v) { return Real(v) / 128.f; }
	static __always_inline Real div256(int32 v) { return Real(v) / 256.f; }
	static __always_inline Real div127(int32 v) { return Real(v) / 127.f; }
#endif

	__always_inline CQuaternion fromSphericalFixed(uint16_t y, uint16_t p, uint16_t r) {
		CQuaternion q;
		#if defined(GTA_NGAGE)
			// y/p/r are fractions of a turn in 1/65536: the binary-angle sine
			// table takes them directly (<< 16 to its 2^32-per-turn scale)
			Real ys = Real::FromRaw(fx::SinBin((uint32)y << 16)), yc = Real::FromRaw(fx::SinBin(((uint32)y << 16) + 0x40000000u));
			Real ps = Real::FromRaw(fx::SinBin((uint32)p << 16)), pc = Real::FromRaw(fx::SinBin(((uint32)p << 16) + 0x40000000u));
			Real rs = Real::FromRaw(fx::SinBin((uint32)r << 16)), rc = Real::FromRaw(fx::SinBin(((uint32)r << 16) + 0x40000000u));
			q.w = yc * pc;
			q.x = yc * ps;
			q.y = ys * rc;
			q.z = ys * rs;
		#elif !defined(DC_SH4)
			q.w = cos((y / 65536.0f) * 2 * M_PI) * cos((p / 65536.0f) * 2 * M_PI);
			q.x = cos((y / 65536.0f) * 2 * M_PI) * sin((p / 65536.0f) * 2 * M_PI);
			q.y = sin((y / 65536.0f) * 2 * M_PI) * cos((r / 65536.0f) * 2 * M_PI);
			q.z = sin((y / 65536.0f) * 2 * M_PI) * sin((r / 65536.0f) * 2 * M_PI);
		#else
			register Real __ys __asm__("fr0");
			register Real __yc __asm__("fr1");
			register Real __ps __asm__("fr2");
			register Real __pc __asm__("fr3");
			register Real __rs __asm__("fr4");
			register Real __rc __asm__("fr5");

			__asm__ __volatile__( 
				R"(
					lds	%[y],fpul
					fsca fpul, dr0
					lds	%[p],fpul
					fsca fpul, dr2
					lds	%[r],fpul
					fsca fpul, dr4
				)"
				: "=f" (__ys), "=f" (__yc), "=f" (__ps), "=f" (__pc), "=f" (__rs), "=f" (__rc)
				: "0" (__ys), "1" (__yc), "2" (__ps), "3" (__pc), "4" (__rs), "5" (__rc), [y]"r"(y), [p]"r"(p), [r]"r"(r));
			
			q.w = __yc * __pc;
			q.x = __yc * __ps;
			q.y = __ys * __rc;
			q.z = __ys * __rs;
		#endif
		return q;
	}

	void AdvanceFrame() {
		if (++curFrame == numFrames){
			currentRotation = nextRotation;
			currentTranslation = nextTranslation;
			SeekToStart();
			return;
		}

		// rotation
		{
			currentRotation = nextRotation;
			
			// For rotation Y:
			if (type & FLAGS_HAS_ROT_Y) {
				uint8_t byteVal = read<uint8_t>();
				if (byteVal == 128) {
					predicted_y = read<uint16_t>();
				} else {
					int8_t diff = static_cast<int8_t>(byteVal);
					predicted_y += diff * 8;
				}
			}
			// For rotation P:
			if (type & FLAGS_HAS_ROT_P) {
				uint8_t byteVal = read<uint8_t>();
				if (byteVal == 128) {
					predicted_p = read<uint16_t>();
				} else {
					int8_t diff = static_cast<int8_t>(byteVal);
					predicted_p += diff * 8;
				}
			}
			// For rotation R:
			if (type & FLAGS_HAS_ROT_R) {
				uint8_t byteVal = read<uint8_t>();
				if (byteVal == 128) {
					predicted_r = read<uint16_t>();
				} else {
					int8_t diff = static_cast<int8_t>(byteVal);
					predicted_r += diff * 8;
				}
			}

			nextRotation = fromSphericalFixed(predicted_y, predicted_p, predicted_r);
		}

		// translation
		if (type & KF_TRANS) {
			currentTranslation = nextTranslation;
			if (type & FLAGS_HAS_TRANS_X) {
				uint8_t byteVal = read<uint8_t>();
				if (byteVal == 128) {
					uint16_t diff = read<uint16_t>();
					if (diff != 32768) {
						predicted_tx += div128(static_cast<int16_t>(diff));
					} else {
						predicted_tx = RealFromBaked(read<uint32_t>());
					}
				} else {
					int8_t diff = static_cast<int8_t>(byteVal);
					predicted_tx += div127(diff);
				}
			}
			// Translation Y:
			if (type & FLAGS_HAS_TRANS_Y) {
				uint8_t byteVal = read<uint8_t>();
				if (byteVal == 128) {
					uint16_t diff = read<uint16_t>();
					if (diff != 32768) {
						predicted_ty += div128(static_cast<int16_t>(diff));
					} else {
						predicted_ty = RealFromBaked(read<uint32_t>());
					}
				} else {
					int8_t diff = static_cast<int8_t>(byteVal);
					predicted_ty += div127(diff);
				}
			}
			// Translation Z:
			if (type & FLAGS_HAS_TRANS_Z) {
				uint8_t byteVal = read<uint8_t>();
				if (byteVal == 128) {
					uint16_t diff = read<uint16_t>();
					if (diff != 32768) {
						predicted_tz += div128(static_cast<int16_t>(diff));
					} else {
						predicted_tz = RealFromBaked(read<uint32_t>());
					}
				} else {
					int8_t diff = static_cast<int8_t>(byteVal);
					predicted_tz += div127(diff);
				}
			}
		
			nextTranslation = { predicted_tx, predicted_ty, predicted_tz };
		}
	
		// time delta + quaternion flips
		{
			uint8_t byteValPacked = read<uint8_t>();
			uint8_t byteVal = byteValPacked & 127;
			Real diff;
			if (byteVal == 127) {
				uint16_t fixed_diff = read<uint16_t>();
				diff = div256(fixed_diff);
			} else {
				diff = div256(byteVal);
			}
			nextDeltaTime = diff;

			if (byteValPacked & 128) {
				nextRotation = -nextRotation;
			}
		}
	}

	CQuaternion GetPrevRotation() {
		return currentRotation;
	}
	CQuaternion GetNextRotation() {
		return nextRotation;
	}
	Real GetNextTimeDelta() {
		return nextDeltaTime;
	}

	CVector GetPrevTranslation() {
		return currentTranslation;
	}
	CVector GetNextTranslationDelta() {
		return nextTranslation - currentTranslation;
	}

	void Init(void* kf, int32 tp, int nF) {
		keyFrames = kf;
		type = tp;
		numFrames = nF;

		SeekToStart();
		currentTranslation = nextTranslation;
		currentRotation = nextRotation;
	}

	void SeekToStart() {
		readOffset = 0;
		Real startTime = RealFromBaked(read_aligned<uint32_t>());
		Real endTime = RealFromBaked(read_aligned<uint32_t>());

		if (type & KF_TRANS) {
			CVector startTranslation;
			if (type & FLAGS_HAS_TRANS_LARGE) {
				startTranslation.x = RealFromBaked(read_aligned<uint32_t>());
				startTranslation.y = RealFromBaked(read_aligned<uint32_t>());
				startTranslation.z = RealFromBaked(read_aligned<uint32_t>());
				predicted_tx = startTranslation.x;
				predicted_ty = startTranslation.y;
				predicted_tz = startTranslation.z;

				CVector endTranslation;
				// Read final translation (may be used for verification or ignored)
				endTranslation.x = RealFromBaked(read_aligned<uint32_t>());
				endTranslation.y = RealFromBaked(read_aligned<uint32_t>());
				endTranslation.z = RealFromBaked(read_aligned<uint32_t>());
			} else {
				startTranslation.x = div128(read_aligned<int16_t>());
				startTranslation.y = div128(read_aligned<int16_t>());
				startTranslation.z = div128(read_aligned<int16_t>());
				predicted_tx = startTranslation.x;
				predicted_ty = startTranslation.y;
				predicted_tz = startTranslation.z;

				CVector endTranslation;
				// Read final translation (for completeness)
				endTranslation.x = div128(read_aligned<int16_t>());
				endTranslation.y = div128(read_aligned<int16_t>());
				endTranslation.z = div128(read_aligned<int16_t>());
			}

			nextTranslation = startTranslation;
		} else {
			CVector startTranslation = { 0, 0, 0 };
			CVector endTranslation = { 0, 0, 0 };
			nextTranslation = startTranslation;
		}

		predicted_y = read_aligned<uint16_t>();
		predicted_p = read_aligned<uint16_t>();
		predicted_r = read_aligned<uint16_t>();
		nextRotation = fromSphericalFixed(predicted_y, predicted_p, predicted_r);

		if (type & FLAGS_QUAT0_NEG) {
			nextRotation = -nextRotation;
		}

		nextDeltaTime = startTime;
		curFrame = 0;
	}
};


// The sequence of key frames of one animated node
class CAnimBlendSequence
{
	template <typename T>
	__always_inline T read_aligned(uint32_t &readOffset) {
		T rv;
		rv = *(T*)((uint8_t*)keyFrames + readOffset);
		readOffset += sizeof(T);
		return rv;
	}
public:
	enum {
		KF_ROT = 1,
		KF_TRANS = 2,
		
		FLAGS_HAS_ROT_Y = 1 << 8,
		FLAGS_HAS_ROT_P = 1 << 9,
		FLAGS_HAS_ROT_R = 1 << 10,

		FLAGS_HAS_TRANS_X = 1 << 11,
		FLAGS_HAS_TRANS_Y = 1 << 12,
		FLAGS_HAS_TRANS_Z = 1 << 13,
		FLAGS_HAS_TRANS_ANY = 7 << 11,
		FLAGS_HAS_TRANS_LARGE = 1 << 14,
		FLAGS_QUAT0_NEG = 1 << 15
	};
#ifdef GTA_NGAGE
	// 16 bytes, not 40 (3,700 sequences in ped.ifp): the name is a pointer into
	// the animation's name block, freed once the associations are made
	// (CAnimManager::NgFreeSequenceNames), and the key frames of an animation
	// share one block (CAnimManager::LoadAnimFile, CAnimBlendHierarchy::RemoveAnimSequences)
	uint16 type;
	uint16 numFrames;
#ifdef PED_SKIN
	int16 boneTag;
#endif
	char *name;
#else
	int32 type;
	char name[24];
	int32 numFrames;
#ifdef PED_SKIN
	int16 boneTag;
#endif
#endif
	void *keyFrames;


	struct InitData {
		CVector startTranslation, endTranslation;
		Real endTime;
	};

	__always_inline InitData GetInitData() {
		InitData rv;
		uint32_t readOffset = 0;

		Real startTime = RealFromBaked(read_aligned<uint32_t>(readOffset));
		rv.endTime = RealFromBaked(read_aligned<uint32_t>(readOffset));

		if (type & KF_TRANS) {
			if (type & FLAGS_HAS_TRANS_LARGE) {
                rv.startTranslation.x = RealFromBaked(read_aligned<uint32_t>(readOffset));
                rv.startTranslation.y = RealFromBaked(read_aligned<uint32_t>(readOffset));
                rv.startTranslation.z = RealFromBaked(read_aligned<uint32_t>(readOffset));

                // Read final translation (may be used for verification or ignored)
                rv.endTranslation.x = RealFromBaked(read_aligned<uint32_t>(readOffset));
                rv.endTranslation.y = RealFromBaked(read_aligned<uint32_t>(readOffset));
                rv.endTranslation.z = RealFromBaked(read_aligned<uint32_t>(readOffset));
            } else {
                rv.startTranslation.x = CAnimBlendPlayer::div128(read_aligned<int16_t>(readOffset));
                rv.startTranslation.y = CAnimBlendPlayer::div128(read_aligned<int16_t>(readOffset));
                rv.startTranslation.z = CAnimBlendPlayer::div128(read_aligned<int16_t>(readOffset));

                // Read final translation (for completeness)
                rv.endTranslation.x = CAnimBlendPlayer::div128(read_aligned<int16_t>(readOffset));
                rv.endTranslation.y = CAnimBlendPlayer::div128(read_aligned<int16_t>(readOffset));
                rv.endTranslation.z = CAnimBlendPlayer::div128(read_aligned<int16_t>(readOffset));
            }
		} else {
			rv.startTranslation = { 0, 0, 0 };
			rv.endTranslation = { 0, 0, 0 };
		}

		return rv;
	}


	CVector GetStartTranslation() {
		return GetInitData().startTranslation;
	}
	Real GetEndTime() {
		return GetInitData().endTime;
	}
	CVector GetEndTranslation() {
		return GetInitData().endTranslation;
	}

	CAnimBlendSequence(void);
#ifdef GTA_NGAGE
	// Not virtual: nothing derives from it. Saves the vtable pointer per
	// sequence, and avoids the MSVC-ABI virtual "vector deleting destructor"
	// behind delete[] sequences, which clang-cl (PC build) called without
	// the array cookie adjustment (heap assert when a cutscene ended).
	~CAnimBlendSequence(void);
#else
	virtual ~CAnimBlendSequence(void);
#endif
#ifndef GTA_NGAGE
	void SetName(char *name);
#endif

	bool HasTranslation(void) { return !!(type & KF_TRANS); }
	bool MoveMemory(void);

#ifdef PED_SKIN
	void SetBoneTag(int tag) { boneTag = tag; }
#endif
};
#if !defined(PED_SKIN) && !defined(GTA_NGAGE)
VALIDATE_SIZE(CAnimBlendSequence, 0x2C);
#endif
