#include "nrenderer.h"
#include <algorithm>
#include <cmath>

namespace host {
namespace {

double Edge(const rd::ScreenVertex &a, const rd::ScreenVertex &b, double x, double y)
{
    return (double(b.x) - a.x) * (y - a.y) - (double(b.y) - a.y) * (x - a.x);
}

bool TopLeft(const rd::ScreenVertex &a, const rd::ScreenVertex &b)
{
    return b.y < a.y || (b.y == a.y && b.x > a.x);
}

bool Inside(double edge, bool topLeft) { return edge > 0 || (edge == 0 && topLeft); }

int Wrap(double coordinate, int size)
{
    double value = std::fmod(std::floor(coordinate * size / 65536.0), double(size));
    if(value < 0) value += size;
    return static_cast<int>(value);
}

bool Compare(std::uint16_t incoming, std::uint16_t stored, NRenderer::DepthFunc function)
{
    switch(function) {
    case NRenderer::GreaterEqual: return incoming >= stored;
    case NRenderer::LessEqual: return incoming <= stored;
    case NRenderer::Greater: return incoming > stored;
    case NRenderer::Less: return incoming < stored;
    case NRenderer::Equal: return incoming == stored;
    case NRenderer::NotEqual: return incoming != stored;
    }
    return false;
}

std::uint16_t Blend(std::uint16_t source, std::uint16_t destination, unsigned sf, unsigned df)
{
    unsigned result = 0;
    for(int shift = 0; shift <= 8; shift += 4) {
        unsigned s = (source >> shift) & 15, d = (destination >> shift) & 15;
        result |= std::min(15u, (s * sf + d * df) / 256) << shift;
    }
    return static_cast<std::uint16_t>(result);
}

} // namespace

NRenderer::NRenderer() : m_pixels(Width * Height), m_depth(Width * Height) {}

std::uint16_t NRenderer::RGB444(std::uint32_t rgb)
{
    return static_cast<std::uint16_t>(((rgb >> 12) & 0xf00) | ((rgb >> 8) & 0x0f0) | ((rgb >> 4) & 0x00f));
}

void NRenderer::Clear(std::uint32_t rgb, std::uint16_t depth)
{
    if(m_states & ColorWrite) {
        std::uint16_t color = static_cast<std::uint16_t>(RGB444(rgb) | ((rgb >> 16) & 0xf000));
        std::fill(m_pixels.begin(), m_pixels.end(), color);
    }
    if(m_states & DepthWrite) std::fill(m_depth.begin(), m_depth.end(), depth);
}

bool NRenderer::SetStates(unsigned states, const char *&error)
{
    constexpr unsigned supported = DepthEnable | DepthWrite | ColorWrite | TextureEnable | TextureColorKey | DoubleSide | AlphaBlending;
    if(states & ~supported) { error = "unsupported NRenderer render state"; return false; }
    error = nullptr;
    m_states = states;
    return true;
}

bool NRenderer::SetTexture(const std::uint16_t *texels, int width, int height, const char *&error)
{
    if(!texels || width <= 0 || height <= 0 || width > 4096 || height > 4096 ||
       (width & (width - 1)) || (height & (height - 1))) {
        error = "texture must be a non-null power-of-two RGB444 image up to 4096x4096";
        return false;
    }
    error = nullptr;
    m_texture = texels;
    m_texWidth = width;
    m_texHeight = height;
    return true;
}

bool NRenderer::SetBlend(unsigned source, unsigned destination, const char *&error)
{
    if(source > 256 || destination > 256) { error = "only constant blend factors from 0 to 256 are supported"; return false; }
    error = nullptr;
    m_sourceBlend = source;
    m_destBlend = destination;
    return true;
}

bool NRenderer::DrawTriangles(const rd::ScreenVertex *triangles, std::size_t count, const char *&error)
{
    if(count && !triangles) { error = "null triangle list"; return false; }
    if((m_states & TextureEnable) && !m_texture) { error = "texturing enabled without a texture"; return false; }
    if(count > SIZE_MAX / 3) { error = "triangle count is too large"; return false; }
    error = nullptr;
    for(std::size_t i = 0; i < count; ++i) {
        const rd::ScreenVertex *a = triangles + i * 3, *b = a + 1, *c = a + 2;
        double area = Edge(*a, *b, c->x, c->y);
        if(area == 0) continue;
        if(area < 0) {
            if(!(m_states & DoubleSide)) continue;
            std::swap(b, c);
            area = -area;
        }
        double minx = std::min({double(a->x), double(b->x), double(c->x)});
        double maxx = std::max({double(a->x), double(b->x), double(c->x)});
        double miny = std::min({double(a->y), double(b->y), double(c->y)});
        double maxy = std::max({double(a->y), double(b->y), double(c->y)});
        if(maxx < 0 || maxy < 0 || minx >= Width || miny >= Height) continue;
        int x0 = static_cast<int>(std::max(0.0, std::floor(minx)));
        int x1 = static_cast<int>(std::min(double(Width - 1), std::ceil(maxx)));
        int y0 = static_cast<int>(std::max(0.0, std::floor(miny)));
        int y1 = static_cast<int>(std::min(double(Height - 1), std::ceil(maxy)));
        for(int y = y0; y <= y1; ++y) for(int x = x0; x <= x1; ++x) {
            double e0 = Edge(*b, *c, x + 0.5, y + 0.5);
            double e1 = Edge(*c, *a, x + 0.5, y + 0.5);
            double e2 = Edge(*a, *b, x + 0.5, y + 0.5);
            if(!Inside(e0, TopLeft(*b, *c)) || !Inside(e1, TopLeft(*c, *a)) || !Inside(e2, TopLeft(*a, *b))) continue;
            double w0 = e0 / area, w1 = e1 / area, w2 = e2 / area;
            std::uint16_t z = static_cast<std::uint16_t>(std::clamp(w0 * a->ooz + w1 * b->ooz + w2 * c->ooz, 0.0, 65535.0));
            std::size_t index = static_cast<std::size_t>(y) * Width + x;
            if((m_states & DepthEnable) && !Compare(z, m_depth[index], m_depthFunc)) continue;
            std::uint16_t color = m_color;
            if(m_states & TextureEnable) {
                int u = Wrap(w0 * a->u + w1 * b->u + w2 * c->u, m_texWidth);
                int v = Wrap(w0 * a->v + w1 * b->v + w2 * c->v, m_texHeight);
                color = m_texture[v * m_texWidth + u];
                if((m_states & TextureColorKey) && color == 0) continue;
            }
            if(m_states & DepthWrite) m_depth[index] = z;
            if(m_states & ColorWrite) {
                if(m_states & AlphaBlending) color = Blend(color, m_pixels[index], m_sourceBlend, m_destBlend);
                m_pixels[index] = color;
            }
        }
    }
    return true;
}

} // namespace host
