#include "plansetlayout.h"

#include "details.h"
#include "framing.h"
#include "interior.h"
#include "interiorview.h"
#include "layout.h"
#include "layoutpaint.h"
#include "materials.h"
#include "materialsdialog.h"
#include "pdfexport.h"
#include "planset.h"
#include "schedule.h"
#include "wallframingview.h"
#include "wallsections.h"

#include <QSizeF>
#include <algorithm>
#include <functional>

using namespace hewn;

QString layoutPaperKey(PaperSize paper)
{
    switch (paper) {
    case PaperSize::Tabloid: return QStringLiteral("ansiB");
    case PaperSize::ArchC: return QStringLiteral("archC");
    case PaperSize::ArchD: return QStringLiteral("archD");
    case PaperSize::Letter: return QStringLiteral("letter");
    case PaperSize::A3: return QStringLiteral("a3");
    case PaperSize::A1: return QStringLiteral("a1");
    }
    return QStringLiteral("ansiB");
}

namespace {

// The layout scale with the same label as plan set scale `index` (-1 stays -1).
int layoutScaleFor(int index, units::System system)
{
    const auto from = drawingScales(system);
    if (index < 0 || index >= int(from.size()))
        return -1;
    const auto to = layoutScales(system);
    for (size_t i = 0; i < to.size(); ++i)
        if (to[i].label == from[size_t(index)].label)
            return int(i);
    return -1;
}

// One scale for every drawing in a group of cells, the largest up to
// `largest` where each fits its cell, as the plan set picks for a sheet of them.
int commonScale(units::System system, double largest, QSizeF cell, int count, const std::function<QSizeF(int, double)> &size)
{
    const auto scales = layoutScales(system);
    for (size_t s = 0; s < scales.size(); ++s) {
        if (scales[s].ptPerMm > largest * 1.0001)
            continue;
        bool fits = true;
        for (int i = 0; i < count && fits; ++i) {
            const QSizeF sz = size(i, scales[s].ptPerMm);
            fits = sz.width() <= cell.width() - 16 && sz.height() <= cell.height() - 8;
        }
        if (fits)
            return int(s);
    }
    return int(scales.size()) - 1;
}

} // namespace

LayoutSettings planSetLayout(const Project &project, const QString &jobTitle, bool withPicture)
{
    LayoutSettings s;
    s.paper = layoutPaperKey(project.planSet.paper);
    s.landscape = true;
    s.tmpl.name = QObject::tr("Plan set");
    s.tmpl.style = TitleBlockStyle::PlanSet;
    s.tmpl.border = BorderStyle::None;
    s.tmpl.margin = 0.5;
    s.tmpl.titleBlockSize = kTitleBlockHeight / 72.0;
    const LayoutRect a = layoutDrawingArea(s);
    const units::System system = project.unitSystem;
    constexpr double pt = 1.0 / 72.0;  // an inch in points

    auto view = [](LayoutViewKind kind, double x, double y, double w, double h, const QString &arg = {}, Id level = 0) {
        LayoutView v;
        v.kind = kind, v.arg = arg, v.level = level;
        v.x = x, v.y = y, v.w = w, v.h = h;
        v.showTitle = false;
        return v;
    };
    auto add = [&](const QString &number, const QString &title, std::vector<LayoutView> views) {
        s.sheets.push_back({number, title, std::move(views)});
    };
    // "A-5" and the page: "A-5", "A-6", ... for sheets that run to several.
    auto pageNumber = [](const QString &number, int page) {
        const QString first = number.section(QStringLiteral(" to "), 0, 0);
        const int dash = first.lastIndexOf(QLatin1Char('-'));
        return first.left(dash + 1) + QString::number(first.mid(dash + 1).toInt() + page);
    };
    // HTML sheets: as many pages as the text needs at the drawing area's size.
    auto htmlSheets = [&](const NumberedSheet &n, LayoutViewKind kind, const QString &html) {
        const int pages = htmlPageCount(html, QSizeF(a.w, a.h) * 72.0);
        for (int i = 0; i < pages; ++i) {
            LayoutView v = view(kind, a.x, a.y, a.w, a.h);
            v.page = i;
            add(n.number, pages > 1 ? QObject::tr("%1 (%2 of %3)").arg(n.name).arg(i + 1).arg(pages) : n.name, {v});
        }
    };

    for (const NumberedSheet &n : numberedSheets(project)) {
        switch (n.sheet.kind) {
        case SheetKind::Cover: {
            // The job across the top; sheet index and project data down the left, the house and the notes on the right.
            const double areaPt = (a.h + s.tmpl.titleBlockSize) * 72.0 - 2;
            const double titlePt = std::clamp(areaPt / 22, 18.0, 40.0);
            const double headH = (titlePt * 1.6 + titlePt * 0.45 * 2.2) * pt;
            const double top = a.y + headH, rest = a.y + a.h - top;
            const double left = a.w * 0.36;
            const double indexH = std::min(rest * 0.6, (numberedSheets(project).size() + 3) * 0.2 + 0.4);
            const double rx = a.x + left + 8 * pt, rw = a.w - left - 8 * pt;
            add(n.number, QObject::tr("Cover sheet"),
                {view(LayoutViewKind::JobTitle, a.x, a.y, a.w, headH),
                 view(LayoutViewKind::SheetList, a.x, top, left - 20 * pt, indexH),
                 view(LayoutViewKind::ProjectData, a.x, top + indexH, left - 20 * pt, rest - indexH),
                 view(LayoutViewKind::Picture3D, rx, top, rw, rest * 0.58),
                 view(LayoutViewKind::Notes, rx, top + rest * 0.58 + 12 * pt, rw, rest * 0.42 - 12 * pt)});
            break;
        }
        case SheetKind::Site:
        case SheetKind::Floor:
        case SheetKind::Foundation:
        case SheetKind::Framing:
        case SheetKind::Plumbing:
        case SheetKind::Hvac: {
            const LayoutViewKind kind = n.sheet.kind == SheetKind::Site         ? LayoutViewKind::Site
                                        : n.sheet.kind == SheetKind::Foundation ? LayoutViewKind::Foundation
                                        : n.sheet.kind == SheetKind::Framing    ? LayoutViewKind::Framing
                                        : n.sheet.kind == SheetKind::Plumbing   ? LayoutViewKind::Plumbing
                                        : n.sheet.kind == SheetKind::Hvac       ? LayoutViewKind::Hvac
                                                                                : LayoutViewKind::Plan;
            // The drawing over a titled bubble with its scale, as drafted sheets have.
            LayoutView v = view(kind, a.x, a.y, a.w, a.h - 0.55, {}, n.sheet.level);
            v.scale = layoutScaleFor(n.sheet.scale, system);
            v.showTitle = true;
            add(n.number, n.name, {v});
            break;
        }
        case SheetKind::Elevations: {
            // Front, right, back and left, two by two, with the finishes under them.
            const double notesH = 18 * pt, cw = a.w / 2, ch = (a.h - notesH) / 2;
            const char *order[] = {"S", "E", "N", "W"};
            std::vector<LayoutView> views;
            for (int i = 0; i < 4; ++i) {
                LayoutView v = view(LayoutViewKind::Elevation, a.x + (i % 2) * cw + 0.1, a.y + (i / 2) * ch + 0.05, cw - 0.2, ch - 0.45,
                                    QString::fromLatin1(order[i]));
                v.showTitle = true;
                views.push_back(v);
            }
            views.push_back(view(LayoutViewKind::Notes, a.x, a.y + a.h - notesH, a.w, notesH, QStringLiteral("finishes")));
            add(n.number, n.name, std::move(views));
            break;
        }
        case SheetKind::Sections: {
            // The building section with the first wall section beside it, then the
            // other wall assemblies three to a sheet, as the plan set has them.
            const std::vector<WallSectionType> types = wallSectionTypes(project);
            const double lw = a.w * 0.58;
            LayoutView building = view(LayoutViewKind::Section, a.x, a.y, lw, a.h - 0.55);
            building.showTitle = true;
            std::vector<LayoutView> first{building};
            for (int i = 0; i < kWallSectionsOnFirstSheet && i < std::max(1, int(types.size())); ++i) {
                LayoutView wall = view(LayoutViewKind::WallSection, a.x + lw + 12 * pt, a.y, a.w - lw - 12 * pt, a.h - 0.55,
                                       i < int(types.size()) ? types[size_t(i)].key : QString());
                wall.showTitle = true;
                first.push_back(wall);
            }
            add(pageNumber(n.number, 0), n.name, std::move(first));
            int page = 1;
            for (int i = kWallSectionsOnFirstSheet; i < int(types.size()); i += kWallSectionsPerSheet, ++page) {
                std::vector<LayoutView> views;
                const double cw = a.w / kWallSectionsPerSheet;
                for (int j = 0; j < kWallSectionsPerSheet && i + j < int(types.size()); ++j) {
                    LayoutView wall = view(LayoutViewKind::WallSection, a.x + j * cw + 0.1, a.y, cw - 0.2, a.h - 0.55, types[size_t(i + j)].key);
                    wall.showTitle = true;
                    views.push_back(wall);
                }
                add(pageNumber(n.number, page), n.name, std::move(views));
            }
            break;
        }
        case SheetKind::Interiors: {
            const auto els = interiorElevations(project);
            const double cw = a.w / 3, ch = a.h / 2;
            for (size_t first = 0, page = 0; first < els.size(); first += kInteriorPerSheet, ++page) {
                const int count = int(std::min(els.size() - first, size_t(kInteriorPerSheet)));
                const int scale = commonScale(system, layoutInteriorLargestScale(system), QSizeF(cw, ch) * 72.0, count,
                                              [&](int i, double k) { return interiorElevationSize(els[first + size_t(i)], k); });
                std::vector<LayoutView> views;
                for (int i = 0; i < count; ++i) {
                    LayoutView v = view(LayoutViewKind::Interior, a.x + (i % 3) * cw, a.y + (i / 3) * ch, cw, ch,
                                        QString::number(first + size_t(i)));
                    v.scale = scale;
                    views.push_back(v);
                }
                add(pageNumber(n.number, int(page)), n.name, std::move(views));
            }
            break;
        }
        case SheetKind::WallFraming: {
            const auto walls = wallFramingElevations(project);
            const double cw = a.w / 2, ch = a.h / 3;
            for (size_t first = 0, page = 0; first < walls.size(); first += kWallFramingPerSheet, ++page) {
                const int count = int(std::min(walls.size() - first, size_t(kWallFramingPerSheet)));
                const int scale = commonScale(system, layoutInteriorLargestScale(system), QSizeF(cw, ch) * 72.0, count,
                                              [&](int i, double k) { return wallFramingSize(walls[first + size_t(i)], k, system); });
                std::vector<LayoutView> views;
                for (int i = 0; i < count; ++i) {
                    LayoutView v = view(LayoutViewKind::WallFraming, a.x + (i % 2) * cw, a.y + (i / 2) * ch, cw, ch,
                                        QString::number(first + size_t(i)));
                    v.scale = scale;
                    views.push_back(v);
                }
                add(pageNumber(n.number, int(page)), n.name, std::move(views));
            }
            break;
        }
        case SheetKind::Details: {
            // Four to a sheet, with the note to check them against the local code under them.
            const QStringList ids = detailsOnSheets(project);
            const double noteH = 30 * pt, cw = a.w / 2, ch = (a.h - noteH) / 2;
            for (int first = 0, page = 0; first < ids.size(); first += kDetailsPerSheet, ++page) {
                std::vector<LayoutView> views;
                for (int i = 0; i < kDetailsPerSheet && first + i < ids.size(); ++i) {
                    LayoutView v = view(LayoutViewKind::Detail, a.x + (i % 2) * cw + 0.15, a.y + (i / 2) * ch + 0.1, cw - 0.3, ch - 0.55,
                                        ids[first + i]);
                    v.showTitle = true;
                    views.push_back(v);
                }
                views.push_back(view(LayoutViewKind::Notes, a.x, a.y + a.h - noteH + 4 * pt, a.w, noteH - 4 * pt, QStringLiteral("details")));
                add(pageNumber(n.number, page), n.name, std::move(views));
            }
            break;
        }
        case SheetKind::Schedules: htmlSheets(n, LayoutViewKind::Schedules, schedulesHtml(project, jobTitle)); break;
        case SheetKind::Materials: htmlSheets(n, LayoutViewKind::Materials, MaterialsDialog::html(materialsList(project), jobTitle)); break;
        case SheetKind::PlumbingRiser: {
            // Drain, waste and vent on the left, water supply on the right.
            const double gap = 18 * pt, w = (a.w - gap) / 2;
            add(n.number, n.name,
                {view(LayoutViewKind::PlumbingRiser, a.x, a.y, w, a.h, QStringLiteral("dwv")),
                 view(LayoutViewKind::PlumbingRiser, a.x + w + gap, a.y, w, a.h, QStringLiteral("water"))});
            break;
        }
        case SheetKind::Picture3D:
            if (withPicture)
                add(n.number, n.name, {view(LayoutViewKind::Picture3D, a.x, a.y, a.w, a.h, QStringLiteral("all"))});
            break;
        }
    }
    return s;
}
