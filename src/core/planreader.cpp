#include "planreader.h"

#include "editing.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace hewn {

namespace {

// Big scans are read at about this size: walls are still many pixels thick,
// and it keeps the reading quick.
constexpr int kWorkSide = 2400;

struct Mask {
    int w = 0, h = 0;
    std::vector<std::uint8_t> v;
    Mask() = default;
    Mask(int w_, int h_) : w(w_), h(h_), v(size_t(w_) * size_t(h_), 0) {}
    std::uint8_t &at(int x, int y) { return v[size_t(y) * size_t(w) + size_t(x)]; }
    std::uint8_t at(int x, int y) const { return v[size_t(y) * size_t(w) + size_t(x)]; }
    bool inside(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }
};

GrayImage shrinkBy(const GrayImage &g, int f)
{
    if (f <= 1)
        return g;
    GrayImage out;
    out.width = g.width / f;
    out.height = g.height / f;
    out.pixels.resize(size_t(out.width) * size_t(out.height));
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            int sum = 0;
            for (int j = 0; j < f; ++j)
                for (int i = 0; i < f; ++i)
                    sum += g.at(x * f + i, y * f + j);
            out.pixels[size_t(y) * size_t(out.width) + size_t(x)] = std::uint8_t(sum / (f * f));
        }
    return out;
}

// A plan drawn light on dark (a screenshot of a dark plan, a blueprint)
// is read as if printed dark on white.
GrayImage paperWhite(GrayImage g)
{
    std::vector<int> hist(256, 0);
    for (std::uint8_t v : g.pixels)
        ++hist[v];
    size_t seen = 0;
    int median = 0;
    while (median < 255 && (seen += size_t(hist[size_t(median)])) < g.pixels.size() / 2)
        ++median;
    if (median < 110)
        for (std::uint8_t &v : g.pixels)
            v = std::uint8_t(255 - v);
    return g;
}

// Ink against paper: darker than the paper around it, so shadows across a
// photo don't read as ink. Grey-filled walls count.
Mask inkOf(const GrayImage &g)
{
    const int w = g.width, h = g.height;
    std::vector<std::uint64_t> sum(size_t(w + 1) * size_t(h + 1), 0);
    for (int y = 0; y < h; ++y) {
        std::uint64_t row = 0;
        for (int x = 0; x < w; ++x) {
            row += g.at(x, y);
            sum[size_t(y + 1) * size_t(w + 1) + size_t(x + 1)] = sum[size_t(y) * size_t(w + 1) + size_t(x + 1)] + row;
        }
    }
    const int r = std::max(8, std::min(w, h) / 12);
    Mask m(w, h);
    for (int y = 0; y < h; ++y) {
        const int y0 = std::max(0, y - r), y1 = std::min(h, y + r + 1);
        for (int x = 0; x < w; ++x) {
            const int x0 = std::max(0, x - r), x1 = std::min(w, x + r + 1);
            const auto s = sum[size_t(y1) * size_t(w + 1) + size_t(x1)] - sum[size_t(y0) * size_t(w + 1) + size_t(x1)]
                         - sum[size_t(y1) * size_t(w + 1) + size_t(x0)] + sum[size_t(y0) * size_t(w + 1) + size_t(x0)];
            const double mean = double(s) / double((x1 - x0) * (y1 - y0));
            const int v = g.at(x, y);
            m.at(x, y) = v < 225 && v < 0.86 * mean ? 1 : 0;
        }
    }
    return m;
}

// Each ink pixel's stroke width: the shorter of its horizontal and vertical
// runs. A run only counts as a stroke if the paper either side of it is
// clearly lighter: the edge of a shadow or of the page is not a line.
std::vector<std::uint16_t> strokeWidths(const Mask &m, const GrayImage &g)
{
    constexpr std::uint16_t kNone = 65535;
    auto runs = [&](bool vert, std::vector<std::uint16_t> &out) {
        const int outer = vert ? m.w : m.h, inner = vert ? m.h : m.w;
        auto inkAt = [&](int o, int i) { return vert ? m.at(o, i) : m.at(i, o); };
        auto grey = [&](int o, int i) { return int(vert ? g.at(o, i) : g.at(i, o)); };
        for (int o = 0; o < outer; ++o)
            for (int i = 0; i < inner;) {
                if (!inkAt(o, i)) {
                    ++i;
                    continue;
                }
                int e = i, sum = 0;
                while (e < inner && inkAt(o, e))
                    sum += grey(o, e++);
                const double avg = double(sum) / (e - i);
                const double need = avg + std::max(20.0, 0.15 * avg);
                const int before = i - 2, after = e + 1;
                const bool paper = (before < 0 || grey(o, before) >= need) && (after >= inner || grey(o, after) >= need);
                const auto len = paper ? std::uint16_t(std::min(e - i, 65534)) : kNone;
                for (int k = i; k < e; ++k) {
                    auto &v = out[vert ? size_t(k) * size_t(m.w) + size_t(o) : size_t(o) * size_t(m.w) + size_t(k)];
                    v = std::min(v, len);
                }
                i = e;
            }
    };
    std::vector<std::uint16_t> out(m.v.size(), kNone);
    runs(false, out);
    runs(true, out);
    for (size_t k = 0; k < out.size(); ++k)
        if (!m.v[k])
            out[k] = 0;
    return out;
}

struct Thickness {
    double thin = 0, thick = 0;  // the thinnest and thickest walls
    double share = 0;            // of the ink, the part that is that thick or more
};

Thickness wallThicknesses(const Mask &ink, const std::vector<std::uint16_t> &sw)
{
    std::vector<double> hist(256, 0);
    double total = 0;
    for (size_t i = 0; i < sw.size(); ++i)
        if (ink.v[i]) {
            total += 1;
            if (sw[i] < 65535)
                hist[std::min<int>(sw[i], 255)] += 1;
        }
    // Smooth over a pixel either side (anti-aliased edges).
    std::vector<double> s(256, 0);
    // (Lines 1 or 2 pixels wide are never walls; keep them out of the count.)
    for (int i = 3; i < 255; ++i)
        s[i] = (i > 3 ? hist[i - 1] : 0) + hist[i] + hist[i + 1];
    double best = 0;
    for (int i = 3; i < 200; ++i)
        best = std::max(best, s[i]);
    Thickness t;
    if (best <= 0)
        return t;
    std::vector<int> peaks;
    for (int i = 3; i < 200; ++i)
        if (s[i] >= 0.25 * best && s[i] >= s[i - 1] && s[i] > s[i + 1])
            peaks.push_back(i);
    if (peaks.empty())
        return t;
    t.thick = peaks.back();
    t.thin = t.thick;
    for (int p : peaks)
        if (p >= 0.35 * t.thick) {
            t.thin = p;
            break;
        }
    double thick = 0;
    for (int i = std::max(3, int(std::ceil(t.thin * 0.7))); i < 256; ++i)
        thick += hist[i];
    t.share = total > 0 ? thick / total : 0;
    return t;
}

// Walls drawn as two thin parallel lines: the clear widths between two thin
// lines that run on for many rows (or columns) in a row, from the thinnest
// walls' to the thickest's. {0, 0} if there are none.
std::pair<int, int> outlinedGaps(const Mask &ink, const std::vector<std::uint16_t> &sw)
{
    std::vector<double> hist(80, 0);
    auto scan = [&](bool rows) {
        const int outer = rows ? ink.h : ink.w, inner = rows ? ink.w : ink.h;
        auto inkAt = [&](int o, int i) { return rows ? ink.at(i, o) : ink.at(o, i); };
        auto swAt = [&](int o, int i) { return rows ? sw[size_t(o) * size_t(ink.w) + size_t(i)] : sw[size_t(i) * size_t(ink.w) + size_t(o)]; };
        std::vector<int> prev(size_t(inner), 0), cur(size_t(inner), 0);
        for (int o = 0; o < outer; ++o) {
            std::fill(cur.begin(), cur.end(), 0);
            int lastInkEnd = -1;
            bool lastThin = false;
            for (int i = 0; i < inner;) {
                if (!inkAt(o, i)) {
                    ++i;
                    continue;
                }
                int e = i;
                while (e < inner && inkAt(o, e))
                    ++e;
                const bool thin = e - i <= 4 && swAt(o, i) <= 4;
                if (lastInkEnd >= 0 && thin && lastThin) {
                    const int gap = i - lastInkEnd;
                    if (gap >= 2 && gap < 80) {
                        cur[size_t(lastInkEnd)] = gap;
                        // Counts only if the row before had the same gap here.
                        for (int d = -1; d <= 1; ++d) {
                            const int k = lastInkEnd + d;
                            if (k >= 0 && k < inner && std::abs(prev[size_t(k)] - gap) <= 1) {
                                hist[size_t(gap)] += 1;
                                break;
                            }
                        }
                    }
                }
                lastInkEnd = e;
                lastThin = thin;
                i = e;
            }
            std::swap(prev, cur);
        }
    };
    scan(true);
    scan(false);
    std::vector<double> sm(80, 0);
    for (int g = 3; g < 79; ++g)
        sm[size_t(g)] = hist[size_t(g - 1)] + hist[size_t(g)] + hist[size_t(g + 1)];
    int best = 0;
    for (int g = 3; g < 79; ++g)
        if (sm[size_t(g)] > sm[size_t(best)] || (sm[size_t(g)] == sm[size_t(best)] && hist[size_t(g)] > hist[size_t(best)]))
            best = g;
    // Needs a good run of wall to be believed.
    if (!best || sm[size_t(best)] < 0.15 * std::max(ink.w, ink.h))
        return {0, 0};
    int lo = best, hi = best;
    for (int g = 3; g < 79; ++g)
        if (sm[size_t(g)] >= 0.3 * sm[size_t(best)] && sm[size_t(g)] >= sm[size_t(g - 1)] && sm[size_t(g)] >= sm[size_t(g + 1)]
            && g >= best / 3 && g <= best * 3) {
            lo = std::min(lo, g);
            hi = std::max(hi, g);
        }
    return {lo, hi};
}

// Fills between two thin lines `lo` to `hi` apart, across rows and down columns.
void fillOutlined(Mask &ink, int narrow, int wide)
{
    const int lo = std::max(2, int(std::floor(narrow * 0.75))), hi = int(std::ceil(wide * 1.25)) + 1;
    const int gap = narrow;
    Mask add(ink.w, ink.h);
    for (int pass = 0; pass < 2; ++pass) {
        const bool rows = pass == 0;
        const int outer = rows ? ink.h : ink.w, inner = rows ? ink.w : ink.h;
        auto get = [&](int o, int i) { return rows ? ink.at(i, o) : ink.at(o, i); };
        for (int o = 0; o < outer; ++o) {
            int lastEnd = -1;
            for (int i = 0; i < inner;) {
                if (!get(o, i)) {
                    ++i;
                    continue;
                }
                int e = i;
                while (e < inner && get(o, e))
                    ++e;
                if (lastEnd >= 0 && i - lastEnd >= lo && i - lastEnd <= hi)
                    for (int k = lastEnd; k < i; ++k)
                        (rows ? add.at(k, o) : add.at(o, k)) = 1;
                lastEnd = e;
                i = e;
            }
        }
    }
    // A fill only stands if it is part of a long band (a wall), not one
    // stray row between two strokes of a letter: keep fills whose own run
    // along the band is long.
    const std::vector<std::uint16_t> along = [&] {
        Mask a = add;
        std::vector<std::uint16_t> best(a.v.size(), 0);
        for (int y = 0; y < a.h; ++y)
            for (int x = 0; x < a.w;) {
                if (!a.at(x, y)) { ++x; continue; }
                int e = x;
                while (e < a.w && a.at(e, y)) ++e;
                for (int i = x; i < e; ++i) best[size_t(y) * size_t(a.w) + size_t(i)] = std::uint16_t(std::min(e - x, 65535));
                x = e;
            }
        for (int x = 0; x < a.w; ++x)
            for (int y = 0; y < a.h;) {
                if (!a.at(x, y)) { ++y; continue; }
                int e = y;
                while (e < a.h && a.at(x, e)) ++e;
                for (int j = y; j < e; ++j) {
                    auto &b = best[size_t(j) * size_t(a.w) + size_t(x)];
                    b = std::max<std::uint16_t>(b, std::uint16_t(std::min(e - y, 65535)));
                }
                y = e;
            }
        return best;
    }();
    for (size_t i = 0; i < ink.v.size(); ++i)
        if (add.v[i] && along[i] >= 3 * gap)
            ink.v[i] = 1;
}

// A straight run of wall, horizontal or vertical, in work pixels.
struct Seg {
    bool vert = false;
    double c = 0;          // centre line across (y for horizontal, x for vertical)
    double s0 = 0, s1 = 0; // ends along
    double t = 0;          // thickness
    bool alive = true;
    double length() const { return s1 - s0; }
};

// Bands of wall pixels running along rows (or down columns if `vert`).
std::vector<Seg> bands(const Mask &m, bool vert, int minRun, double minT, double maxT)
{
    const int outer = vert ? m.w : m.h, inner = vert ? m.h : m.w;
    auto get = [&](int o, int i) { return vert ? m.at(o, i) : m.at(i, o); };
    struct Band {
        int o0 = 0, o1 = 0;
        int lastS = 0, lastE = 0;
        std::vector<int> starts, ends;
        bool open = true;
    };
    std::vector<Band> all;
    std::vector<size_t> open;
    for (int o = 0; o < outer; ++o) {
        std::vector<size_t> nextOpen;
        std::vector<bool> used(open.size(), false);
        for (int i = 0; i < inner;) {
            if (!get(o, i)) {
                ++i;
                continue;
            }
            int e = i;
            while (e < inner && get(o, e))
                ++e;
            if (e - i >= minRun) {
                size_t match = SIZE_MAX;
                for (size_t k = 0; k < open.size(); ++k) {
                    if (used[k])
                        continue;
                    const Band &b = all[open[k]];
                    const int ov = std::min(e, b.lastE) - std::max(i, b.lastS);
                    if (ov >= 0.5 * std::min(e - i, b.lastE - b.lastS)) {
                        match = k;
                        break;
                    }
                }
                size_t idx;
                if (match != SIZE_MAX) {
                    used[match] = true;
                    idx = open[match];
                } else {
                    all.push_back({o, o, i, e, {}, {}, true});
                    idx = all.size() - 1;
                }
                Band &b = all[idx];
                b.o1 = o;
                b.lastS = i;
                b.lastE = e;
                b.starts.push_back(i);
                b.ends.push_back(e);
                nextOpen.push_back(idx);
            }
            i = e;
        }
        open = std::move(nextOpen);
    }
    auto median = [](std::vector<int> v) {
        std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end());
        return v[v.size() / 2];
    };
    std::vector<Seg> out;
    for (Band &b : all) {
        const double t = b.o1 - b.o0 + 1;
        if (t < minT || t > maxT)
            continue;
        Seg s;
        s.vert = vert;
        s.c = (b.o0 + b.o1 + 1) / 2.0;
        s.s0 = median(b.starts);
        s.s1 = median(b.ends);
        s.t = t;
        if (s.length() >= std::max(2.0 * t, double(minRun)))
            out.push_back(s);
    }
    return out;
}

// Merges runs of the same wall that overlap (one wall split by a stray line).
void mergeOverlaps(std::vector<Seg> &segs)
{
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t i = 0; i < segs.size(); ++i)
            for (size_t j = i + 1; j < segs.size(); ++j) {
                Seg &a = segs[i], &b = segs[j];
                if (!a.alive || !b.alive || a.vert != b.vert)
                    continue;
                if (std::abs(a.c - b.c) > 0.5 * std::max(a.t, b.t))
                    continue;
                if (std::min(a.s1, b.s1) - std::max(a.s0, b.s0) < -1)
                    continue;
                const double la = a.length(), lb = b.length();
                a.c = (a.c * la + b.c * lb) / (la + lb);
                a.t = std::max(a.t, b.t);
                a.s0 = std::min(a.s0, b.s0);
                a.s1 = std::max(a.s1, b.s1);
                b.alive = false;
                changed = true;
            }
    }
    std::erase_if(segs, [](const Seg &s) { return !s.alive; });
}

struct Gap {
    bool vert = false;
    double c = 0, s0 = 0, s1 = 0, t = 0;
    bool window = false;
    Vec2 swing;
    bool hingeAtB = false;
};

// Counts ink in a box (work pixels, clipped).
int inkIn(const Mask &ink, double x0, double y0, double x1, double y1)
{
    int n = 0;
    const int a = std::max(0, int(std::floor(x0))), b = std::min(ink.w, int(std::ceil(x1)));
    const int c = std::max(0, int(std::floor(y0))), d = std::min(ink.h, int(std::ceil(y1)));
    for (int y = c; y < d; ++y)
        for (int x = a; x < b; ++x)
            n += ink.at(x, y);
    return n;
}

// Box helper that swaps axes for vertical walls: `along` and `across` ranges.
int inkAlongAcross(const Mask &ink, bool vert, double s0, double s1, double c0, double c1)
{
    return vert ? inkIn(ink, c0, s0, c1, s1) : inkIn(ink, s0, c0, s1, c1);
}

// What fills a gap between two pieces of one wall.
Gap readGap(const Mask &ink, const Seg &a, const Seg &b)
{
    Gap g;
    g.vert = a.vert;
    g.c = (a.c + b.c) / 2;
    g.t = std::max(a.t, b.t);
    g.s0 = a.s1;
    g.s1 = b.s0;
    const double len = g.s1 - g.s0;
    // Lines across the gap inside the wall's band: a window.
    const double c0 = g.c - g.t / 2 + 1, c1 = g.c + g.t / 2 - 1;
    int covered = 0, cols = 0;
    for (int s = int(std::ceil(g.s0 + 1)); s < int(std::floor(g.s1 - 1)); ++s) {
        ++cols;
        if (inkAlongAcross(ink, g.vert, s, s + 1, c0, c1) > 0)
            ++covered;
    }
    g.window = cols > 0 && covered >= 0.7 * cols;
    // A door: its open leaf standing square to the wall at one jamb, and
    // the swing arc from there round to the other jamb. Shadows and solid
    // fills don't count: the square beside the gap must be mostly paper.
    auto inkNear = [&](double along, double across) {
        return g.vert ? inkIn(ink, across - 1.5, along - 1.5, across + 2.5, along + 2.5) > 0
                      : inkIn(ink, along - 1.5, across - 1.5, along + 2.5, across + 2.5) > 0;
    };
    double bestScore = 0;
    for (int side : {-1, 1}) {
        const double face = g.c + side * g.t / 2;
        const double area = len * len;
        const int fill = inkAlongAcross(ink, g.vert, g.s0, g.s1, side > 0 ? face : face - len, side > 0 ? face + len : face);
        if (fill > 0.3 * area)
            continue;
        for (int atB = 0; atB < 2; ++atB) {
            const double hinge = atB ? g.s1 : g.s0, toLatch = atB ? -1.0 : 1.0;
            int leaf = 0, arc = 0, leafN = 0, arcN = 0;
            for (double k = len * 0.15; k <= len * 0.9; k += std::max(1.0, len / 30)) {
                ++leafN;
                leaf += inkNear(hinge + toLatch * 1.5, face + side * k);
            }
            for (double deg = 15; deg <= 75; deg += 4) {
                const double r = deg * 3.14159265358979 / 180;
                ++arcN;
                // The leaf is often a little shorter than the gap (jambs, stops).
                for (double k : {1.0, 0.94, 0.88})
                    if (inkNear(hinge + toLatch * k * len * std::cos(r), face + side * k * len * std::sin(r))) {
                        ++arc;
                        break;
                    }
            }
            const double leafFrac = double(leaf) / leafN, arcFrac = double(arc) / arcN;
            // Over a window symbol it takes both, clearly: a dimension line or a
            // bed beside a window shouldn't turn it into a door.
            const bool door = g.window ? leafFrac >= 0.7 && arcFrac >= 0.45
                                       : arcFrac >= 0.6 || (leafFrac >= 0.8 && arcFrac >= 0.3);
            const double score = leafFrac + arcFrac;
            if (door && score > bestScore) {
                bestScore = score;
                g.swing = g.vert ? Vec2{double(side), 0} : Vec2{0, double(side)};
                g.hingeAtB = atB;
            }
        }
    }
    if (bestScore > 0)
        g.window = false;
    return g;
}

struct UnionFind {
    std::vector<size_t> p;
    explicit UnionFind(size_t n) : p(n) { std::iota(p.begin(), p.end(), 0); }
    size_t find(size_t i) { return p[i] == i ? i : p[i] = find(p[i]); }
    void join(size_t a, size_t b) { p[find(a)] = find(b); }
};

} // namespace

double planSkewDegrees(const GrayImage &image)
{
    if (image.isNull())
        return 0;
    const int f = std::max(1, (std::max(image.width, image.height) + 799) / 800);
    const Mask ink = inkOf(paperWhite(shrinkBy(image, f)));
    std::vector<std::pair<double, double>> pts;
    for (int y = 0; y < ink.h; ++y)
        for (int x = 0; x < ink.w; ++x)
            if (ink.at(x, y))
                pts.push_back({x - ink.w / 2.0, y - ink.h / 2.0});
    if (pts.size() < 50)
        return 0;
    const int n = int(std::hypot(ink.w, ink.h)) + 4;
    auto score = [&](double deg) {
        const double a = deg * 3.14159265358979 / 180.0, sn = std::sin(a), cs = std::cos(a);
        std::vector<double> rows(size_t(n), 0), cols(size_t(n), 0);
        for (auto [x, y] : pts) {
            const int r = int(std::lround(-x * sn + y * cs + n / 2.0));
            const int c = int(std::lround(x * cs + y * sn + n / 2.0));
            if (r >= 0 && r < n)
                rows[size_t(r)] += 1;
            if (c >= 0 && c < n)
                cols[size_t(c)] += 1;
        }
        double s = 0;
        for (int i = 0; i < n; ++i)
            s += rows[size_t(i)] * rows[size_t(i)] + cols[size_t(i)] * cols[size_t(i)];
        return s;
    };
    double best = 0, bestScore = score(0);
    for (double d = -10; d <= 10.001; d += 0.5)
        if (const double s = score(d); s > bestScore) {
            bestScore = s;
            best = d;
        }
    const double coarse = best;
    for (double d = coarse - 0.5; d <= coarse + 0.5001; d += 0.05)
        if (const double s = score(d); s > bestScore) {
            bestScore = s;
            best = d;
        }
    return std::abs(best) < 0.1 ? 0 : best;
}

PlanReading readFloorPlan(const GrayImage &source)
{
    PlanReading out;
    if (source.isNull())
        return out;
    const int f = std::max(1, (std::max(source.width, source.height) + kWorkSide - 1) / kWorkSide);
    const GrayImage g = paperWhite(shrinkBy(source, f));
    Mask ink = inkOf(g);
    std::vector<std::uint16_t> sw = strokeWidths(ink, g);
    Thickness th = wallThicknesses(ink, sw);
    Mask lines;  // outlined walls: the lines before filling between them
    // Walls drawn as outlines: little of the ink is thick. Fill between the
    // pairs of lines and look again.
    if (th.thick <= 0 || th.share < 0.2) {
        if (const auto [lo, hi] = outlinedGaps(ink, sw); lo > 0) {
            lines = ink;
            fillOutlined(ink, lo, hi);
            sw = strokeWidths(ink, g);
            const Thickness filled = wallThicknesses(ink, sw);
            if (filled.thick > 0 && filled.share > th.share) {
                th = filled;
                out.outlinedWalls = true;
            } else {
                ink = lines;
                lines = Mask();
                sw = strokeWidths(ink, g);
            }
        }
    }
    // Walls drawn thinner than this are just lines and text: a page of
    // notes, or a plan too small to read.
    if (th.thick < 4)
        return out;
    const Mask &original = ink;
    const double minT = std::max(2.0, std::floor(th.thin * 0.6));
    const double maxT = th.thick * 2.0 + 2;
    Mask walls(ink.w, ink.h);
    for (size_t i = 0; i < ink.v.size(); ++i)
        walls.v[i] = ink.v[i] && sw[i] >= minT && sw[i] <= maxT ? 1 : 0;

    const int minRun = int(std::ceil(th.thick * 1.6)) + 1;
    std::vector<Seg> segs = bands(walls, false, minRun, minT, maxT);
    {
        auto v = bands(walls, true, minRun, minT, maxT);
        segs.insert(segs.end(), v.begin(), v.end());
    }
    // A drawing's border frame is not a wall.
    std::erase_if(segs, [&](const Seg &s) { return s.length() > 0.85 * (s.vert ? ink.h : ink.w); });
    mergeOverlaps(segs);

    // Outlined walls: a window is drawn as the wall's two lines with a third
    // (or more) down the middle. Break the wall there; the gap reads as a window below.
    if (out.outlinedWalls) {
        std::vector<Seg> split;
        for (const Seg &s : segs) {
            const double c0 = s.c - s.t / 6, c1 = s.c + s.t / 6;
            std::vector<std::pair<double, double>> runs;
            double start = -1;
            for (int a = int(s.s0 + s.t); a <= int(s.s1 - s.t); ++a) {
                const bool mid = a < int(s.s1 - s.t) && inkAlongAcross(lines, s.vert, a, a + 1, c0, c1) > 0;
                if (mid && start < 0)
                    start = a;
                if (!mid && start >= 0) {
                    if (a - start >= 3 * th.thin)
                        runs.push_back({start, a});
                    start = -1;
                }
            }
            Seg piece = s;
            for (auto [r0, r1] : runs) {
                Seg left = piece;
                left.s1 = r0;
                split.push_back(left);
                piece.s0 = r1;
            }
            split.push_back(piece);
        }
        segs = std::move(split);
    }

    // Openings: two pieces of one wall in a line with a gap between them.
    double outerL = 1e18, outerR = -1e18, outerT = 1e18, outerB = -1e18;
    for (const Seg &s : segs) {
        if (s.vert) {
            outerL = std::min(outerL, s.c);
            outerR = std::max(outerR, s.c);
        } else {
            outerT = std::min(outerT, s.c);
            outerB = std::max(outerB, s.c);
        }
    }
    auto onOutline = [&](const Seg &s) {
        const double tol = 1.5 * th.thick;
        return s.vert ? std::abs(s.c - outerL) < tol || std::abs(s.c - outerR) < tol
                      : std::abs(s.c - outerT) < tol || std::abs(s.c - outerB) < tol;
    };
    std::vector<Gap> gaps;
    for (bool changed = true; changed;) {
        changed = false;
        std::sort(segs.begin(), segs.end(), [](const Seg &a, const Seg &b) { return a.s0 < b.s0; });
        for (size_t i = 0; i < segs.size() && !changed; ++i)
            for (size_t j = 0; j < segs.size() && !changed; ++j) {
                Seg &a = segs[i], &b = segs[j];
                if (i == j || a.vert != b.vert || b.s0 < a.s1)
                    continue;
                const double t = std::max(a.t, b.t);
                if (std::abs(a.c - b.c) > 0.5 * t || std::min(a.t, b.t) < 0.5 * t)
                    continue;
                const double len = b.s0 - a.s1;
                if (len > 40 * th.thick)
                    continue;
                // The nearest piece along the line only.
                bool between = false;
                for (size_t k = 0; k < segs.size(); ++k)
                    if (k != i && k != j && segs[k].vert == a.vert && std::abs(segs[k].c - a.c) <= 0.5 * t
                        && segs[k].s0 >= a.s1 && segs[k].s0 < b.s0)
                        between = true;
                if (between)
                    continue;
                Gap gap = readGap(original, a, b);
                const bool door = gap.swing.x != 0 || gap.swing.y != 0;
                // Pieces of a wall split by a crossing wall's band, or a gap
                // too narrow for a door or window, are just one wall.
                if (len <= 1.5 * th.thick + 1 || (!door && len < 3 * th.thin)) {
                    a.s1 = b.s1;
                    a.c = (a.c + b.c) / 2;
                    a.t = t;
                    segs.erase(segs.begin() + long(j));
                    changed = true;
                    continue;
                }
                const bool outline = onOutline(a) && onOutline(b);
                const bool ok = (gap.window && (len <= 16 * th.thick || outline)) || len <= 12 * th.thick || (door && len <= 24 * th.thick)
                                || (outline && len <= 40 * th.thick);
                if (!ok)
                    continue;
                gaps.push_back(gap);
                a.s1 = b.s1;
                a.c = (a.c + b.c) / 2;
                a.t = t;
                segs.erase(segs.begin() + long(j));
                changed = true;
            }
    }

    // A door or window right at the end of a wall: the wall stops short of
    // the wall it runs into. Carry it on to that wall, with the opening.
    {
        auto meets = [&](const Seg &s, double e) {
            for (const Seg &o : segs)
                if (o.vert != s.vert && s.c >= o.s0 - s.t && s.c <= o.s1 + s.t && std::abs(o.c - e) <= o.t / 2 + 0.75 * th.thick + 2)
                    return true;
            return false;
        };
        const std::vector<Seg> before = segs;
        for (Seg &s : segs)
            for (int end = 0; end < 2; ++end) {
                const double e = end == 0 ? s.s0 : s.s1;
                if (meets(s, e))
                    continue;
                // Only a wall that is tied in at its other end, or a long
                // one: not a bold word or the edge of a shadow.
                if (!meets(s, end == 0 ? s.s1 : s.s0) && s.length() < 8 * th.thick)
                    continue;
                const Seg *hit = nullptr;
                double bestLen = 12 * th.thick;
                for (const Seg &o : before) {
                    if (o.vert == s.vert || s.c < o.s0 - s.t || s.c > o.s1 + s.t)
                        continue;
                    const double len = end == 0 ? e - (o.c + o.t / 2) : (o.c - o.t / 2) - e;
                    if (len > 1.5 * th.thick && len <= bestLen) {
                        bestLen = len;
                        hit = &o;
                    }
                }
                if (!hit)
                    continue;
                Seg face = s;
                if (end == 0) {
                    face.s1 = hit->c + hit->t / 2;
                } else {
                    face.s0 = hit->c - hit->t / 2;
                }
                const Gap gap = end == 0 ? readGap(original, face, s) : readGap(original, s, face);
                const bool door = gap.swing.x != 0 || gap.swing.y != 0;
                if (!gap.window && !door && bestLen > 6 * th.thick)
                    continue;
                gaps.push_back(gap);
                (end == 0 ? s.s0 : s.s1) = hit->c;
            }
    }

    // Join the walls: an end at (or just short of) a wall running the other
    // way moves to that wall's centre line.
    const size_t n = segs.size();
    UnionFind joined(n);
    std::vector<Seg> snapped = segs;
    for (size_t i = 0; i < n; ++i)
        for (int end = 0; end < 2; ++end) {
            const Seg &s = segs[i];
            const double e = end == 0 ? s.s0 : s.s1;
            double bestD = 1e18;
            size_t best = SIZE_MAX;
            for (size_t k = 0; k < n; ++k) {
                const Seg &o = segs[k];
                if (o.vert == s.vert)
                    continue;
                // Corners where both walls stop a little short still meet.
                const double reach = s.t + o.t + th.thick;
                if (s.c < o.s0 - reach || s.c > o.s1 + reach)
                    continue;
                const double d = std::abs(o.c - e);
                if (d <= o.t / 2 + th.thick + 2 && d < bestD) {
                    bestD = d;
                    best = k;
                }
            }
            if (best != SIZE_MAX) {
                (end == 0 ? snapped[i].s0 : snapped[i].s1) = segs[best].c;
                joined.join(i, best);
            }
        }
    // Walls that cross are joined too.
    for (size_t i = 0; i < n; ++i)
        for (size_t k = 0; k < n; ++k)
            if (segs[i].vert != segs[k].vert && segs[k].c > snapped[i].s0 && segs[k].c < snapped[i].s1
                && snapped[i].c > snapped[k].s0 && snapped[i].c < snapped[k].s1)
                joined.join(i, k);
    segs = snapped;

    // Keep the house: drop small loose bits (a bold title, a scale bar).
    std::vector<double> compLen(n, 0);
    for (size_t i = 0; i < n; ++i)
        compLen[joined.find(i)] += segs[i].length();
    const double biggest = n ? *std::max_element(compLen.begin(), compLen.end()) : 0;
    std::vector<int> index(n, -1);
    for (size_t i = 0; i < n; ++i) {
        const Seg &s = segs[i];
        if (compLen[joined.find(i)] < 0.15 * biggest || s.length() < std::max(1.0, 0.75 * s.t))
            continue;
        index[i] = int(out.walls.size());
        ReadWall w;
        w.a = s.vert ? Vec2{s.c, s.s0} : Vec2{s.s0, s.c};
        w.b = s.vert ? Vec2{s.c, s.s1} : Vec2{s.s1, s.c};
        w.thickness = s.t;
        out.walls.push_back(w);
    }

    for (const Gap &g : gaps)
        for (size_t i = 0; i < n; ++i) {
            const Seg &s = segs[i];
            if (index[i] < 0 || s.vert != g.vert || std::abs(s.c - g.c) > s.t / 2 || g.s0 < s.s0 - 1 || g.s1 > s.s1 + 1)
                continue;
            ReadOpening o;
            o.wall = index[i];
            o.from = g.s0 - s.s0;
            o.to = g.s1 - s.s0;
            o.window = g.window;
            o.swing = g.swing;
            o.hingeAtB = g.hingeAtB;
            out.openings.push_back(o);
            break;
        }

    // Walls as thin as a pen line are letters and table rules, not a plan.
    if (!out.walls.empty()) {
        std::vector<double> t;
        for (const ReadWall &w : out.walls)
            t.push_back(w.thickness);
        std::nth_element(t.begin(), t.begin() + long(t.size() / 2), t.end());
        if (t[t.size() / 2] < 3.5)
            return PlanReading();
    }

    // Outside or in: flood the paper from the edges of the picture, stopping
    // at walls (openings are part of their walls, so the house is closed).
    {
        Mask solid(ink.w, ink.h);
        for (const ReadWall &w : out.walls) {
            const double h = w.thickness / 2 + 1;
            const int x0 = std::max(0, int(std::floor(std::min(w.a.x, w.b.x) - h)));
            const int x1 = std::min(ink.w - 1, int(std::ceil(std::max(w.a.x, w.b.x) + h)));
            const int y0 = std::max(0, int(std::floor(std::min(w.a.y, w.b.y) - h)));
            const int y1 = std::min(ink.h - 1, int(std::ceil(std::max(w.a.y, w.b.y) + h)));
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x)
                    solid.at(x, y) = 1;
        }
        Mask outside(ink.w, ink.h);
        std::vector<std::pair<int, int>> stack;
        auto push = [&](int x, int y) {
            if (solid.inside(x, y) && !solid.at(x, y) && !outside.at(x, y)) {
                outside.at(x, y) = 1;
                stack.push_back({x, y});
            }
        };
        for (int x = 0; x < ink.w; ++x) {
            push(x, 0);
            push(x, ink.h - 1);
        }
        for (int y = 0; y < ink.h; ++y) {
            push(0, y);
            push(ink.w - 1, y);
        }
        while (!stack.empty()) {
            const auto [x, y] = stack.back();
            stack.pop_back();
            push(x + 1, y);
            push(x - 1, y);
            push(x, y + 1);
            push(x, y - 1);
        }
        // Whether a stretch of wall (from..to along it) has the outside on one side.
        auto exteriorAlong = [&](const ReadWall &w, double from, double to) {
            const Vec2 d = w.b - w.a;
            const double len = d.length();
            const Vec2 u = d * (1.0 / len), nrm{-u.y, u.x};
            const double off = w.thickness / 2 + std::max(3.0, w.thickness * 0.75);
            const double span = to - from;
            int sides[2] = {0, 0}, samples = 0;
            for (double s = from + span * 0.15; s <= from + span * 0.85; s += std::max(1.0, span / 40)) {
                ++samples;
                for (int k = 0; k < 2; ++k) {
                    const Vec2 q = w.a + u * s + nrm * (k ? off : -off);
                    const int x = int(q.x), y = int(q.y);
                    if (!outside.inside(x, y) || outside.at(x, y))
                        ++sides[k];
                }
            }
            return samples > 0 && std::max(sides[0], sides[1]) >= 0.5 * samples && std::min(sides[0], sides[1]) < 0.5 * samples;
        };
        // A wall can be outside for part of its length (where a wing steps
        // out from it) and inside for the rest: split it where walls meet it.
        std::vector<ReadWall> walls;
        std::vector<ReadOpening> openings;
        for (size_t i = 0; i < out.walls.size(); ++i) {
            const ReadWall w = out.walls[i];
            const Vec2 d = w.b - w.a;
            const double len = d.length();
            if (len < 1)
                continue;
            const Vec2 u = d * (1.0 / len);
            std::vector<double> cuts{0.0};
            for (const ReadWall &o : out.walls) {
                if (&o == &out.walls[i])
                    continue;
                for (Vec2 e : {o.a, o.b}) {
                    const double along = dot(e - w.a, u);
                    const double off = std::abs(dot(e - w.a, Vec2{-u.y, u.x}));
                    if (off < 1.5 && along > w.thickness && along < len - w.thickness)
                        cuts.push_back(along);
                }
            }
            cuts.push_back(len);
            std::sort(cuts.begin(), cuts.end());
            std::vector<std::pair<double, bool>> runs;  // end of each run, and whether it is outside
            for (size_t k = 0; k + 1 < cuts.size(); ++k) {
                const bool ext = exteriorAlong(w, cuts[k], cuts[k + 1]);
                if (!runs.empty() && runs.back().second == ext)
                    runs.back().first = cuts[k + 1];
                else
                    runs.push_back({cuts[k + 1], ext});
            }
            double start = 0;
            for (auto [end, ext] : runs) {
                ReadWall piece = w;
                piece.a = w.a + u * start;
                piece.b = w.a + u * end;
                piece.exterior = ext;
                for (const ReadOpening &o : out.openings)
                    if (size_t(o.wall) == i && o.from >= start - 1 && o.to <= end + 1) {
                        ReadOpening moved = o;
                        moved.wall = int(walls.size());
                        moved.from -= start;
                        moved.to -= start;
                        openings.push_back(moved);
                    }
                walls.push_back(piece);
                start = end;
            }
        }
        out.walls = std::move(walls);
        out.openings = std::move(openings);
    }


    // Back to the picture's own pixels.
    std::vector<double> ext;
    out.left = out.top = 1e18;
    out.right = out.bottom = -1e18;
    bool any = std::any_of(out.walls.begin(), out.walls.end(), [](const ReadWall &w) { return w.exterior; });
    for (ReadWall &w : out.walls) {
        w.a = w.a * double(f);
        w.b = w.b * double(f);
        w.thickness *= f;
        if (w.exterior)
            ext.push_back(w.thickness);
        if (w.exterior || !any) {
            const double h = w.thickness / 2;
            out.left = std::min({out.left, w.a.x - h, w.b.x - h});
            out.right = std::max({out.right, w.a.x + h, w.b.x + h});
            out.top = std::min({out.top, w.a.y - h, w.b.y - h});
            out.bottom = std::max({out.bottom, w.a.y + h, w.b.y + h});
        }
    }
    for (ReadOpening &o : out.openings) {
        o.from *= f;
        o.to *= f;
    }
    if (out.walls.empty())
        out.left = out.top = out.right = out.bottom = 0;
    if (!ext.empty()) {
        std::nth_element(ext.begin(), ext.begin() + long(ext.size() / 2), ext.end());
        out.wallThickness = ext[ext.size() / 2];
    } else {
        out.wallThickness = th.thick * f;
    }
    return out;
}

double guessPlanScale(const PlanReading &reading, const Project &project)
{
    if (reading.wallThickness <= 0)
        return 10.0;
    return project.defaults.exteriorWallThickness / reading.wallThickness;
}

PlanBuildResult buildReadPlan(Project &p, const PlanReading &reading, double s, Vec2 origin, bool openings, bool rooms)
{
    PlanBuildResult result;
    if (s <= 0)
        return result;
    auto model = [&](Vec2 px) { return origin + Vec2{px.x * s, -px.y * s}; };
    std::vector<Id> ids;
    for (const ReadWall &rw : reading.walls) {
        Wall w = p.makeWall(model(rw.a), model(rw.b), rw.exterior ? WallKind::Exterior : WallKind::Interior);
        if (w.length() < units::inches(3)) {
            ids.push_back(0);
            continue;
        }
        p.addWall(w);
        ids.push_back(w.id);
        ++result.walls;
    }
    if (openings)
        for (const ReadOpening &ro : reading.openings) {
            if (ro.wall < 0 || size_t(ro.wall) >= ids.size() || !ids[size_t(ro.wall)])
                continue;
            const ReadWall &rw = reading.walls[size_t(ro.wall)];
            const Wall *w = p.wall(ids[size_t(ro.wall)]);
            if (!w)
                continue;
            double width = (ro.to - ro.from) * s;
            const double centre = (ro.from + ro.to) / 2 * s;
            if (width < units::inches(14))
                continue;
            Opening o = p.makeOpening(w->id, ro.window ? OpeningKind::Window : OpeningKind::Door, centre);
            if (ro.window) {
                width = std::round(width / units::inches(2)) * units::inches(2);
                // Lines across a gap inside the house: closet sliders, not a window.
                if (!rw.exterior) {
                    o = p.makeOpening(w->id, OpeningKind::Door, centre);
                    setDoorStyle(o, DoorStyle::Bifold, p.defaults);
                }
            } else {
                const bool arc = ro.swing.x != 0 || ro.swing.y != 0;
                if (rw.exterior && width >= units::feet(7.5))
                    setDoorStyle(o, DoorStyle::Garage, p.defaults);
                else if (arc && width > units::feet(4.5))
                    setDoorStyle(o, DoorStyle::Double, p.defaults);
                else if (!arc && !rw.exterior && width >= units::feet(4))
                    setDoorStyle(o, DoorStyle::Cased, p.defaults);
                width = std::round(width / units::inches(2)) * units::inches(2);
                if (arc) {
                    const Vec2 dir = (w->end - w->start).normalized();
                    const Vec2 toward{ro.swing.x, -ro.swing.y};
                    o.swingFlipped = dot(toward, dir.perpendicular()) < 0;
                    o.hingeAtEnd = ro.hingeAtB;
                }
            }
            o.width = std::min(width, w->length() - units::inches(2));
            o.offset = std::clamp(centre, o.width / 2, w->length() - o.width / 2);
            p.addOpening(o);
            ++(o.kind == OpeningKind::Window ? result.windows : result.doors);
        }
    if (rooms && result.walls >= 3) {
        double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
        std::vector<const Wall *> mine;
        for (Id id : ids)
            if (const Wall *w = id ? p.wall(id) : nullptr) {
                mine.push_back(w);
                x0 = std::min({x0, w->start.x, w->end.x});
                x1 = std::max({x1, w->start.x, w->end.x});
                y0 = std::min({y0, w->start.y, w->end.y});
                y1 = std::max({y1, w->start.y, w->end.y});
            }
        const double bboxArea = (x1 - x0) * (y1 - y0);
        const double step = std::max(units::feet(1), std::max(x1 - x0, y1 - y0) / 80);
        std::vector<Polygon> found;
        for (double y = y0 + step / 2; y < y1; y += step)
            for (double x = x0 + step / 2; x < x1; x += step) {
                const Vec2 at{x, y};
                bool skip = false;
                for (const Wall *w : mine)
                    if (distance(closestPointOnSegment(at, w->start, w->end), at) < w->thickness / 2 + units::inches(2)) {
                        skip = true;
                        break;
                    }
                for (const Polygon &poly : found)
                    if (!skip && containsPoint(poly, at))
                        skip = true;
                for (const Room &r : p.rooms())
                    if (!skip && r.level == p.activeLevel() && containsPoint(r.boundary, at))
                        skip = true;
                if (skip)
                    continue;
                const auto poly = enclosedArea(p, p.activeLevel(), at);
                if (!poly)
                    continue;
                found.push_back(*poly);
                const double a = std::abs(area(*poly));
                if (a < units::feet(1) * units::feet(1) * 12 || a > bboxArea * 1.01)
                    continue;
                p.addRoom(p.makeRoom(*poly));
                ++result.rooms;
            }
    }
    return result;
}

} // namespace hewn
