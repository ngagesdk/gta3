#include "nrenderer.h"
#include <cstdio>
#include <cstdlib>
#include <utility>

void fx::OverflowTrap(const char *what) { std::fprintf(stderr, "fixed-point overflow: %s\n", what); std::abort(); }

static void Check(bool condition, const char *what)
{
    if(!condition) { std::fprintf(stderr, "FAIL: %s\n", what); std::exit(1); }
}

int main()
{
    using host::NRenderer;
    NRenderer r;
    const char *error = nullptr;
    Check(r.SetStates(NRenderer::ColorWrite | NRenderer::DepthWrite, error), "clear state");
    r.Clear(0xa1234567, 7);
    Check(r.Pixels()[0] == 0xa246 && r.Depth()[0] == 7, "four-channel clear");
    Check(r.SetStates(NRenderer::ColorWrite, error), "color-only clear state");
    r.Clear(0x123456, 8);
    Check(r.Pixels()[0] == 0x135 && r.Depth()[0] == 7, "depth clear masked");
    Check(r.SetStates(NRenderer::DepthWrite, error), "depth-only clear state");
    r.Clear(0xffffff, 9);
    Check(r.Pixels()[0] == 0x135 && r.Depth()[0] == 9, "color clear masked");
    Check(r.SetStates(0, error), "all writes disabled");
    r.Clear(0, 0);
    Check(r.Pixels()[0] == 0x135 && r.Depth()[0] == 9, "both clear masks disabled");
    Check(!r.SetStates(0x100, error) && error, "unsupported state reported");
    Check(!r.SetTexture(nullptr, 2, 2, error) && error, "invalid texture reported");
    Check(!r.SetBlend(257, 0, error) && error, "unsupported blend reported");
    Check(r.SetStates(NRenderer::ColorWrite, error), "flat state");
    Check(!r.DrawTriangles(nullptr, 1, error) && error, "null list reported");

    rd::ScreenVertex quad[6] = {
        {0, 0, 100, 0, 0, 255}, {10, 0, 100, 65536, 0, 255}, {10, 10, 100, 65536, 65536, 255},
        {0, 0, 100, 0, 0, 255}, {10, 10, 100, 65536, 65536, 255}, {0, 10, 100, 0, 65536, 255}
    };
    r.Clear(0);
    r.SetColor(0xff0000);
    Check(r.DrawTriangles(quad, 2, error), "draw quad");
    int red = 0;
    for(int y = 0; y < NRenderer::Height; ++y) for(int x = 0; x < NRenderer::Width; ++x)
        red += r.Pixels()[y * NRenderer::Width + x] == 0xf00;
    Check(red == 100, "quad covers exactly 100 pixels");
    std::swap(quad[1], quad[2]);
    r.Clear(0);
    Check(r.DrawTriangles(quad, 1, error) && r.Pixels()[1] == 0, "backface culled");
    Check(r.SetStates(NRenderer::ColorWrite | NRenderer::DoubleSide, error), "double-sided state");
    Check(r.DrawTriangles(quad, 1, error) && r.Pixels()[1] == 0xf00, "double-sided triangle");
    std::swap(quad[1], quad[2]);

    const std::uint16_t tex[4] = {0, 0xf00, 0xf000, 0x00f};
    Check(r.SetTexture(tex, 2, 2, error), "texture binding");
    Check(r.SetStates(NRenderer::ColorWrite | NRenderer::TextureEnable | NRenderer::TextureColorKey |
                      NRenderer::DepthEnable | NRenderer::DepthWrite, error), "textured depth state");
    r.Clear(0x0000ff);
    Check(r.DrawTriangles(quad, 2, error), "textured quad");
    Check(r.Pixels()[2 * NRenderer::Width + 2] == 0x00f && r.Depth()[2 * NRenderer::Width + 2] == 0,
          "keyed pixel preserves color and depth");
    Check(r.Pixels()[2 * NRenderer::Width + 7] == 0xf00 && r.Depth()[2 * NRenderer::Width + 7] == 100,
          "texture and depth write");
    Check(r.Pixels()[7 * NRenderer::Width + 2] == 0xf000 && r.Depth()[7 * NRenderer::Width + 2] == 100,
          "nonzero high bits are not treated as a color key");
    for(auto &v : quad) v.ooz = 50;
    Check(r.DrawTriangles(quad, 2, error) && r.Depth()[2 * NRenderer::Width + 7] == 100, "depth rejection");
    Check(r.SetBlend(128, 128, error), "constant blend");
    Check(r.SetStates(NRenderer::ColorWrite | NRenderer::AlphaBlending, error), "blend state");
    r.Clear(0x0000ff);
    Check(r.DrawTriangles(quad, 2, error) && r.Pixels()[2 * NRenderer::Width + 2] == 0x707,
          "50/50 blend and shared-edge ownership");

    // Exercise the real fixed-point geometry output, not a duplicate vertex format.
    rd::Camera cam; rd::Viewport vp;
    cam.Setup(CVector(0, 0, 0), CVector(0, 1, 0), CVector(0, 0, 1), vp);
    RwV3d positions[3] = {{Real(-1), Real(10), Real(0)}, {Real(1), Real(10), Real(0)}, {Real(0), Real(10), Real(1)}};
    rd::uint16 indices[3] = {0, 1, 2};
    rd::Mesh mesh = {positions, nullptr, nullptr, 3, indices, 1};
    rd::VCache scratch[3]; rd::GeometryPipeline pipeline(scratch, 3);
    rd::ScreenVertex vertices[3]; rd::TriSink sink = {vertices, 1, 0, nullptr, nullptr, 0};
    Check(pipeline.DrawMesh(cam, nullptr, mesh, sink, rd::kCullNone) == 1 && sink.count == 1, "geometry pipeline emits triangle");
    Check(r.SetStates(NRenderer::ColorWrite, error), "geometry state");
    r.Clear(0); r.SetColor(0xffffff);
    Check(r.DrawTriangles(vertices, sink.count, error), "draw geometry pipeline output");
    int written = 0; for(int i = 0; i < NRenderer::Width * NRenderer::Height; ++i) written += r.Pixels()[i] != 0;
    Check(written > 0, "geometry output reaches framebuffer");
    std::puts("host rasterizer tests passed");
}
