#include <rw.h>
#include "ngasset.h"
#include <cstdio>
#include <cstring>
#include <vector>

void fx::OverflowTrap(const char *what) { std::fprintf(stderr, "fixed-point overflow: %s\n", what); }
FILE *_fcaseopen(const char *name, const char *mode) { return std::fopen(name, mode); }

static int failures;
#define CHECK(c) do { if(!(c)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while(0)

static void put32(std::vector<rw::uint8> &bytes, rw::uint32 value)
{
    for(int i = 0; i < 4; i++) bytes.push_back((value >> (8 * i)) & 0xff);
}

static std::vector<rw::uint8> makeTexture(rw::uint32 declaredSize)
{
    std::vector<rw::uint8> bytes;
    put32(bytes, rw::ID_STRUCT);
    put32(bytes, declaredSize);
    put32(bytes, 0x1803ffff);
    put32(bytes, NG_PLATFORM);
    put32(bytes, 0x1106);
    bytes.resize(12 + 80, 0);
    std::memcpy(&bytes[20], "sample", 6);
    bytes[12 + 72] = 1;
    bytes[12 + 73] = 1;
    bytes[12 + 74] = NG_TEX_RAW16;
    const rw::uint8 pixels[] = { 0x23, 0x01, 0x56, 0x04, 0x89, 0x07, 0xbc, 0x0a };
    bytes.insert(bytes.end(), pixels, pixels + sizeof(pixels));
    return bytes;
}

static void checkTexture(rw::Texture *texture)
{
    CHECK(texture != nullptr);
    if(!texture) return;
    CHECK(std::strcmp(texture->name, "sample") == 0);
    CHECK(texture->raster->width == 2 && texture->raster->height == 2);
    const rw::uint16 *pixels = (const rw::uint16*)texture->raster->lock(0, rw::Raster::LOCKREAD);
    CHECK(pixels != nullptr);
    if(pixels) CHECK(pixels[0] == 0x0123 && pixels[1] == 0x0456 && pixels[2] == 0x0789 && pixels[3] == 0x0abc);
    texture->raster->unlock(0);
    texture->destroy();
}

int main()
{
    CHECK(rw::Engine::init());
    rw::EngineOpenParams params = {};
    CHECK(rw::Engine::open(&params));
    CHECK(rw::Engine::start());

    auto bytes = makeTexture(88);
    auto original = bytes;
    rw::StreamMemory memory;
    memory.open(bytes.data(), (rw::uint32)bytes.size());
    checkTexture(rw::ngage::readNativeTexture(&memory));
    CHECK(memory.tell() == bytes.size());
    CHECK(bytes == original);

    rw::StreamFile file;
    file.file = std::tmpfile();
    CHECK(file.file != nullptr);
    if(file.file){
        CHECK(std::fwrite(bytes.data(), 1, bytes.size(), file.file) == bytes.size());
        std::rewind(file.file);
        checkTexture(rw::ngage::readNativeTexture(&file));
        CHECK(file.tell() == bytes.size());
        file.close();
    }

    for(rw::uint32 size : { 89u, 0xffffffffu }){
        auto truncated = makeTexture(size);
        memory.open(truncated.data(), (rw::uint32)truncated.size());
        CHECK(rw::ngage::readNativeTexture(&memory) == nullptr);
        CHECK(memory.eof());
    }

    rw::Engine::stop();
    rw::Engine::close();
    rw::Engine::term();
    return failures ? 1 : 0;
}
