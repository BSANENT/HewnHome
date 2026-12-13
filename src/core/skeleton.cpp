#include "skeleton.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <cstdio>
#include <cstdlib>

namespace hewn {

namespace {

constexpr double kTol = 0.5;  // mm: points closer than this are one point

struct EdgeLine {
    Vec2 n, dir;  // inward normal, direction a -> b
    double c = 0;  // n . p = c at z0
    SkeletonEdge e;
};

struct Vert {
    Vec2 p, v;
    int in = -1, out = -1;
    int birth = -1;
};

class Solver {
public:
    Solver(const Polygon &poly, const std::vector<SkeletonEdge> &edges, double z0) : m_z0(z0), m_T(z0)
    {
        const size_t n = poly.size();
        for (size_t i = 0; i < n; ++i) {
            EdgeLine l;
            const Vec2 a = poly[i], b = poly[(i + 1) % n];
            l.dir = (b - a).normalized();
            l.n = l.dir.perpendicular();
            l.c = dot(l.n, a);
            l.e = i < edges.size() ? edges[i] : SkeletonEdge{};
            m_lines.push_back(l);
        }
        std::vector<int> loop;
        for (size_t i = 0; i < n; ++i) {
            Vert v;
            v.p = poly[i];
            v.in = int((i + n - 1) % n);
            v.out = int(i);
            v.birth = node(v.p, z0);
            m_start.push_back(v.birth);
            loop.push_back(int(m_verts.size()));
            m_verts.push_back(v);
        }
        m_loops.push_back(loop);
    }

    Skeleton run()
    {
        Skeleton s;
        const size_t guard = 40 * m_lines.size() + 200;
        bool finished = false;
        for (size_t it = 0; it < guard; ++it) {
            cleanup();
            if (m_loops.empty()) {
                finished = true;
                break;
            }
            for (auto &l : m_loops)
                for (int vi : l)
                    m_verts[size_t(vi)].v = velocity(m_verts[size_t(vi)]);
            if (!step())
                break;
        }
        // Anything left (an outline with no moving edge) stops where it is.
        for (auto &l : m_loops)
            for (int vi : l)
                finalize(vi, node(m_verts[size_t(vi)].p, m_T));
        s.ok = finished;
        for (const Arc &a : m_arcs)
            s.arcs.push_back({m_nodes[size_t(a.n0)], m_nodes[size_t(a.n1)], a.e1, a.e2});
        for (const Vec3 &v : m_nodes)
            s.topZ = std::max(s.topZ, v.z);
        for (int e = 0; e < int(m_lines.size()); ++e) {
            SkeletonFace f;
            f.edge = e;
            if (!faceLoop(e, f.loop))
                s.ok = false;
            if (f.loop.size() >= 3)
                s.faces.push_back(std::move(f));
        }
        return s;
    }

private:
    struct Arc {
        int n0, n1, e1, e2;
    };

    double offset(int e, double z) const
    {
        const SkeletonEdge &k = m_lines[size_t(e)].e;
        if (z <= k.breakZ)
            return k.speed * (z - m_z0);
        return k.speed * (k.breakZ - m_z0) + k.speed2 * (z - k.breakZ);
    }
    double speed(int e) const
    {
        const SkeletonEdge &k = m_lines[size_t(e)].e;
        return m_T >= k.breakZ - 1e-9 ? k.speed2 : k.speed;
    }
    // Signed distance of p inside edge e's line at the current height.
    double inside(int e, Vec2 p) const
    {
        const EdgeLine &l = m_lines[size_t(e)];
        return dot(l.n, p) - l.c - offset(e, m_T);
    }

    Vec2 velocity(const Vert &v) const
    {
        const Vec2 n1 = m_lines[size_t(v.in)].n, n2 = m_lines[size_t(v.out)].n;
        const double s1 = speed(v.in), s2 = speed(v.out);
        const double det = n1.x * n2.y - n1.y * n2.x;
        if (std::abs(det) > 1e-9)
            return {(s1 * n2.y - s2 * n1.y) / det, (n1.x * s2 - n2.x * s1) / det};
        if (dot(n1, n2) > 0)
            return n1 * ((s1 + s2) / 2);
        return {0, 0};
    }

    int node(Vec2 p, double z)
    {
        for (size_t i = 0; i < m_nodes.size(); ++i) {
            const Vec3 &q = m_nodes[i];
            if (std::abs(q.x - p.x) < kTol && std::abs(q.y - p.y) < kTol && std::abs(q.z - z) < kTol)
                return int(i);
        }
        m_nodes.push_back({p.x, p.y, z});
        return int(m_nodes.size()) - 1;
    }
    void arc(int n0, int n1, int e1, int e2)
    {
        if (n0 != n1)
            m_arcs.push_back({n0, n1, e1, e2});
    }
    void finalize(int vi, int n)
    {
        const Vert &v = m_verts[size_t(vi)];
        arc(v.birth, n, v.in, v.out);
    }
    int born(Vec2 p, int in, int out, int n)
    {
        Vert v;
        v.p = p;
        v.in = in;
        v.out = out;
        v.birth = n;
        m_verts.push_back(v);
        return int(m_verts.size()) - 1;
    }

    // Tidies the wavefront at the current height: loops that have closed,
    // edges that have shrunk away, and spikes where a loop has folded flat.
    void cleanup()
    {
        for (int pass = 0; pass < 10000; ++pass) {
            bool changed = false;
            for (size_t li = 0; li < m_loops.size() && !changed; ++li) {
                std::vector<int> &L = m_loops[li];
                const size_t m = L.size();
                if (m <= 2) {
                    if (m == 2) {
                        const Vert &a = m_verts[size_t(L[0])], &b = m_verts[size_t(L[1])];
                        const int na = node(a.p, m_T), nb = node(b.p, m_T);
                        finalize(L[0], na);
                        finalize(L[1], nb);
                        arc(na, nb, a.out, b.out);
                    } else if (m == 1) {
                        finalize(L[0], node(m_verts[size_t(L[0])].p, m_T));
                    }
                    m_loops.erase(m_loops.begin() + long(li));
                    changed = true;
                    break;
                }
                // Edges shrunk to nothing.
                for (size_t k = 0; k < m && !changed; ++k) {
                    const int ia = L[k], ib = L[(k + 1) % m];
                    const Vert a = m_verts[size_t(ia)], b = m_verts[size_t(ib)];
                    if (distance(a.p, b.p) >= kTol)
                        continue;
                    const Vec2 mid = (a.p + b.p) * 0.5;
                    const int n = node(mid, m_T);
                    finalize(ia, n);
                    finalize(ib, n);
                    const int c = born(mid, a.in, b.out, n);
                    if (k + 1 < m) {
                        L[k] = c;
                        L.erase(L.begin() + long(k + 1));
                    } else {
                        L[k] = c;
                        L.erase(L.begin());
                    }
                    changed = true;
                }
                // Spikes: a vertex whose two edges run back along each other.
                for (size_t k = 0; k < m && !changed; ++k) {
                    const int iv = L[k];
                    const Vert v = m_verts[size_t(iv)];
                    const Vec2 din = m_lines[size_t(v.in)].dir, dout = m_lines[size_t(v.out)].dir;
                    if (dot(din, dout) > -0.999)
                        continue;
                    const size_t ka = (k + m - 1) % m, kb = (k + 1) % m;
                    const int ia = L[ka], ib = L[kb];
                    const Vert a = m_verts[size_t(ia)], b = m_verts[size_t(ib)];
                    auto off = [&](Vec2 q) { const Vec2 d = q - v.p; return std::abs(din.x * d.y - din.y * d.x); };
                    if (off(a.p) > kTol || off(b.p) > kTol)
                        continue;  // a sharp corner, not folded flat
                    const double da = dot(v.p - a.p, din), db = dot(v.p - b.p, din);
                    const int nv = node(v.p, m_T);
                    finalize(iv, nv);
                    if (std::abs(da - db) < kTol) {
                        const int n = node(a.p, m_T);
                        arc(nv, n, v.in, v.out);
                        finalize(ia, n);
                        finalize(ib, node(b.p, m_T));
                        if (m == 3) {
                            m_loops.erase(m_loops.begin() + long(li));
                        } else {
                            const int c = born(a.p, a.in, b.out, n);
                            std::vector<int> next;
                            for (size_t j = 0; j < m; ++j)
                                if (j == k)
                                    next.push_back(c);
                                else if (j != ka && j != kb)
                                    next.push_back(L[j]);
                            L = next;
                        }
                    } else if (da < db) {
                        const int n = node(a.p, m_T);
                        arc(nv, n, v.in, v.out);
                        finalize(ia, n);
                        const int c = born(a.p, a.in, v.out, n);
                        std::vector<int> next;
                        for (size_t j = 0; j < m; ++j)
                            if (j == k)
                                next.push_back(c);
                            else if (j != ka)
                                next.push_back(L[j]);
                        L = next;
                    } else {
                        const int n = node(b.p, m_T);
                        arc(nv, n, v.in, v.out);
                        finalize(ib, n);
                        const int c = born(b.p, v.in, b.out, n);
                        std::vector<int> next;
                        for (size_t j = 0; j < m; ++j)
                            if (j == k)
                                next.push_back(c);
                            else if (j != kb)
                                next.push_back(L[j]);
                        L = next;
                    }
                    changed = true;
                }
            }
            if (!changed)
                return;
        }
    }

    // Finds the next event, moves the wavefront up to it and handles it.
    bool step()
    {
        enum Kind { None, EdgeEv, SplitEv, BreakEv };
        Kind kind = None;
        double best = std::numeric_limits<double>::infinity();
        size_t bl = 0, bk = 0, bk2 = 0;
        for (const EdgeLine &l : m_lines)
            if (l.e.breakZ > m_T + 1e-7 && l.e.breakZ - m_T < best) {
                best = l.e.breakZ - m_T;
                kind = BreakEv;
            }
        for (size_t li = 0; li < m_loops.size(); ++li) {
            const std::vector<int> &L = m_loops[li];
            const size_t m = L.size();
            for (size_t k = 0; k < m; ++k) {
                const Vert &a = m_verts[size_t(L[k])], &b = m_verts[size_t(L[(k + 1) % m])];
                const Vec2 dir = m_lines[size_t(a.out)].dir;
                const double len = dot(b.p - a.p, dir), rate = dot(b.v - a.v, dir);
                if (rate < -1e-12 || len < 0) {
                    const double dt = len < 0 ? 0.0 : -len / rate;
                    if (dt < best) {
                        best = dt;
                        kind = EdgeEv;
                        bl = li, bk = k;
                    }
                }
            }
            for (size_t k = 0; k < m; ++k) {
                const Vert &v = m_verts[size_t(L[k])];
                const Vec2 din = m_lines[size_t(v.in)].dir, dout = m_lines[size_t(v.out)].dir;
                if (din.x * dout.y - din.y * dout.x > -1e-9)
                    continue;  // not a reflex corner
                for (size_t k2 = 0; k2 < m; ++k2) {
                    const Vert &p = m_verts[size_t(L[k2])], &q = m_verts[size_t(L[(k2 + 1) % m])];
                    const int e = p.out;
                    if (e == v.in || e == v.out || L[k2] == L[k] || L[(k2 + 1) % m] == L[k])
                        continue;
                    const double s0 = inside(e, v.p);
                    const double rate = dot(m_lines[size_t(e)].n, v.v) - speed(e);
                    if (rate >= -1e-12 || s0 < -kTol)
                        continue;
                    const double dt = std::max(0.0, -s0 / rate);
                    if (dt >= best)
                        continue;
                    const Vec2 dir = m_lines[size_t(e)].dir;
                    const Vec2 hit = v.p + v.v * dt, pp = p.p + p.v * dt, qq = q.p + q.v * dt;
                    const double t = dot(hit - pp, dir), len = dot(qq - pp, dir);
                    if (t < -kTol || t > len + kTol)
                        continue;
                    best = dt;
                    kind = SplitEv;
                    bl = li, bk = k, bk2 = k2;
                }
            }
        }
        if (kind == None)
            return false;
        if (std::getenv("SKEL_DEBUG")) {
            std::fprintf(stderr, "T=%.3f +%.3f kind=%d loop=%zu k=%zu k2=%zu loops:", m_T, best, int(kind), bl, bk, bk2);
            for (auto &l : m_loops) {
                std::fprintf(stderr, " [");
                for (int vi : l)
                    std::fprintf(stderr, " %d/%d(%.1f,%.1f)", m_verts[size_t(vi)].in, m_verts[size_t(vi)].out, m_verts[size_t(vi)].p.x, m_verts[size_t(vi)].p.y);
                std::fprintf(stderr, " ]");
            }
            std::fprintf(stderr, "\n");
        }
        // Move up.
        m_T += best;
        for (auto &l : m_loops)
            for (int vi : l) {
                Vert &v = m_verts[size_t(vi)];
                v.p = v.p + v.v * best;
                // Back onto its two lines, so rounding does not build up.
                const EdgeLine &l1 = m_lines[size_t(v.in)], &l2 = m_lines[size_t(v.out)];
                const double det = l1.n.x * l2.n.y - l1.n.y * l2.n.x;
                if (std::abs(det) > 0.05) {
                    const double c1 = l1.c + offset(v.in, m_T), c2 = l2.c + offset(v.out, m_T);
                    v.p = {(c1 * l2.n.y - c2 * l1.n.y) / det, (l1.n.x * c2 - l2.n.x * c1) / det};
                }
            }
        if (kind == BreakEv) {
            // Every arc ends here and starts again, so each lies in one slope.
            for (auto &L : m_loops)
                for (int &vi : L) {
                    const Vert v = m_verts[size_t(vi)];
                    const int n = node(v.p, m_T);
                    finalize(vi, n);
                    vi = born(v.p, v.in, v.out, n);
                }
            return true;
        }
        std::vector<int> &L = m_loops[bl];
        const size_t m = L.size();
        if (kind == EdgeEv) {
            const int ia = L[bk], ib = L[(bk + 1) % m];
            const Vert a = m_verts[size_t(ia)], b = m_verts[size_t(ib)];
            const Vec2 mid = (a.p + b.p) * 0.5;
            const int n = node(mid, m_T);
            finalize(ia, n);
            finalize(ib, n);
            const int c = born(mid, a.in, b.out, n);
            L[bk] = c;
            L.erase(L.begin() + long((bk + 1) % m));
            return true;
        }
        // Split: the reflex corner reaches an edge and cuts the loop in two.
        const int iv = L[bk];
        const Vert v = m_verts[size_t(iv)];
        const int e = m_verts[size_t(L[bk2])].out;
        const int n = node(v.p, m_T);
        finalize(iv, n);
        const int v1 = born(v.p, v.in, e, n), v2 = born(v.p, e, v.out, n);
        std::vector<int> A{v1}, B{v2};
        for (size_t j = (bk2 + 1) % m; j != bk; j = (j + 1) % m)
            A.push_back(L[j]);
        for (size_t j = (bk + 1) % m;; j = (j + 1) % m) {
            B.push_back(L[j]);
            if (j == bk2)
                break;
        }
        L = A;
        m_loops.push_back(B);
        return true;
    }

    // Walks the boundary of edge e's face: its base, then the arcs beside it.
    bool faceLoop(int e, std::vector<Vec3> &out) const
    {
        const EdgeLine &l = m_lines[size_t(e)];
        auto chart = [&](int ni) {
            const Vec3 &p = m_nodes[size_t(ni)];
            const Vec2 q{p.x, p.y};
            return Vec2{dot(q, l.dir), dot(q, l.n) - l.c + (p.z - m_z0)};
        };
        std::multimap<int, std::pair<int, size_t>> adj;  // node -> (other node, arc)
        for (size_t i = 0; i < m_arcs.size(); ++i) {
            const Arc &a = m_arcs[i];
            if (a.e1 != e && a.e2 != e)
                continue;
            adj.insert({a.n0, {a.n1, i}});
            adj.insert({a.n1, {a.n0, i}});
        }
        const int start = m_start[size_t(e)], end = m_start[(size_t(e) + 1) % m_start.size()];
        std::vector<char> used(m_arcs.size(), 0);
        out.push_back(m_nodes[size_t(start)]);
        int prev = start, cur = end;
        for (size_t guard = 0; guard < 4 * m_arcs.size() + 8; ++guard) {
            if (cur == start)
                return true;
            out.push_back(m_nodes[size_t(cur)]);
            const Vec2 c = chart(cur), back = chart(prev) - c;
            const double base = std::atan2(back.y, back.x);
            int next = -1;
            size_t nextArc = 0;
            double bestTurn = 1e9;
            auto range = adj.equal_range(cur);
            for (auto it = range.first; it != range.second; ++it) {
                if (used[it->second.second])
                    continue;
                const Vec2 d = chart(it->second.first) - c;
                double turn = base - std::atan2(d.y, d.x);  // clockwise from the way back
                while (turn <= 1e-9)
                    turn += 2 * M_PI;
                if (turn < bestTurn) {
                    bestTurn = turn;
                    next = it->second.first;
                    nextArc = it->second.second;
                }
            }
            if (next < 0)
                return false;
            used[nextArc] = 1;
            prev = cur;
            cur = next;
        }
        return false;
    }

    std::vector<EdgeLine> m_lines;
    std::vector<Vert> m_verts;
    std::vector<std::vector<int>> m_loops;
    std::vector<Vec3> m_nodes;
    std::vector<Arc> m_arcs;
    std::vector<int> m_start;
    double m_z0, m_T;
};

} // namespace

Skeleton straightSkeleton(const Polygon &outline, const std::vector<SkeletonEdge> &edges, double z0)
{
    if (outline.size() < 3)
        return {};
    Solver s(outline, edges, z0);
    return s.run();
}

} // namespace hewn
