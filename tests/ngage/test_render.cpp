// Host test for the fixed-point geometry front end (src/ngage/render).
// References are computed in double precision; coverage is compared by
// rasterising both outputs at pixel centres on a 176x208 grid.
#include "fx_render.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

static int g_traps = 0;
void fx::OverflowTrap(const char *w) { if(g_traps++ < 5) printf("  overflow trap: %s\n", w); }
static double D(Real r) { return r.raw / 65536.0; }
static Real R(double d) { return Real::FromRaw((fx::int32)llround(d * 65536.0)); }
static int fails = 0;
static void check(const char *n, double err, double tol) {
	printf("%-34s %10.4g  tol %-8g %s\n", n, err, tol, err <= tol ? "ok" : "FAIL"); if(err > tol) fails++;
}
static unsigned g_seed = 12345;
static double rnd(double a, double b) { g_seed = g_seed * 1664525u + 1013904223u; return a + (b - a) * ((g_seed >> 8) / 16777216.0); }

struct V3 { double x, y, z; };
static V3 sub(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static CVector CV(V3 a) { return CVector(R(a.x), R(a.y), R(a.z)); }

struct RefCam { V3 pos, right, front, up; rd::Viewport vp; };
static RefCam MakeRef(const rd::Camera &c) {
	RefCam r;
	r.pos = {D(c.m_pos.x), D(c.m_pos.y), D(c.m_pos.z)};
	r.right = {D(c.m_right.x), D(c.m_right.y), D(c.m_right.z)};
	r.front = {D(c.m_front.x), D(c.m_front.y), D(c.m_front.z)};
	r.up = {D(c.m_up.x), D(c.m_up.y), D(c.m_up.z)};
	r.vp = c.m_vp;
	return r;
}
static V3 ToView(const RefCam &c, V3 w) { V3 p = sub(w, c.pos); return {dot(c.right, p), dot(c.front, p), dot(c.up, p)}; }

// rasterise at pixel centres; poly is convex, any winding
static const int W = 176, H = 208;
static void Raster(const double *xs, const double *ys, int n, std::vector<unsigned char> &cov) {
	if(n < 3) return;
	double area = 0;
	for(int i = 0; i < n; i++) { int j = (i + 1) % n; area += xs[i] * ys[j] - xs[j] * ys[i]; }
	if(area == 0) return;
	double s = area > 0 ? 1 : -1;
	double minx = 1e9, maxx = -1e9, miny = 1e9, maxy = -1e9;
	for(int i = 0; i < n; i++) { minx = fmin(minx, xs[i]); maxx = fmax(maxx, xs[i]); miny = fmin(miny, ys[i]); maxy = fmax(maxy, ys[i]); }
	int x0 = (int)fmax(0, floor(minx)), x1 = (int)fmin(W - 1, ceil(maxx)), y0 = (int)fmax(0, floor(miny)), y1 = (int)fmin(H - 1, ceil(maxy));
	for(int y = y0; y <= y1; y++) for(int x = x0; x <= x1; x++) {
		double px = x + 0.5, py = y + 0.5; bool in = true;
		for(int i = 0; i < n && in; i++) { int j = (i + 1) % n;
			double e = (xs[j] - xs[i]) * (py - ys[i]) - (ys[j] - ys[i]) * (px - xs[i]);
			if(e * s < 0) in = false; }
		if(in) cov[y * W + x] = 1;
	}
}

// double reference: clip triangle to near plane, project (no rounding)
static int RefPoly(const RefCam &c, V3 tri[3], double *xs, double *ys) {
	V3 v[3]; for(int i = 0; i < 3; i++) v[i] = ToView(c, tri[i]);
	double fz = D(c.vp.farZ);
	if(v[0].y > fz && v[1].y > fz && v[2].y > fz) return 0;   // fog = far clip: whole triangle dropped
	double nz = D(c.vp.nearZ);
	V3 out[4]; int n = 0;
	for(int i = 0; i < 3; i++) {
		V3 a = v[(i + 2) % 3], b = v[i];
		bool ia = a.y >= nz, ib = b.y >= nz;
		if(ia != ib) { double t = (nz - a.y) / (b.y - a.y); out[n++] = {a.x + (b.x - a.x) * t, nz, a.z + (b.z - a.z) * t}; }
		if(ib) out[n++] = b;
	}
	for(int i = 0; i < n; i++) { xs[i] = c.vp.cx + c.vp.focal * out[i].x / out[i].y; ys[i] = c.vp.cy - c.vp.focal * out[i].z / out[i].y; }
	return n;
}


int main() {
	using namespace rd;
	check("FocalForFov(208, 60deg) == 180", fabs(FocalForFov(208, fx::kPi / 3) - 180.0), 0);

	static VCache scratch[512];
	GeometryPipeline gp(scratch, 512);
	static ScreenVertex sbuf[4096 * 3];
	TriSink sink = { sbuf, 4096, 0, nullptr, nullptr, 0 };

	// ---- 1. projection of on-screen points vs double --------------------------
	double ePix = 0, eOoz = 0; int codeErr = 0;
	for(int k = 0; k < 40; k++) {
		Camera cam; Viewport vp;
		double yaw = rnd(0, 6.28), pitch = rnd(-0.5, 0.3);
		V3 front = {cos(pitch) * sin(yaw), cos(pitch) * cos(yaw), sin(pitch)};
		V3 pos = {rnd(-1800, 1800), rnd(-1800, 1800), rnd(0, 120)};
		cam.Setup(CV(pos), CV(front), CVector(0, 0, 1), vp);
		RefCam rc = MakeRef(cam);
		std::vector<RwV3d> pts; std::vector<V3> ref;
		for(int i = 0; i < 200; i++) {
			double d = rnd(1.2, 119), sx = rnd(-300, 476), sy = rnd(-300, 508);
			double x = (sx - vp.cx) * d / vp.focal, z = (vp.cy - sy) * d / vp.focal;
			V3 w = {rc.pos.x + rc.right.x * x + rc.front.x * d + rc.up.x * z,
			        rc.pos.y + rc.right.y * x + rc.front.y * d + rc.up.y * z,
			        rc.pos.z + rc.right.z * x + rc.front.z * d + rc.up.z * z};
			RwV3d p = { R(w.x), R(w.y), R(w.z) }; pts.push_back(p); ref.push_back(w);
		}
		// three-vertex "triangles" of identical points won't emit; project via a
		// tiny triangle per point instead and read vertex 0
		for(size_t i = 0; i < pts.size(); i++) {
			V3 w = ref[i];
			V3 v = ToView(rc, {D(pts[i].x), D(pts[i].y), D(pts[i].z)});
			double rx = vp.cx + vp.focal * v.x / v.y, ry = vp.cy - vp.focal * v.z / v.y;
			CVector vw = cam.ToView(CVector(pts[i].x, pts[i].y, pts[i].z));
			rd::uint16 code = cam.OutCode(vw.x.raw, vw.y.raw, vw.z.raw);
			bool refOut = rx < 0 || rx > W || ry < 0 || ry > H;
			bool gotOut = (code & (kOutLeft | kOutRight | kOutTop | kOutBottom)) != 0;
			// allow disagreement within 0.05 px of an edge
			double edge = fmin(fmin(fabs(rx), fabs(rx - W)), fmin(fabs(ry), fabs(ry - H)));
			if(refOut != gotOut && edge > 0.05) codeErr++;
			if(!gotOut) {
				RwV3d tri[3] = { pts[i], pts[i], pts[i] };
				tri[1].x.raw += 1 << 14; tri[2].z.raw += 1 << 14;
				rd::uint16 idx[3] = { 0, 1, 2 };
				Mesh m = { tri, nullptr, nullptr, 3, idx, 1 };
				sink.count = 0;
				gp.DrawMesh(cam, nullptr, m, sink, kCullNone);
				if(sink.count) {
					ePix = fmax(ePix, fmax(fabs(sbuf[0].x - rx), fabs(sbuf[0].y - ry)));
					eOoz = fmax(eOoz, fabs(sbuf[0].ooz / 65536.0 - 1 / v.y) * v.y);
				}
			}
			(void)w;
		}
	}
	check("projection |px - ref| (<= 0.5 + eps)", ePix, 0.55);
	check("1/z relative error", eOoz, 1e-3);
	check("outcode disagreements", codeErr, 0);

	// ---- 2. coverage vs double reference, incl. near/guard clipping -----------
	long covRef = 0, covMis = 0; int worst = 0, badTris = 0, guardViol = 0, nClipped = 0;
	gp.m_stats.Clear();
	for(int k = 0; k < 30; k++) {
		Camera cam; Viewport vp;
		double yaw = rnd(0, 6.28), pitch = rnd(-0.6, 0.2);
		V3 front = {cos(pitch) * sin(yaw), cos(pitch) * cos(yaw), sin(pitch)};
		V3 pos = {rnd(-1500, 1500), rnd(-1500, 1500), rnd(2, 60)};
		cam.Setup(CV(pos), CV(front), CVector(0, 0, 1), vp);
		RefCam rc = MakeRef(cam);
		for(int i = 0; i < 60; i++) {
			// triangles around the camera; big ones cross near and guard planes
			double size = (i % 3 == 0) ? rnd(40, 300) : rnd(1, 30);
			V3 c = {pos.x + front.x * rnd(-10, 80) + rnd(-30, 30), pos.y + front.y * rnd(-10, 80) + rnd(-30, 30), pos.z + rnd(-20, 10)};
			V3 tri[3]; RwV3d p[3];
			for(int j = 0; j < 3; j++) { tri[j] = {c.x + rnd(-size, size), c.y + rnd(-size, size), c.z + rnd(-size / 3, size / 3)};
				p[j] = { R(tri[j].x), R(tri[j].y), R(tri[j].z) }; tri[j] = {D(p[j].x), D(p[j].y), D(p[j].z)}; }
			// reference uses the vertices after quantisation to Q16.16
			double rx[8], ry[8]; int rn = RefPoly(rc, tri, rx, ry);
			std::vector<unsigned char> a(W * H), b(W * H);
			Raster(rx, ry, rn, a);
			rd::uint16 idx[3] = { 0, 1, 2 };
			Mesh m = { p, nullptr, nullptr, 3, idx, 1 };
			sink.count = 0;
			int before = gp.m_stats.trisClipped;
			gp.DrawMesh(cam, nullptr, m, sink, kCullNone);
			if(gp.m_stats.trisClipped != before) nClipped++;
			for(int t = 0; t < sink.count; t++) {
				double xs[3], ys[3];
				for(int j = 0; j < 3; j++) {
					const ScreenVertex &s = sbuf[t * 3 + j]; xs[j] = s.x; ys[j] = s.y;
					if(s.x < -vp.guard - 1 || s.x > W + vp.guard + 1 || s.y < -vp.guard - 1 || s.y > H + vp.guard + 1) guardViol++;
				}
				Raster(xs, ys, 3, b);
			}
			int ref = 0, mis = 0;
			for(int q = 0; q < W * H; q++) { ref += a[q]; mis += a[q] != b[q]; }
			// perimeter of the visible reference region bounds the rounding error
			double per = 0;
			for(int j = 0; j < rn; j++) { int jn = (j + 1) % rn;
				double x0 = fmin(fmax(rx[j], -1), W + 1), y0 = fmin(fmax(ry[j], -1), H + 1), x1 = fmin(fmax(rx[jn], -1), W + 1), y1 = fmin(fmax(ry[jn], -1), H + 1);
				per += hypot(x1 - x0, y1 - y0); }
			if(mis > per * 0.75 + 6) { badTris++; if(badTris < 4) { printf("  tri k=%d i=%d ref %d mis %d per %.0f out %d\n", k, i, ref, mis, per, sink.count);
				for(int j = 0; j < 3; j++) { V3 v = ToView(rc, tri[j]); CVector cv = cam.ToView(CVector(p[j].x, p[j].y, p[j].z));
					printf("    v%d ref (%.2f %.2f %.2f) fx (%.2f %.2f %.2f) code %x\n", j, v.x, v.y, v.z, D(cv.x), D(cv.y), D(cv.z), cam.OutCode(cv.x.raw, cv.y.raw, cv.z.raw)); }
				for(int j = 0; j < rn; j++) printf("    ref %.1f %.1f\n", rx[j], ry[j]); } }
			if(mis > worst) worst = mis;
			covRef += ref; covMis += mis;
		}
	}
	printf("  coverage: %ld ref pixels, %ld differ (%.2f%%), %d clipped tris, worst %d\n", covRef, covMis, 100.0 * covMis / (covRef ? covRef : 1), nClipped, worst);
	check("triangles beyond rounding bound", badTris, 0);
	check("emitted vertices outside guard", guardViol, 0);
	check("some triangles took the clip path", nClipped >= 50 ? 0 : 1, 0);

	// ---- 3. back-face culling and winding ------------------------------------
	{
		Camera cam; Viewport vp; cam.Setup(CVector(0, 0, 0), CVector(0, 1, 0), CVector(0, 0, 1), vp);
		// in front at d=10; seen from the camera: (-1,0)->(1,0)->(0,1 up) is CCW on screen
		RwV3d p[3] = { {R(-1), R(10), R(0)}, {R(1), R(10), R(0)}, {R(0), R(10), R(1)} };
		rd::uint16 ccw[3] = {0, 1, 2}, cw[3] = {0, 2, 1};
		// returns 10*count + 1 if the output is clockwise on screen (NRenderer's front faces)
		auto run = [&](rd::uint16 *ix, CullMode cm) { Mesh m = {p, nullptr, nullptr, 3, ix, 1}; sink.count = 0; gp.DrawMesh(cam, nullptr, m, sink, cm);
			bool cwOut = sink.count && (sbuf[1].x - sbuf[0].x) * (sbuf[2].y - sbuf[0].y) - (sbuf[2].x - sbuf[0].x) * (sbuf[1].y - sbuf[0].y) > 0;
			return sink.count * 10 + (cwOut ? 1 : 0); };
		int e = 0;
		// default: counter-clockwise input is front
		e += run(ccw, kCullBack) != 11;    // front, flipped to clockwise
		e += run(cw, kCullBack) != 0;
		e += run(ccw, kCullFront) != 0;
		e += run(cw, kCullFront) != 11;
		e += run(cw, kCullNone) != 11;
		e += run(ccw, kCullNone) != 11;
		// clockwise input is front
		gp.m_frontClockwise = true;
		e += run(cw, kCullBack) != 11;
		e += run(ccw, kCullBack) != 0;
		e += run(ccw, kCullNone) != 11;
		gp.m_frontClockwise = false;
		check("cull modes / output winding", e, 0);
	}

	// ---- 4. model matrix path == world path ----------------------------------
	{
		double e = 0;
		for(int k = 0; k < 50; k++) {
			Camera cam; Viewport vp;
			V3 pos = {rnd(-1000, 1000), rnd(-1000, 1000), rnd(5, 40)};
			cam.Setup(CV(pos), CVector(R(rnd(-1, 1)), R(rnd(-1, 1)), R(rnd(-0.3, 0))), CVector(0, 0, 1), vp);
			CMatrix model; model.SetRotate(R(rnd(-0.2, 0.2)), R(rnd(-0.2, 0.2)), R(rnd(0, 6.28)));
			model.GetPosition() = cam.m_pos + cam.m_front * R(rnd(15, 60));
			RwV3d local[3], world[3];
			for(int j = 0; j < 3; j++) { local[j] = { R(rnd(-3, 3)), R(rnd(-3, 3)), R(rnd(-2, 2)) };
				CVector w = model * CVector(local[j]); world[j] = { w.x, w.y, w.z }; }
			rd::uint16 ix[3] = {0, 1, 2};
			Mesh ml = {local, nullptr, nullptr, 3, ix, 1}, mw = {world, nullptr, nullptr, 3, ix, 1};
			ScreenVertex a[3], b[3];
			sink.count = 0; gp.DrawMesh(cam, &model, ml, sink, kCullNone); if(!sink.count) continue; for(int j = 0; j < 3; j++) a[j] = sbuf[j];
			sink.count = 0; gp.DrawMesh(cam, nullptr, mw, sink, kCullNone); if(!sink.count) continue; for(int j = 0; j < 3; j++) b[j] = sbuf[j];
			for(int j = 0; j < 3; j++) e = fmax(e, fmax(fabs((double)a[j].x - b[j].x), fabs((double)a[j].y - b[j].y)));
		}
		check("model*view == world path (px)", e, 1);
	}

	// ---- 5. sphere culling is conservative and tight ---------------------------
	{
		int wrongReject = 0, loose = 0, n = 0;
		for(int k = 0; k < 20; k++) {
			Camera cam; Viewport vp;
			double yaw = rnd(0, 6.28);
			V3 pos = {rnd(-1500, 1500), rnd(-1500, 1500), rnd(5, 50)};
			cam.Setup(CV(pos), CVector(R(sin(yaw)), R(cos(yaw)), R(-0.2)), CVector(0, 0, 1), vp);
			RefCam rc = MakeRef(cam);
			double f = vp.focal;
			for(int i = 0; i < 500; i++) {
				V3 c = {pos.x + rnd(-150, 150), pos.y + rnd(-150, 150), pos.z + rnd(-60, 60)}; double r = rnd(0.5, 20);
				V3 v = ToView(rc, c);
				double dl = (f * v.x + vp.cx * v.y) / hypot(f, vp.cx), dr = (-f * v.x + (W - vp.cx) * v.y) / hypot(f, W - vp.cx);
				double dt = (-f * v.z + vp.cy * v.y) / hypot(f, vp.cy), db = (f * v.z + (H - vp.cy) * v.y) / hypot(f, H - vp.cy);
				bool refVis = !(v.y + r < 1 || v.y - r > 120 || dl < -r || dr < -r || dt < -r || db < -r);
				bool clearlyOut = v.y + r < 0.99 || v.y - r > 120.01 || dl < -r - 0.01 || dr < -r - 0.01 || dt < -r - 0.01 || db < -r - 0.01;
				bool clearlyIn = !(v.y + r < 1.01 || v.y - r > 119.99 || dl < -r + 0.01 || dr < -r + 0.01 || dt < -r + 0.01 || db < -r + 0.01);
				bool got = cam.SphereVisible(CV(c), R(r));
				if(clearlyIn && !got) wrongReject++;
				if(clearlyOut && got) loose++;
				n += refVis;
			}
		}
		check("sphere: visible spheres rejected", wrongReject, 0);
		check("sphere: invisible spheres kept", loose, 0);
	}

	// ---- 6. batching: flush is called, nothing dropped ---------------------------
	{
		Camera cam; Viewport vp; cam.Setup(CVector(0, -20, 5), CVector(0, 1, 0), CVector(0, 0, 1), vp);
		static RwV3d grid[21 * 21]; static rd::uint16 ix[20 * 20 * 6];
		for(int y = 0; y <= 20; y++) for(int x = 0; x <= 20; x++) grid[y * 21 + x] = { R(x * 4 - 40), R(y * 4), R(0) };
		int n = 0;
		for(int y = 0; y < 20; y++) for(int x = 0; x < 20; x++) {
			rd::uint16 a = y * 21 + x, b = a + 1, c = a + 21, d = c + 1;
			ix[n++] = a; ix[n++] = b; ix[n++] = d; ix[n++] = a; ix[n++] = d; ix[n++] = c; }
		static ScreenVertex small[16 * 3];
		static int flushed; flushed = 0;
		TriSink s = { small, 16, 0, [](TriSink &t) { flushed += t.count; t.count = 0; }, nullptr, 0 };
		Mesh m = { grid, nullptr, nullptr, 21 * 21, ix, 800 };
		GeometryPipeline g2(scratch, 512);
		int em = g2.DrawMesh(cam, nullptr, m, s, kCullNone);
		flushed += s.count;
		printf("  grid: %d tris in, %d out, %d clipped, %d rejected, %d verts projected\n",
		       g2.m_stats.trisIn, g2.m_stats.trisOut, g2.m_stats.trisClipped, g2.m_stats.trisRejected, g2.m_stats.vertsProj);
		check("flush total == emitted, none dropped", abs(flushed - em) + s.dropped, 0);
		check("mesh larger than scratch -> -1", g2.DrawMesh(cam, nullptr, Mesh{grid, nullptr, nullptr, 600, ix, 1}, s) == -1 ? 0 : 1, 0);
	}

	// ---- 7. normal cones: a mesh said to face away draws nothing ----------------
	{
		int wrong = 0, away = 0, cases = 0, pipeDrew = 0;
		static RwV3d pts[3 * 24]; static rd::uint16 ix[3 * 24];
		for(int k = 0; k < 3000; k++) {
			// a cluster of triangles with normals within ~half of a random spread
			// round a random axis, as the baker (dff.py normal_cone) sees them
			double th = rnd(0, 6.28), ph = rnd(-1.5, 1.5), spread = rnd(0.02, 1.2);
			V3 ax = {cos(ph) * cos(th), cos(ph) * sin(th), sin(ph)};
			V3 t1 = fabs(ax.z) < 0.9 ? V3{-ax.y, ax.x, 0} : V3{1, 0, 0};
			double l1 = sqrt(dot(t1, t1)); t1 = {t1.x / l1, t1.y / l1, t1.z / l1};
			V3 t2 = {ax.y * t1.z - ax.z * t1.y, ax.z * t1.x - ax.x * t1.z, ax.x * t1.y - ax.y * t1.x};
			V3 c = {rnd(-30, 30), rnd(-30, 30), rnd(-5, 15)};
			double size = rnd(1, 12);
			int nt = 1 + (int)rnd(0, 23);
			double minCos = 1; V3 sum = {0, 0, 0};
			for(int t = 0; t < nt; t++) {
				// tilt the axis by up to spread/2 for this triangle's normal
				double a = rnd(0, spread / 2), b = rnd(0, 6.28);
				V3 n = {ax.x * cos(a) + (t1.x * cos(b) + t2.x * sin(b)) * sin(a), ax.y * cos(a) + (t1.y * cos(b) + t2.y * sin(b)) * sin(a),
				        ax.z * cos(a) + (t1.z * cos(b) + t2.z * sin(b)) * sin(a)};
				V3 u = fabs(n.z) < 0.9 ? V3{-n.y, n.x, 0} : V3{1, 0, 0};
				double lu = sqrt(dot(u, u)); u = {u.x / lu, u.y / lu, u.z / lu};
				V3 v = {n.y * u.z - n.z * u.y, n.z * u.x - n.x * u.z, n.x * u.y - n.y * u.x};
				V3 o = {c.x + rnd(-size, size), c.y + rnd(-size, size), c.z + rnd(-size, size)};
				double s = rnd(0.5, 3);
				// counter-clockwise round n: p0, p0 + u, p0 + v (u x v = n)
				V3 p[3] = {o, {o.x + u.x * s, o.y + u.y * s, o.z + u.z * s}, {o.x + v.x * s, o.y + v.y * s, o.z + v.z * s}};
				for(int i = 0; i < 3; i++) { pts[3 * t + i] = {R(p[i].x), R(p[i].y), R(p[i].z)}; ix[3 * t + i] = (rd::uint16)(3 * t + i); }
				sum = {sum.x + n.x, sum.y + n.y, sum.z + n.z};
			}
			double ls = sqrt(dot(sum, sum)); V3 a = {sum.x / ls, sum.y / ls, sum.z / ls};
			// quantise as the baker: axis * 127, cos rounded down a step
			int qa[3] = {(int)lround(a.x * 127), (int)lround(a.y * 127), (int)lround(a.z * 127)};
			double ql = sqrt((double)qa[0] * qa[0] + qa[1] * qa[1] + qa[2] * qa[2]);
			V3 an = {qa[0] / ql, qa[1] / ql, qa[2] / ql};
			for(int t = 0; t < nt; t++) {
				V3 e1 = sub(V3{D(pts[3*t+1].x), D(pts[3*t+1].y), D(pts[3*t+1].z)}, V3{D(pts[3*t].x), D(pts[3*t].y), D(pts[3*t].z)});
				V3 e2 = sub(V3{D(pts[3*t+2].x), D(pts[3*t+2].y), D(pts[3*t+2].z)}, V3{D(pts[3*t].x), D(pts[3*t].y), D(pts[3*t].z)});
				V3 n = {e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
				double ln = sqrt(dot(n, n)); if(ln > 0) minCos = std::min(minCos, dot(n, an) / ln);
			}
			int qc = (int)floor(minCos * 127) - 1;
			if(qc <= 0) continue;
			// bounding sphere of the vertices
			V3 lo = {1e9, 1e9, 1e9}, hi = {-1e9, -1e9, -1e9};
			for(int i = 0; i < 3 * nt; i++) { V3 q = {D(pts[i].x), D(pts[i].y), D(pts[i].z)};
				lo = {std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)}; hi = {std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z)}; }
			V3 sc = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2}; double r = 0;
			for(int i = 0; i < 3 * nt; i++) { V3 q = sub(V3{D(pts[i].x), D(pts[i].y), D(pts[i].z)}, sc); r = std::max(r, sqrt(dot(q, q))); }
			r += 0.05;
			Camera cam; Viewport vp;
			V3 cp = {rnd(-60, 60), rnd(-60, 60), rnd(-20, 60)};
			V3 f = sub(sc, cp); double lf = sqrt(dot(f, f)); if(lf < 1e-3) continue;
			f = {f.x / lf + rnd(-0.3, 0.3), f.y / lf + rnd(-0.3, 0.3), f.z / lf + rnd(-0.3, 0.3)};
			cam.Setup(CV(cp), CV(f), fabs(f.z) > 0.9 * sqrt(dot(f, f)) ? CVector(0, 1, 0) : CVector(0, 0, 1), vp);
			Real cosHalf = Real::FromRaw((qc << 16) / 127);
			Real sinHalf = Sqrt(Real(1) - cosHalf * cosHalf);
			CVector axis(Real::FromRaw(qa[0] << 9), Real::FromRaw(qa[1] << 9), Real::FromRaw(qa[2] << 9));
			cases++;
			if(!MeshFacesAway(cam, CV(sc), R(r), axis, cosHalf, sinHalf)) continue;
			away++;
			Mesh m = {pts, nullptr, nullptr, 3 * nt, ix, nt};
			sink.count = 0;
			GeometryPipeline g3(scratch, 512);
			g3.DrawMesh(cam, nullptr, m, sink, kCullBack);
			// the oracle: every triangle's plane, in double, has the camera
			// behind it. (The fixed-point pipeline itself may still emit a
			// distant sub-pixel triangle of such a mesh: its screen area's
			// sign is lost in the rounding, so that is only counted.)
			V3 e = {D(cam.m_pos.x), D(cam.m_pos.y), D(cam.m_pos.z)};
			for(int t = 0; t < nt; t++) {
				V3 q0 = {D(pts[3*t].x), D(pts[3*t].y), D(pts[3*t].z)};
				V3 e1 = sub(V3{D(pts[3*t+1].x), D(pts[3*t+1].y), D(pts[3*t+1].z)}, q0), e2 = sub(V3{D(pts[3*t+2].x), D(pts[3*t+2].y), D(pts[3*t+2].z)}, q0);
				V3 n = {e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
				if(dot(n, sub(q0, e)) <= 0) { wrong++; break; }
			}
			if(sink.count) pipeDrew++;
		}
		printf("  cones: %d cases, %d facing away, %d of those drew a rounding-flipped triangle\n", cases, away, pipeDrew);
		check("cone: skipped mesh has a front face", wrong, 0);
		check("cone: pipeline rounding flips (<1%)", pipeDrew * 100 > away ? 1 : 0, 0);
		check("cone: some meshes skipped", away >= cases / 10 ? 0 : 1, 0);
	}

	printf("overflow traps: %d\n", g_traps); if(g_traps) fails++;
	printf(fails ? "FAILED %d\n" : "ALL PASS\n", fails);
	return fails != 0;
}
