#include "layoutmerge.h"

#include "layout.h"

#include <QObject>
#include <cmath>
#include <map>
#include <set>

namespace hewn {

namespace {

bool isPlanView(LayoutViewKind k)
{
    return k == LayoutViewKind::Plan || k == LayoutViewKind::Site || k == LayoutViewKind::Foundation || k == LayoutViewKind::Framing ||
           k == LayoutViewKind::Plumbing || k == LayoutViewKind::Hvac || k == LayoutViewKind::Electrical || k == LayoutViewKind::RoomSizes;
}

// Kinds whose arg names one of a run that shifts as the plan changes (the
// third kitchen wall, a detail id on the second details sheet): matched by
// their place on the sheet, not by the arg.
bool argShifts(LayoutViewKind k)
{
    return k == LayoutViewKind::Interior || k == LayoutViewKind::WallFraming || k == LayoutViewKind::Detail || k == LayoutViewKind::WallSection;
}

QString viewIdentity(const LayoutView &v)
{
    QString id = layoutViewKindKey(v.kind);
    if (!argShifts(v.kind) && v.kind != LayoutViewKind::Text && v.kind != LayoutViewKind::Image && !v.arg.isEmpty())
        id += QLatin1Char('=') + v.arg;
    if (isPlanView(v.kind))
        id += QStringLiteral("@%1").arg(v.level);
    if (v.page >= 0 && (v.kind == LayoutViewKind::Schedules || v.kind == LayoutViewKind::Materials))
        id += QStringLiteral("p%1").arg(v.page);
    return id;
}

// Each view's identity on its sheet, with "#n" for the n-th of the same.
std::vector<QString> viewKeys(const LayoutSheet &sh)
{
    std::map<QString, int> seen;
    std::vector<QString> keys;
    for (const LayoutView &v : sh.views) {
        const QString id = viewIdentity(v);
        keys.push_back(QStringLiteral("%1#%2").arg(id).arg(++seen[id]));
    }
    return keys;
}

QString sheetSignature(const LayoutSheet &sh)
{
    QStringList parts;
    for (const LayoutView &v : sh.views)
        parts << viewIdentity(v);
    return parts.join(QLatin1Char(','));
}

bool near(double a, double b) { return std::abs(a - b) < 1e-4; }

void refit(std::vector<LayoutSheet> &sheets, const LayoutRect &from, const LayoutRect &to)
{
    if (from.w <= 0 || from.h <= 0 || (near(from.x, to.x) && near(from.y, to.y) && near(from.w, to.w) && near(from.h, to.h)))
        return;
    const double kx = to.w / from.w, ky = to.h / from.h;
    for (LayoutSheet &sheet : sheets)
        for (LayoutView &v : sheet.views) {
            v.x = to.x + (v.x - from.x) * kx, v.y = to.y + (v.y - from.y) * ky;
            v.w *= kx, v.h *= ky;
            v.panX *= kx, v.panY *= ky;
        }
}

QString sheetName(const LayoutSheet &sh)
{
    return sh.number.isEmpty() ? sh.title : QStringLiteral("%1  %2").arg(sh.number, sh.title);
}

// A view's fields, in groups that are kept or updated together.
struct Groups {
    static bool place(const LayoutView &a, const LayoutView &b) { return near(a.x, b.x) && near(a.y, b.y) && near(a.w, b.w) && near(a.h, b.h); }
    static bool crop(const LayoutView &a, const LayoutView &b) { return near(a.panX, b.panX) && near(a.panY, b.panY); }
    static bool scale(const LayoutView &a, const LayoutView &b) { return a.scale == b.scale && a.customScale == b.customScale; }
    static bool title(const LayoutView &a, const LayoutView &b) { return a.title == b.title && a.showTitle == b.showTitle; }
    static bool layers(const LayoutView &a, const LayoutView &b) { return a.layerSet == b.layerSet; }
    static bool page(const LayoutView &a, const LayoutView &b) { return a.page == b.page; }
    static bool content(const LayoutView &a, const LayoutView &b) { return a.arg == b.arg && a.level == b.level; }
};

// Three-way merge of one view: start from yours (so anything not listed here
// stays as you have it), and take the fresh value of every group you left alone.
LayoutView mergeView(const LayoutView &base, const LayoutView &mine, const LayoutView &fresh, QStringList *what)
{
    if (mine == base)
        return fresh;
    LayoutView out = mine;
    if (Groups::place(mine, base))
        out.x = fresh.x, out.y = fresh.y, out.w = fresh.w, out.h = fresh.h;
    else if (what)
        *what << QObject::tr("moved or resized");
    if (Groups::crop(mine, base))
        out.panX = fresh.panX, out.panY = fresh.panY;
    else if (what)
        *what << QObject::tr("cropped");
    if (Groups::scale(mine, base))
        out.scale = fresh.scale, out.customScale = fresh.customScale;
    else if (what)
        *what << QObject::tr("scale");
    if (Groups::title(mine, base))
        out.title = fresh.title, out.showTitle = fresh.showTitle;
    else if (what)
        *what << QObject::tr("title");
    if (Groups::layers(mine, base))
        out.layerSet = fresh.layerSet;
    else if (what)
        *what << QObject::tr("layers");
    if (Groups::page(mine, base))
        out.page = fresh.page;
    if (Groups::content(mine, base))
        out.arg = fresh.arg, out.level = fresh.level;
    else if (what)
        *what << QObject::tr("what it shows");
    return out;
}

// One sheet: the views you left alone follow the fresh layout, yours stay.
LayoutSheet mergeSheet(const LayoutSheet &base, const LayoutSheet &mine, const LayoutSheet &fresh, QStringList *changes, const Project *project)
{
    LayoutSheet out = fresh;
    out.number = mine.number != base.number ? mine.number : fresh.number;
    out.title = mine.title != base.title ? mine.title : fresh.title;
    const QString name = sheetName(out);
    if (changes) {
        if (mine.number != base.number)
            *changes << QObject::tr("%1: you renumbered it").arg(name);
        if (mine.title != base.title)
            *changes << QObject::tr("%1: you renamed it").arg(name);
    }
    const std::vector<QString> bk = viewKeys(base), mk = viewKeys(mine), fk = viewKeys(fresh);
    auto find = [](const std::vector<QString> &keys, const QString &k) {
        const auto it = std::find(keys.begin(), keys.end(), k);
        return it == keys.end() ? -1 : int(it - keys.begin());
    };
    auto viewName = [&](const LayoutView &v) {
        const QString t = project ? layoutViewTitle(*project, v) : QString();
        return t.isEmpty() ? layoutViewKindName(v.kind).toLower() : t;
    };
    out.views.clear();
    // In your order: your views (merged where the plan set still has them), then new ones.
    for (size_t i = 0; i < mine.views.size(); ++i) {
        const int b = find(bk, mk[i]), f = find(fk, mk[i]);
        if (b < 0) {
            out.views.push_back(mine.views[i]);  // you added it
            if (changes)
                *changes << QObject::tr("%1: you added the %2").arg(name, viewName(mine.views[i]));
            continue;
        }
        if (f < 0) {
            if (mine.views[i] == base.views[size_t(b)])
                continue;  // the plan set no longer has it, and you hadn't touched it
            out.views.push_back(mine.views[i]);
            continue;
        }
        QStringList what;
        out.views.push_back(mergeView(base.views[size_t(b)], mine.views[i], fresh.views[size_t(f)], &what));
        if (changes && !what.isEmpty())
            *changes << QObject::tr("%1: the %2 (%3)").arg(name, viewName(mine.views[i]), what.join(QStringLiteral(", ")));
    }
    for (size_t j = 0; j < fresh.views.size(); ++j) {
        if (find(mk, fk[j]) >= 0)
            continue;
        if (find(bk, fk[j]) >= 0) {
            if (changes)
                *changes << QObject::tr("%1: the %2 you took off stays off").arg(name, viewName(fresh.views[j]));
            continue;  // you took it off the sheet
        }
        out.views.push_back(fresh.views[j]);
    }
    return out;
}

} // namespace

QString layoutSheetKey(const LayoutSheet &sheet) { return sheetSignature(sheet); }

void stampLayoutBase(LayoutSettings &s)
{
    std::map<QString, int> seen;
    for (LayoutSheet &sh : s.sheets) {
        const QString sig = sheetSignature(sh);
        sh.autoKey = QStringLiteral("%1#%2").arg(sig).arg(++seen[sig]);
    }
    s.autoBase.sheets = s.sheets;
    const LayoutRect a = layoutDrawingArea(s);
    s.autoBase.x = a.x, s.autoBase.y = a.y, s.autoBase.w = a.w, s.autoBase.h = a.h;
}

LayoutSettings mergeLayout(const LayoutSettings &current, const LayoutSettings &freshIn, LayoutMergeReport *report)
{
    LayoutSettings fresh = freshIn;
    stampLayoutBase(fresh);

    // Everything in one drawing area: the fresh paper with your template.
    LayoutSettings out;
    out.paper = fresh.paper;
    out.landscape = fresh.landscape;
    out.tmpl = current.sheets.empty() ? fresh.tmpl : current.tmpl;
    out.name = current.name;
    const LayoutRect target = layoutDrawingArea(out);
    std::vector<LayoutSheet> freshSheets = fresh.sheets;
    refit(freshSheets, layoutDrawingArea(fresh), target);
    std::vector<LayoutSheet> mine = current.sheets;
    refit(mine, layoutDrawingArea(current), target);
    std::vector<LayoutSheet> base = current.autoBase.sheets;
    if (!base.empty()) {
        refit(base, {current.autoBase.x, current.autoBase.y, current.autoBase.w, current.autoBase.h}, target);
    } else {
        // Laid out before the base was kept: take the fresh sheets as the base, and
        // find each of yours among them by number and drawings.
        base = freshSheets;
        std::set<QString> used;
        for (LayoutSheet &sh : mine) {
            if (!sh.autoKey.isEmpty())
                continue;
            const QString sig = sheetSignature(sh);
            const LayoutSheet *match = nullptr;
            for (const LayoutSheet &f : freshSheets)
                if (!used.count(f.autoKey) && f.number == sh.number && sheetSignature(f) == sig)
                    match = &f;
            if (!match)
                for (const LayoutSheet &f : freshSheets)
                    if (!match && !used.count(f.autoKey) && sheetSignature(f) == sig)
                        match = &f;
            if (match) {
                sh.autoKey = match->autoKey;
                used.insert(match->autoKey);
            }
        }
    }

    std::map<QString, const LayoutSheet *> byBase, byFresh, byMine;
    for (const LayoutSheet &sh : base)
        byBase[sh.autoKey] = &sh;
    for (const LayoutSheet &sh : freshSheets)
        byFresh[sh.autoKey] = &sh;
    for (const LayoutSheet &sh : mine)
        if (!sh.autoKey.isEmpty())
            byMine[sh.autoKey] = &sh;

    LayoutMergeReport r;
    // Your sheets in your order, merged; then the new ones, each after the sheet it follows in the fresh set.
    std::vector<LayoutSheet> sheets;
    for (const LayoutSheet &sh : mine) {
        const auto b = byBase.find(sh.autoKey);
        if (sh.autoKey.isEmpty() || b == byBase.end()) {
            LayoutSheet own = sh;
            own.autoKey.clear();
            sheets.push_back(own);
            r.ownSheets << sheetName(sh);
            continue;
        }
        const auto f = byFresh.find(sh.autoKey);
        if (f == byFresh.end()) {
            r.removed << sheetName(sh);
            continue;
        }
        QStringList changes;
        LayoutSheet merged = mergeSheet(*b->second, sh, *f->second, &changes, nullptr);
        merged.autoKey = sh.autoKey;
        if (changes.isEmpty()) {
            r.updated << sheetName(merged);
        } else {
            r.kept << sheetName(merged);
            r.changes << changes;
        }
        sheets.push_back(std::move(merged));
    }
    for (size_t i = 0; i < freshSheets.size(); ++i) {
        const LayoutSheet &f = freshSheets[i];
        if (byMine.count(f.autoKey))
            continue;
        if (byBase.count(f.autoKey)) {
            r.stayDeleted << sheetName(f);
            continue;
        }
        // After the sheet before it in the fresh set, wherever that is now.
        size_t at = 0;
        for (size_t j = i; j-- > 0;) {
            const QString prev = freshSheets[j].autoKey;
            const auto it = std::find_if(sheets.begin(), sheets.end(), [&](const LayoutSheet &s) { return s.autoKey == prev; });
            if (it != sheets.end()) {
                at = size_t(it - sheets.begin()) + 1;
                break;
            }
        }
        sheets.insert(sheets.begin() + std::ptrdiff_t(at), f);
        r.added << sheetName(f);
    }
    out.sheets = std::move(sheets);
    out.autoBase.sheets = freshSheets;
    out.autoBase.x = target.x, out.autoBase.y = target.y, out.autoBase.w = target.w, out.autoBase.h = target.h;
    if (report)
        *report = r;
    return out;
}

} // namespace hewn
