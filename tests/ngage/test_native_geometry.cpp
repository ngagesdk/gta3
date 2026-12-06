#include <rw.h>
#include "ngasset_read.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

void fx::OverflowTrap(const char *what) { std::fprintf(stderr, "fixed-point overflow: %s\n", what); }
FILE *_fcaseopen(const char *name, const char *mode) { return std::fopen(name, mode); }

static int failures;
#define CHECK(c) do { if(!(c)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while(0)

static void put16(std::vector<rw::uint8> &b, unsigned v) { b.push_back(v & 255); b.push_back((v >> 8) & 255); }
static void put32(std::vector<rw::uint8> &b, unsigned v) { for(int i = 0; i < 4; i++) b.push_back((v >> (8 * i)) & 255); }

static std::vector<rw::uint8> makeGeometry(bool trainShape = false)
{
    const int vertices = trainShape ? 2012 : 1800, triangles = trainShape ? 1396 : 1200;
    const int meshVertices = vertices / 2, meshTriangles = triangles / 2;
    std::vector<rw::uint8> b;
    put32(b, NG_PLATFORM); put16(b, NG_GEO_VERSION);
    put16(b, NG_GEO_TEXTURED | NG_GEO_NORMALS | (trainShape ? 0 : NG_GEO_PRELIT | NG_GEO_SKIN));
    b.push_back(8); b.push_back(10);
    put16(b, 2); put16(b, vertices); put16(b, 0); put32(b, triangles);
    put16(b, 0); put16(b, 0); put16(b, meshVertices); put16(b, meshTriangles);
    put16(b, 1); put16(b, meshVertices); put16(b, meshVertices); put16(b, meshTriangles);
    for(int i = 0; i < vertices * 3; i++) put16(b, i % 30000);
    for(int i = 0; i < vertices * 2; i++) put16(b, (i * 3) % 30000);
    if(!trainShape) for(int i = 0; i < vertices; i++) b.push_back(i % 256);
    for(int i = 0; i < vertices * 3; i++) b.push_back(i % 128);
    if(!trainShape){
        for(int i = 0; i < vertices * 4; i++) b.push_back(i % 4);
        for(int i = 0; i < vertices * 4; i++) b.push_back(i % 256);
    }
    for(int i = 0; i < triangles * 3; i++) put16(b, i % meshVertices);
    return b;
}

static rw::MemoryFunctions original;
static std::map<void*, size_t> live;
static size_t limit, largest;
static void *trackedMalloc(size_t size, rw::uint32 hint)
{
    if(size > largest) largest = size;
    if(limit && size > limit) return nullptr;
    void *p = original.rwmalloc(size, hint);
    if(p) live[p] = size;
    return p;
}
static void trackedFree(void *p)
{
    if(p) live.erase(p);
    original.rwfree(p);
}

static void checkView(const ng::GeometryView &a, const ng::GeometryView &b)
{
    CHECK(a.flags == b.flags && a.posShift == b.posShift && a.uvShift == b.uvShift);
    CHECK(a.numMeshes == b.numMeshes && a.numVerts == b.numVerts && a.totalTris == b.totalTris);
    CHECK(std::memcmp(a.meshes, b.meshes, a.numMeshes * 8) == 0);
    CHECK(std::memcmp(a.pos, b.pos, a.numVerts * 6) == 0);
    CHECK(std::memcmp(a.uv, b.uv, a.numVerts * 4) == 0);
    CHECK((a.light == nullptr) == (b.light == nullptr));
    if(a.light && b.light) CHECK(std::memcmp(a.light, b.light, a.numVerts) == 0);
    CHECK(std::memcmp(a.normals, b.normals, a.numVerts * 3) == 0);
    CHECK((a.bones == nullptr) == (b.bones == nullptr));
    CHECK((a.weights == nullptr) == (b.weights == nullptr));
    if(a.bones && b.bones) CHECK(std::memcmp(a.bones, b.bones, a.numVerts * 4) == 0);
    if(a.weights && b.weights) CHECK(std::memcmp(a.weights, b.weights, a.numVerts * 4) == 0);
    CHECK(std::memcmp(a.idx, b.idx, a.totalTris * 6) == 0);
    CHECK(a.Mesh(1).firstVert == b.Mesh(1).firstVert && a.FirstTri(1) == b.FirstTri(1));
}

int main(int argc, char **argv)
{
    CHECK(rw::Engine::init());
    rw::EngineOpenParams params = {};
    CHECK(rw::Engine::open(&params));
    CHECK(rw::Engine::start());
    original = rw::Engine::memfuncs;
    rw::Engine::memfuncs.rwmalloc = trackedMalloc;
    rw::Engine::memfuncs.rwfree = trackedFree;

    auto bytes = makeGeometry();
    ng::GeometryView expected;
    CHECK(ng::ParseGeometry(bytes.data(), bytes.size(), expected));
    rw::Geometry geo = {};
    rw::StreamMemory memory;
    memory.open(bytes.data(), (rw::uint32)bytes.size());
    limit = 13612; largest = 0;
    CHECK(rw::ngage::readNativeData(&memory, (rw::int32)bytes.size(), &geo, 0, 0) == &memory);
    auto *h = (rw::ngage::InstanceDataHeader*)geo.instData;
    CHECK(h && h->split && h->view && h->size == bytes.size());
    CHECK(largest <= limit && memory.tell() == bytes.size());
    if(h && h->view){
        auto *view = (ng::GeometryView*)h->view;
        checkView(expected, *view);
        std::vector<rw::uint8> originalBytes = bytes;
        std::memset(bytes.data(), 0, bytes.size());
        ng::GeometryView originalView;
        CHECK(ng::ParseGeometry(originalBytes.data(), originalBytes.size(), originalView));
        checkView(originalView, *view);
        bytes = originalBytes;
    }
    rw::ngage::destroyNativeData(&geo, 0, 0);
    CHECK(geo.instData == nullptr && live.empty());

    auto train = makeGeometry(true);
    CHECK(ng::ParseGeometry(train.data(), train.size(), expected));
    memory.open(train.data(), (rw::uint32)train.size());
    largest = 0;
    CHECK(rw::ngage::readNativeData(&memory, (rw::int32)train.size(), &geo, 0, 0) == &memory);
    h = (rw::ngage::InstanceDataHeader*)geo.instData;
    CHECK(h && h->split && h->view && largest == 12072 && memory.tell() == train.size());
    if(h && h->view) checkView(expected, *(ng::GeometryView*)h->view);
    rw::ngage::destroyNativeData(&geo, 0, 0);
    CHECK(geo.instData == nullptr && live.empty());

    if(argc > 1){
        FILE *input = std::fopen(argv[1], "rb");
        CHECK(input != nullptr);
        if(input){
            CHECK(std::fseek(input, 0, SEEK_END) == 0);
            long length = std::ftell(input);
            CHECK(length > 0);
            std::rewind(input);
            if(length > 0){
                std::vector<rw::uint8> payload((size_t)length);
                CHECK(std::fread(payload.data(), 1, payload.size(), input) == payload.size());
                bool parsed = ng::ParseGeometry(payload.data(), payload.size(), expected);
                CHECK(parsed);
                if(parsed){
                    memory.open(payload.data(), (rw::uint32)payload.size());
                    largest = 0;
                    CHECK(rw::ngage::readNativeData(&memory, (rw::int32)payload.size(), &geo, 0, 0) == &memory);
                    h = (rw::ngage::InstanceDataHeader*)geo.instData;
                    CHECK(h && h->split && h->view && largest == 12072 && memory.tell() == payload.size());
                    if(h && h->view) checkView(expected, *(ng::GeometryView*)h->view);
                    rw::ngage::destroyNativeData(&geo, 0, 0);
                    CHECK(geo.instData == nullptr && live.empty());
                }
            }
            std::fclose(input);
        }
    }

    limit = 0; largest = 0;
    rw::StreamFile file;
    file.file = std::tmpfile();
    CHECK(file.file != nullptr);
    if(file.file){
        CHECK(std::fwrite(bytes.data(), 1, bytes.size(), file.file) == bytes.size());
        std::rewind(file.file);
        CHECK(rw::ngage::readNativeData(&file, (rw::int32)bytes.size(), &geo, 0, 0) == &file);
        h = (rw::ngage::InstanceDataHeader*)geo.instData;
        CHECK(h && !h->split && h->view && file.tell() == bytes.size());
        if(h && h->view){
            CHECK(ng::ParseGeometry(bytes.data(), bytes.size(), expected));
            checkView(expected, *(ng::GeometryView*)h->view);
        }
        rw::ngage::destroyNativeData(&geo, 0, 0);
        CHECK(live.empty());
        file.close();
    }
    rw::Engine::memfuncs = original;
    rw::Engine::stop();
    rw::Engine::close();
    rw::Engine::term();
    return failures ? 1 : 0;
}
