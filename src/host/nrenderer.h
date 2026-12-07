// Host-side approximation of the subset of NRenderer used by gta3_render.
#pragma once

#include "fx_render.h"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace host {

class NRenderer
{
public:
    static constexpr int Width = 176;
    static constexpr int Height = 208;

    enum State : unsigned {
        DepthEnable = 0x0001, DepthWrite = 0x0002, ColorWrite = 0x0004,
        TextureEnable = 0x0010, TextureColorKey = 0x0020,
        DoubleSide = 0x0400, AlphaBlending = 0x8000
    };
    enum DepthFunc { GreaterEqual, LessEqual, Greater, Less, Equal, NotEqual };

    NRenderer();
    void Clear(std::uint32_t rgb, std::uint16_t depth = 0);
    // Unsupported states and invalid arguments return false and describe the error.
    bool SetStates(unsigned states, const char *&error);
    bool SetTexture(const std::uint16_t *texels, int width, int height, const char *&error);
    bool SetBlend(unsigned source, unsigned destination, const char *&error);
    void SetDepthFunc(DepthFunc function) { m_depthFunc = function; }
    void SetColor(std::uint32_t rgb) { m_color = RGB444(rgb); }
    bool DrawTriangles(const rd::ScreenVertex *triangles, std::size_t count, const char *&error);
    const std::uint16_t *Pixels() const { return m_pixels.data(); }
    std::uint16_t *Pixels() { return m_pixels.data(); }
    const std::uint16_t *Depth() const { return m_depth.data(); }
    static std::uint16_t RGB444(std::uint32_t rgb);

private:
    std::vector<std::uint16_t> m_pixels, m_depth;
    const std::uint16_t *m_texture = nullptr;
    int m_texWidth = 0, m_texHeight = 0;
    unsigned m_states = ColorWrite;
    unsigned m_sourceBlend = 256, m_destBlend = 0;
    std::uint16_t m_color = 0x0fff;
    DepthFunc m_depthFunc = GreaterEqual;
};

} // namespace host
