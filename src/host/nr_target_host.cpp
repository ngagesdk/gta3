// nr_target_host.cpp - rd::RasterTarget on the host NRenderer approximation.
#include "nr_target_host.h"
#include <cstdio>

namespace host {

void HostTarget::Check(bool ok, const char *error)
{
	if(ok) return;
	if(m_errors++ < 16) std::fprintf(stderr, "host target: %s\n", error ? error : "error");
}

void HostTarget::Begin(std::uint32_t rgb)
{
	if(m_useSoft) { m_soft.Begin(rgb); m_tris = 0; return; }
	m_renderer.Clear(rgb, 0);
	m_tris = 0;
}

void HostTarget::SetStates(unsigned s)
{
	m_soft.SetStates(s);
	const char *error = nullptr;
	// Blend50 is CNRenderer's EAlphaBlending with EAlpha50 factors
	if(s & Blend50) Check(m_renderer.SetBlend(128, 128, error), error);
	Check(m_renderer.SetStates(s, error), error);
}

void HostTarget::SetTexture(const std::uint16_t *t, int lw, int lh)
{
	m_soft.SetTexture(t, lw, lh);
	const char *error = nullptr;
	Check(m_renderer.SetTexture(t, 1 << lw, 1 << lh, error), error);
}

void HostTarget::Draw(const rd::ScreenVertex *tris, int count)
{
	if(m_useSoft) { m_soft.Draw(tris, count); m_tris += count; return; }
	const char *error = nullptr;
	Check(m_renderer.DrawTriangles(tris, (std::size_t)count, error), error);
	m_tris += count;
}

} // namespace host
