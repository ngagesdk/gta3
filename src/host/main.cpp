#include "nrenderer.h"
extern "C" {
#include "city.h"
}
#include <SDL3/SDL.h>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

void fx::OverflowTrap(const char *what)
{
    std::fprintf(stderr, "fixed-point overflow: %s\n", what);
    std::abort();
}

namespace {

struct Scene
{
    host::NRenderer renderer;
    std::vector<RwV3d> positions;
    std::vector<rd::int32> uv;
    std::vector<rd::VCache> scratch;
    std::array<std::uint16_t, 64 * 64> texture;
    std::array<rd::ScreenVertex, 256 * 3> batch;
    rd::GeometryPipeline pipeline;
    bool failed = false;

    Scene() : positions(CITY_NVERTS), uv(CITY_NVERTS * 2), scratch(CITY_NVERTS), pipeline(scratch.data(), CITY_NVERTS)
    {
        city_build();
        city_texture444(texture.data());
        for(int i = 0; i < CITY_NVERTS; ++i) {
            positions[i] = {Real(city_pos[i * 3]), Real(city_pos[i * 3 + 1]), Real(city_pos[i * 3 + 2])};
            uv[i * 2] = int(city_uv[i * 2]) * 65536;
            uv[i * 2 + 1] = int(city_uv[i * 2 + 1]) * 65536;
        }
    }

    static void Flush(rd::TriSink &sink)
    {
        Scene &scene = *static_cast<Scene *>(sink.user);
        const char *error = nullptr;
        if(!scene.renderer.DrawTriangles(sink.buf, sink.count, error)) {
            std::fprintf(stderr, "rasterizer: %s\n", error);
            scene.failed = true;
        }
        sink.count = 0;
    }

    bool Draw(int x, int y)
    {
        const char *error = nullptr;
        if(!renderer.SetStates(host::NRenderer::ColorWrite | host::NRenderer::DepthEnable |
                               host::NRenderer::DepthWrite | host::NRenderer::TextureEnable, error) ||
           !renderer.SetTexture(texture.data(), 64, 64, error)) {
            std::fprintf(stderr, "rasterizer: %s\n", error);
            return false;
        }
        renderer.Clear(0x507090, 0);
        rd::Camera camera;
        rd::Viewport viewport;
        camera.Setup(CVector(x, y, 35), CVector(0, 1, Real(-0.15)), CVector(0, 0, 1), viewport);
        rd::Mesh mesh = {positions.data(), uv.data(), nullptr, CITY_NVERTS, city_idx, CITY_MAX_BLD * CITY_TRIS_PER};
        rd::TriSink sink = {batch.data(), int(batch.size() / 3), 0, Flush, this, 0};
        failed = false;
        pipeline.m_stats.Clear();
        if(pipeline.DrawMesh(camera, nullptr, mesh, sink, rd::kCullBack) < 0) {
            std::fprintf(stderr, "geometry scratch buffer too small\n");
            return false;
        }
        Flush(sink);
        if(sink.dropped) {
            std::fprintf(stderr, "geometry pipeline dropped %d triangles\n", sink.dropped);
            return false;
        }
        return !failed;
    }
};

bool ParseFrames(int argc, char **argv, long &frames, bool &benchmark)
{
    if(argc == 1) return true;
    if(argc != 3) return false;
    benchmark = std::strcmp(argv[1], "--benchmark") == 0;
    if(!benchmark && std::strcmp(argv[1], "--frames") != 0) return false;
    char *end = nullptr;
    errno = 0;
    frames = std::strtol(argv[2], &end, 10);
    return errno == 0 && end != argv[2] && *end == '\0' && frames > 0 && frames <= 100000;
}

} // namespace

int main(int argc, char **argv)
{
    long frames = 0;
    bool benchmark = false;
    if(!ParseFrames(argc, argv, frames, benchmark)) {
        std::fprintf(stderr, "usage: gta3_host [--frames count | --benchmark count]\n");
        return 2;
    }
    if(!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window *window = nullptr;
    SDL_Renderer *display = nullptr;
    SDL_Texture *screen = nullptr;
    int result = 1;
    if(!SDL_CreateWindowAndRenderer("N-Gage geometry prototype - arrows move, Esc quits", 528, 624,
                                    SDL_WINDOW_RESIZABLE, &window, &display)) {
        std::fprintf(stderr, "window creation failed: %s\n", SDL_GetError());
    } else if(!SDL_SetRenderLogicalPresentation(display, host::NRenderer::Width, host::NRenderer::Height,
                                                 SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
        std::fprintf(stderr, "logical presentation failed: %s\n", SDL_GetError());
    } else if(!(screen = SDL_CreateTexture(display, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                            host::NRenderer::Width, host::NRenderer::Height))) {
        std::fprintf(stderr, "screen texture creation failed: %s\n", SDL_GetError());
    } else if(!SDL_SetTextureScaleMode(screen, SDL_SCALEMODE_NEAREST)) {
        std::fprintf(stderr, "texture scale mode failed: %s\n", SDL_GetError());
    } else {
        Scene scene;
        std::array<std::uint32_t, host::NRenderer::Width * host::NRenderer::Height> pixels;
        int x = 0, y = -100;
        long drawn = 0;
        bool running = true;
        const Uint64 start = SDL_GetPerformanceCounter();
        result = 0;
        while(running && (frames == 0 || drawn < frames)) {
            SDL_Event event;
            while(SDL_PollEvent(&event)) {
                if(event.type == SDL_EVENT_QUIT || (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE)) running = false;
            }
            if(!running) break;
            if(!frames) {
                const bool *keys = SDL_GetKeyboardState(nullptr);
                if(keys[SDL_SCANCODE_LEFT] && x > -350) --x;
                if(keys[SDL_SCANCODE_RIGHT] && x < 350) ++x;
                if(keys[SDL_SCANCODE_UP] && y < 350) ++y;
                if(keys[SDL_SCANCODE_DOWN] && y > -350) --y;
            }
            if(!scene.Draw(x, y)) { result = 1; break; }
            const std::uint16_t *src = scene.renderer.Pixels();
            std::uint32_t checksum = 2166136261u;
            std::size_t changed = 0;
            for(std::size_t i = 0; i < pixels.size(); ++i) {
                unsigned c = src[i];
                changed += c != 0x579;
                unsigned r = (c >> 8) & 15, g = (c >> 4) & 15, b = c & 15;
                pixels[i] = 0xff000000u | (r * 17 << 16) | (g * 17 << 8) | b * 17;
                checksum = (checksum ^ c) * 16777619u;
            }
            if(!SDL_UpdateTexture(screen, nullptr, pixels.data(), host::NRenderer::Width * int(sizeof(pixels[0]))) ||
               !SDL_RenderClear(display) || !SDL_RenderTexture(display, screen, nullptr, nullptr) || !SDL_RenderPresent(display)) {
                std::fprintf(stderr, "display update failed: %s\n", SDL_GetError());
                result = 1;
                break;
            }
            ++drawn;
            if(frames && drawn == frames) {
                std::printf("frames=%ld checksum=%08x triangles=%d changed=%zu\n", drawn, checksum, scene.pipeline.m_stats.trisOut, changed);
                if(benchmark) {
                    const double seconds = double(SDL_GetPerformanceCounter() - start) / double(SDL_GetPerformanceFrequency());
                    if(seconds <= 0) { std::fprintf(stderr, "benchmark timer did not advance\n"); result = 1; }
                    else std::printf("elapsed=%.3fs fps=%.2f (includes SDL presentation)\n", seconds, drawn / seconds);
                }
            }
            if(!frames) SDL_Delay(16);
        }
        if(frames && drawn != frames) { std::fprintf(stderr, "window closed before all requested frames were drawn\n"); result = 1; }
    }
    SDL_DestroyTexture(screen);
    SDL_DestroyRenderer(display);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}
