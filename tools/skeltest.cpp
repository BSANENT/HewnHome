#include "skeleton.h"
#include <cstdio>
#include <cmath>
using namespace hewn;
static void run(const char *name, Polygon p, std::vector<SkeletonEdge> e = {})
{
    if (e.empty()) e.assign(p.size(), SkeletonEdge{});
    Skeleton s = straightSkeleton(p, e, 0);
    double a = 0;
    for (auto &f : s.faces) {
        Polygon q; for (auto &v : f.loop) q.push_back({v.x, v.y});
        a += signedArea(q);
    }
    std::printf("%-12s ok=%d faces=%zu arcs=%zu top=%.3f area %.3f / %.3f\n", name, s.ok, s.faces.size(), s.arcs.size(), s.topZ, a, signedArea(p));
    if (std::getenv("V")) for (auto &f : s.faces) { std::printf("  e%d:", f.edge); for (auto &v : f.loop) std::printf(" (%.2f,%.2f,%.2f)", v.x, v.y, v.z); std::printf("\n"); }
}
int main()
{
    run("square", {{0,0},{10,0},{10,10},{0,10}});
    run("rect", {{0,0},{20,0},{20,10},{0,10}});
    run("L", {{0,0},{40,0},{40,20},{20,20},{20,40},{0,40}});
    run("Lunequal", {{0,0},{40,0},{40,24},{24,24},{24,44},{0,44}});
    run("T", {{0,20},{16,20},{16,0},{32,0},{32,20},{48,20},{48,44},{0,44}});
    run("U", {{0,0},{16,0},{16,24},{36,24},{36,0},{52,0},{52,40},{0,40}});
    run("cross", {{12,0},{28,0},{28,14},{40,14},{40,30},{28,30},{28,44},{12,44},{12,30},{0,30},{0,14},{12,14}});
    run("octagon", {{8,0},{20,0},{28,8},{28,20},{20,28},{8,28},{0,20},{0,8}});
    run("angled", {{0,0},{32,0},{40,8},{40,30},{0,30}});
    run("bay", {{0,0},{14,0},{16,-3},{24,-3},{26,0},{40,0},{40,28},{0,28}});
    run("awing", {{0,0},{36,0},{36,24},{30,24},{40,38},{28,46},{18,32},{18,24},{0,24}});
    run("offset", {{0,0},{27.5,0},{27.5,5},{47.5,5},{47.5,43},{35,43},{35,23.5},{0,23.5}});
    SkeletonEdge g{0}; SkeletonEdge h{};
    run("gablerect", {{0,0},{20,0},{20,10},{0,10}}, {h,g,h,g});
    run("shed", {{0,0},{20,0},{20,10},{0,10}}, {h,g,g,g});
    run("Lgable", {{0,0},{40,0},{40,24},{24,24},{24,44},{0,44}}, {h,g,h,h,g,h});
    SkeletonEdge m{1, 3, 0.3};
    run("mansard", {{0,0},{20,0},{20,10},{0,10}}, {m,m,m,m});
    SkeletonEdge d{1, 2, 0};
    run("dutch", {{0,0},{20,0},{20,10},{0,10}}, {h,d,h,d});
}
#include <random>
struct Fuzz { Fuzz() {
    std::mt19937 rng(7);
    int bad = 0, total = 0;
    auto check = [&](Polygon p, const char *kind, std::vector<SkeletonEdge> e) {
        ++total;
        Skeleton s = straightSkeleton(p, e, 0);
        double a = 0;
        for (auto &f : s.faces) { Polygon q; for (auto &v : f.loop) q.push_back({v.x, v.y}); a += signedArea(q); }
        if (!s.ok || std::abs(a - signedArea(p)) > 1e-6 * signedArea(p) + 1e-3) {
            if (++bad < 6) { std::printf("FAIL %s ok=%d area %.4f/%.4f:", kind, s.ok, a, signedArea(p)); for (auto v : p) std::printf(" {%g,%g}", v.x, v.y); std::printf("  speeds"); for (auto &x : e) std::printf(" %g", x.speed); std::printf("\n"); }
        }
    };
    for (int it = 0; it < 3000; ++it) {
        // skyline
        int n = 2 + int(rng() % 6);
        Polygon p{{0, 0}, {double(n) * 3000, 0}};
        int prevH = -1;
        for (int i = n - 1; i >= 0; --i) {
            int h = 3000 + int(rng() % 4) * 2400;
            if (h == prevH) h += 2400;
            prevH = h;
            p.push_back({double(i + 1) * 3000, double(h)});
            p.push_back({double(i) * 3000, double(h)});
        }
        // drop collinear duplicates
        Polygon q;
        for (size_t i = 0; i < p.size(); ++i) {
            Vec2 a = p[(i + p.size() - 1) % p.size()], b = p[i], c = p[(i + 1) % p.size()];
            if (std::abs((b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x)) > 1e-9) q.push_back(b);
        }
        std::vector<SkeletonEdge> e(q.size());
        check(q, "skyline", e);
        // with random gables
        auto convex = [&](size_t i) { Vec2 a = q[(i + q.size() - 1) % q.size()], b = q[i], c = q[(i + 1) % q.size()]; return (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x) > 0; };
        for (size_t i = 0; i < e.size(); ++i) if (rng() % 3 == 0 && convex(i) && convex((i + 1) % q.size())) e[i].speed = 0;
        bool adjacentStatic = false;
        for (size_t i = 0; i < e.size(); ++i) adjacentStatic |= e[i].speed == 0 && e[(i + 1) % e.size()].speed == 0;
        if (!adjacentStatic) check(q, "skyline-gables", e);
    }
    for (int it = 0; it < 3000; ++it) {
        int n = 3 + int(rng() % 9);
        std::vector<double> ang;
        for (int i = 0; i < n; ++i) ang.push_back(std::uniform_real_distribution<double>(0, 2 * M_PI)(rng));
        std::sort(ang.begin(), ang.end());
        double gap = ang.front() + 2 * M_PI - ang.back();
        for (size_t i = 1; i < ang.size(); ++i) gap = std::max(gap, ang[i] - ang[i - 1]);
        if (gap > M_PI * 0.95) continue;
        Polygon p;
        for (double a : ang) { double r = std::uniform_real_distribution<double>(5, 30)(rng); p.push_back({300 * r * std::cos(a), 300 * r * std::sin(a)}); }
        bool okp = true;
        for (size_t i = 0; i < p.size(); ++i) okp &= distance(p[i], p[(i + 1) % p.size()]) > 50;
        if (!okp || signedArea(p) <= 1) continue;
        { bool flat = false; for (size_t i = 0; i < p.size(); ++i) { Vec2 a = p[(i + p.size() - 1) % p.size()], b = p[i], c = p[(i + 1) % p.size()]; flat |= std::abs((b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x)) < 1e-3 * distance(a, b) * distance(b, c); } if (flat) continue; }
        check(p, "star", std::vector<SkeletonEdge>(p.size()));
    }
    std::printf("fuzz: %d / %d failed\n", bad, total);
} } fuzz;
