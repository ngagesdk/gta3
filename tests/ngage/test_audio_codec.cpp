// test_audio_codec.cpp - sound core (src/ngage/audio): IMA ADPCM codec, mixer, sound bank cache.
//   test_audio_codec [file.wav reference.s16]  - also checks a WAV IMA file
//   against a reference decode (e.g. `ffmpeg -i file.wav -f s16le ref.s16`).
#include "ima_adpcm.h"
#include "mixer.h"
#include "sfx_cache.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

static int failures;
#define CHECK(c, ...) do { if(!(c)) { failures++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while(0)

static std::vector<unsigned char> ReadFile(const char *p)
{
	std::vector<unsigned char> b;
	if(FILE *f = std::fopen(p, "rb")) {
		std::fseek(f, 0, SEEK_END); b.resize(std::ftell(f)); std::fseek(f, 0, SEEK_SET);
		if(std::fread(b.data(), 1, b.size(), f) != b.size()) b.clear();
		std::fclose(f);
	}
	return b;
}

static unsigned U32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }
static unsigned U16(const unsigned char *p) { return p[0] | p[1] << 8; }

static void TestRoundTrip()
{
	const int N = 505 * 6 + 100, B = 256;
	std::vector<int16_t> in(N), out;
	for(int i = 0; i < N; i++)
		in[i] = (int16_t)(12000 * std::sin(i * 0.07) + 6000 * std::sin(i * 0.31));
	std::vector<uint8_t> blk(B);
	double err = 0, sig = 0;
	for(int o = 0; o < N; o += 505) {
		int n = N - o < 505 ? N - o : 505;
		int bytes = ng::ImaEncodeBlock(&in[o], n, B, blk.data());
		CHECK(bytes == (n == 505 ? B : 4 + n / 2), "block bytes %d for %d samples", bytes, n);
		std::vector<int16_t> dec(505);
		int m = ng::ImaDecodeBlock(blk.data(), bytes, dec.data());
		CHECK(m >= n, "decoded %d of %d", m, n);
		for(int i = 0; i < n; i++) { double d = dec[i] - in[o + i]; err += d * d; sig += (double)in[o + i] * in[o + i]; }
		// range decode equals full decode
		std::vector<int16_t> part(100);
		int r = ng::ImaDecodeBlockRange(blk.data(), bytes, 37, 100, part.data());
		CHECK(r == (m - 37 < 100 ? m - 37 : 100), "range count %d", r);
		CHECK(std::memcmp(part.data(), &dec[37], r * 2) == 0, "range decode differs");
	}
	double snr = 10 * std::log10(sig / (err > 0 ? err : 1));
	CHECK(snr > 25, "round-trip SNR %.1f dB", snr);
	std::printf("round trip: SNR %.1f dB\n", snr);
	uint8_t bad[8] = { 0, 0, 99, 0, 0, 0, 0, 0 };
	int16_t tmp[16];
	CHECK(ng::ImaDecodeBlock(bad, 8, tmp) == 0, "bad step index accepted");
}

static void TestWav(const char *wav, const char *ref)
{
	std::vector<unsigned char> w = ReadFile(wav), r = ReadFile(ref);
	CHECK(w.size() > 44 && !r.empty(), "cannot read %s / %s", wav, ref);
	if(w.size() <= 44) return;
	size_t o = 12; int block = 0; const unsigned char *data = nullptr; size_t dataLen = 0;
	while(o + 8 <= w.size()) {
		unsigned id = U32(&w[o]), len = U32(&w[o + 4]);
		if(id == 0x20746d66) { CHECK(U16(&w[o + 8]) == 0x11 && U16(&w[o + 10]) == 1, "not mono IMA"); block = U16(&w[o + 20]); }
		if(id == 0x61746164) { data = &w[o + 8]; dataLen = len; }
		o += 8 + len + (len & 1);
	}
	CHECK(block > 4 && data, "no fmt/data");
	if(!data || block <= 4) return;
	std::vector<int16_t> pcm;
	std::vector<int16_t> tmp(ng::ImaBlockSamples(block));
	for(size_t p = 0; p < dataLen; p += block) {
		int bytes = (int)(dataLen - p < (size_t)block ? dataLen - p : block);
		int n = ng::ImaDecodeBlock(data + p, bytes, tmp.data());
		pcm.insert(pcm.end(), tmp.begin(), tmp.begin() + n);
	}
	size_t refN = r.size() / 2, cmp = refN < pcm.size() ? refN : pcm.size(), diff = 0;
	for(size_t i = 0; i < cmp; i++) diff += pcm[i] != (int16_t)U16(&r[2 * i]);
	CHECK(diff == 0 && cmp + 1010 >= refN, "%zu of %zu samples differ (ours %zu, ref %zu)", diff, cmp, pcm.size(), refN);
	std::printf("%s: %zu samples, %zu differ from the reference\n", wav, cmp, diff);
}

// Encode n samples into 256-byte blocks (as the baker stores sounds).
static std::vector<uint8_t> Encode(const std::vector<int16_t> &pcm)
{
	std::vector<uint8_t> out;
	uint8_t blk[256];
	for(size_t o = 0; o < pcm.size(); o += 505) {
		int n = (int)(pcm.size() - o < 505 ? pcm.size() - o : 505);
		int b = ng::ImaEncodeBlock(&pcm[o], n, 256, blk);
		out.insert(out.end(), blk, blk + b);
	}
	return out;
}

static void TestMixer()
{
	// a 1000-sample ramp-ish tone at 8 kHz
	const int N = 1000;
	std::vector<int16_t> pcm(N);
	for(int i = 0; i < N; i++) pcm[i] = (int16_t)(8000 * std::sin(i * 0.05));
	std::vector<uint8_t> enc = Encode(pcm);
	std::vector<int16_t> dec(N + 505);
	for(size_t o = 0, k = 0; o < enc.size(); o += 256, k += 505) {
		int b = (int)(enc.size() - o < 256 ? enc.size() - o : 256);
		ng::ImaDecodeBlock(&enc[o], b, &dec[k]);
	}
	ng::Sound snd = { enc.data(), (uint32_t)enc.size(), (uint32_t)N, 8000 };
	ng::Mixer mx(8000);

	// 1:1 playback at full volume = decoded data * 16129/16384
	ng::Voice &v = mx.GetVoice(0);
	v.Start(snd, 8000, 127, 0, -1, 1);
	std::vector<int16_t> out(N + 200);
	mx.Mix(out.data(), (int)out.size());
	int bad = 0;
	for(int i = 0; i < N; i++) bad += out[i] != (int16_t)((dec[i] * 16129) >> 14);
	CHECK(bad == 0, "1:1 playback: %d samples differ", bad);
	CHECK(!v.Playing(), "voice still playing after its end");
	bad = 0;
	for(int i = N; i < (int)out.size(); i++) bad += out[i] != 0;
	CHECK(bad == 0, "output after the end not silent");

	// double frequency: done after N/2 output samples
	v.Start(snd, 16000, 127, 0, -1, 1);
	mx.Mix(out.data(), N / 2 - 1);
	CHECK(v.Playing(), "double-speed voice stopped early");
	mx.Mix(out.data(), 2);
	CHECK(!v.Playing(), "double-speed voice did not stop at N/2");

	// loop region 200..600 three times: 200 + 3*400 ... then the tail 600..1000
	v.Start(snd, 8000, 127, 200, 600, 3);
	int played = 0;
	while(v.Playing() && played < 10000) { mx.Mix(out.data(), 1); played++; }
	// region 3 times, then the tail once; the last Mix call only detects the end
	CHECK(played == 200 + 3 * 400 + 400 + 1, "loop x3 played %d samples", played);

	// endless loop keeps playing; volume 0 is silent but advances
	v.Start(snd, 8000, 0, 0, -1, 0);
	out.resize(5000);
	mx.Mix(out.data(), 5000);
	CHECK(v.Playing(), "endless loop stopped");
	bad = 0;
	for(int i = 0; i < 5000; i++) bad += out[i] != 0;
	CHECK(bad == 0, "volume 0 not silent");
	v.Stop();

	// master volume halves the output
	mx.SetMasterVolume(64, 127);
	v.Start(snd, 8000, 127, 0, -1, 1);
	mx.Mix(out.data(), 100);
	CHECK(out[30] == (int16_t)((dec[30] * 127 * 64) >> 14), "master volume");
	mx.SetMasterVolume(127, 127);
	v.Stop();

	// stream: write a WAV IMA file and play it back through the mixer
	const char *path = "test_audio_codec_stream.wav";
	if(FILE *f = std::fopen(path, "wb")) {
		auto u32 = [&](uint32_t x) { std::fwrite(&x, 4, 1, f); };
		auto u16 = [&](uint16_t x) { std::fwrite(&x, 2, 1, f); };
		std::fwrite("RIFF", 1, 4, f); u32(36 + 4 + (uint32_t)enc.size()); std::fwrite("WAVE", 1, 4, f);
		std::fwrite("fmt ", 1, 4, f); u32(20); u16(0x11); u16(1); u32(8000); u32(4055); u16(256); u16(4); u16(2); u16(505);
		std::fwrite("data", 1, 4, f); u32((uint32_t)enc.size()); std::fwrite(enc.data(), 1, enc.size(), f);
		std::fclose(f);
	}
	ng::Stream &st = mx.GetStream(0);
	CHECK(st.Open(path), "stream open");
	CHECK(st.LengthMs() == (uint32_t)(N * 1000 / 8000), "stream length %u ms", st.LengthMs());
	st.SetVolume(127);
	st.Play(true);
	mx.Mix(out.data(), N + 10);
	bad = 0;
	for(int i = 0; i < N; i++) bad += out[i] != (int16_t)((dec[i] * 16129) >> 14);
	CHECK(bad == 0, "stream playback: %d samples differ", bad);
	CHECK(!st.Playing() && st.Finished(), "stream did not finish");
	CHECK(st.Seek(62) && st.PositionMs() == 62, "seek");
	st.Close();
	std::remove(path);

	// a stream longer than the 8 KB read-ahead ring: serviced every 256
	// samples it plays bit-exactly; without Service() it starves (silence,
	// position held) and resumes once serviced
	{
		const int L = 40000;   // ~20 KB of ADPCM
		std::vector<int16_t> lp(L);
		for(int i = 0; i < L; i++) lp[i] = (int16_t)(9000 * std::sin(i * 0.013) + 3000 * std::sin(i * 0.21));
		std::vector<uint8_t> le = Encode(lp);
		std::vector<int16_t> ld(L + 505);
		for(size_t o = 0, k = 0; o < le.size(); o += 256, k += 505) {
			int b = (int)(le.size() - o < 256 ? le.size() - o : 256);
			ng::ImaDecodeBlock(&le[o], b, &ld[k]);
		}
		const char *lpath = "test_audio_codec_long.wav";
		if(FILE *f = std::fopen(lpath, "wb")) {
			auto u32 = [&](uint32_t x) { std::fwrite(&x, 4, 1, f); };
			auto u16 = [&](uint16_t x) { std::fwrite(&x, 2, 1, f); };
			std::fwrite("RIFF", 1, 4, f); u32(36 + 4 + (uint32_t)le.size()); std::fwrite("WAVE", 1, 4, f);
			std::fwrite("fmt ", 1, 4, f); u32(20); u16(0x11); u16(1); u32(8000); u32(4055); u16(256); u16(4); u16(2); u16(505);
			std::fwrite("data", 1, 4, f); u32((uint32_t)le.size()); std::fwrite(le.data(), 1, le.size(), f);
			std::fclose(f);
		}
		ng::Stream &ls = mx.GetStream(1);
		CHECK(ls.Open(lpath), "long stream open");
		ls.SetVolume(127);
		ls.Play(true);
		std::vector<int16_t> lo(L + 512);
		for(int o = 0; o < L + 256; o += 256) { mx.Service(); mx.Mix(&lo[o], 256); }
		int lbad = 0;
		for(int i = 0; i < L; i++) lbad += lo[i] != (int16_t)((ld[i] * 16129) >> 14);
		CHECK(lbad == 0 && ls.Starved() == 0, "serviced long stream: %d samples differ, starved %d", lbad, ls.Starved());
		CHECK(ls.Seek(0), "long seek");
		ls.Play(true);
		std::vector<int16_t> lo2(30000);
		mx.Mix(lo2.data(), 30000);                    // no Service(): the 8 KB ring runs dry
		uint32_t held = ls.PositionMs();
		CHECK(ls.Starved() > 0 && ls.Playing(), "unserviced stream should starve but keep playing");
		// Seek() prefills one read budget: 2 KB = 8 blocks x 505 samples = 505 ms at 8 kHz
		CHECK(held >= 450 && held <= 560, "starved position %u ms (expected ~505 ms: one 2 KB read)", held);
		mx.Service();
		mx.Mix(lo2.data(), 1000);
		CHECK(ls.PositionMs() > held, "stream did not resume after Service()");
		ls.Close();
		std::remove(lpath);
	}
	std::printf("mixer: voices, pitch, loops, volume, stream ok\n");
}

// Synthetic bank: sound i is (i % 7 + 1) * 1000 + 13*i bytes of the byte value i & 0xFF.
static bool InUse(int sfx, void *user) { return sfx == *(int *)user; }

static void TestCache(const char *sdtPath, const char *rawPath)
{
	bool synthetic = sdtPath == nullptr;
	const char *sdt = synthetic ? "test_audio_codec_bank.sdt" : sdtPath, *raw = synthetic ? "test_audio_codec_bank.raw" : rawPath;
	const int N = 200;
	if(synthetic) {
		FILE *fs = std::fopen(sdt, "wb"), *fr = std::fopen(raw, "wb");
		NgSfxHeader h = { NG_SFX_MAGIC, NG_SFX_VERSION, NG_SFX_BLOCK, N };
		std::fwrite(&h, sizeof(h), 1, fs);
		uint32_t off = 0;
		for(int i = 0; i < N; i++) {
			uint32_t n = (uint32_t)((i % 7 + 1) * 1000 + 13 * i);
			NgSfxEntry e = { off, n, 8000, n * 2 - 7, 0, -1 };
			std::fwrite(&e, sizeof(e), 1, fs);
			std::vector<uint8_t> d(n, (uint8_t)(i & 0xFF));
			std::fwrite(d.data(), 1, n, fr);
			off += n;
		}
		std::fclose(fs); std::fclose(fr);
	}
	std::vector<uint8_t> pool(64 * 1024);
	ng::SfxCache c;
	CHECK(c.Open(sdt, raw, pool.data(), (uint32_t)pool.size()), "cache open %s", sdt);
	if(c.Count() == 0) return;
	FILE *fr = std::fopen(raw, "rb");
	int bad = 0, failed = 0, playing = 3;
	const uint8_t *p3 = c.Load(3, InUse, &playing);
	std::vector<uint8_t> keep3(p3, p3 + c.Entry(3)->bytes);
	for(int pass = 0; pass < 2; pass++)
		for(int i = 0; i < c.Count(); i++) {
			const NgSfxEntry *e = c.Entry(i);
			if(e->bytes == 0 || e->bytes > pool.size()) continue;
			const uint8_t *d = c.Load(i, InUse, &playing);
			if(!d) { failed++; continue; }
			std::vector<uint8_t> ref(e->bytes);
			std::fseek(fr, (long)e->offset, SEEK_SET);
			if(std::fread(ref.data(), 1, e->bytes, fr) != e->bytes || std::memcmp(d, ref.data(), e->bytes)) bad++;
			CHECK(c.ResidentBytes() <= pool.size(), "resident bytes over the pool");
		}
	std::fclose(fr);
	CHECK(bad == 0 && failed == 0, "cache: %d wrong, %d failed loads", bad, failed);
	CHECK(c.IsLoaded(3) && std::memcmp(c.Data(3), keep3.data(), keep3.size()) == 0, "playing sound 3 was evicted or overwritten");
	CHECK(c.Load(-1, nullptr, nullptr) == nullptr && c.Load(c.Count(), nullptr, nullptr) == nullptr, "bad index loaded");
	std::printf("cache %s: %d sounds through a 64 KB pool, %d loads\n", synthetic ? "synthetic" : sdt, c.Count(), c.Loads());
	c.Close();
	if(synthetic) { std::remove(sdt); std::remove(raw); }
}

int main(int argc, char **argv)
{
	TestRoundTrip();
	TestMixer();
	TestCache(nullptr, nullptr);
	if(const char *bank = std::getenv("NG_SFX_BANK")) {   // directory with sfx.sdt/sfx.raw
		std::string d(bank);
		TestCache((d + "/sfx.sdt").c_str(), (d + "/sfx.raw").c_str());
	}
	if(argc > 2) TestWav(argv[1], argv[2]);
	std::printf(failures ? "FAILED\n" : "ALL PASS\n");
	return failures != 0;
}
