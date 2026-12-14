#include "sheetstyle.h"

#include "model.h"

#include <QFontDatabase>
#include <QGuiApplication>

namespace {
SheetStyle g_style;
}

const SheetStyle &sheetStyle() { return g_style; }

SheetStyle sheetStyleFor(const hewn::LayoutTemplate &t)
{
    SheetStyle s;
    s.on = true;
    s.weights = t.drafterWeights;
    s.poche = t.wallPoche;
    s.mark = t.dimensionMark;
    s.textAbove = t.dimensionTextAbove;
    s.fixedText = t.fixedTextHeights;
    s.callouts = t.materialCallouts;
    s.font = draftingFontFamily(t.bodyFont);
    return s;
}

QString draftingFontFamily(const QString &preferred)
{
    if (!preferred.isEmpty())
        return preferred;
    static const QString chosen = [] {
        const QStringList families = QFontDatabase::families();
        for (const char *name : {"Helvetica Neue", "Helvetica", "Arial", "Liberation Sans", "Nimbus Sans", "DejaVu Sans"})
            if (families.contains(QLatin1String(name)))
                return QString::fromLatin1(name);
        return QGuiApplication::font().family();
    }();
    return chosen;
}

QFont SheetStyle::draftingFont(double points, bool bold) const
{
    QFont f = QGuiApplication::font();
    if (!font.isEmpty())
        f.setFamily(font);
    f.setPointSizeF(points);
    f.setBold(bold);
    return f;
}

SheetStyleScope::SheetStyleScope(const SheetStyle &style) : m_was(g_style) { g_style = style; }
SheetStyleScope::~SheetStyleScope() { g_style = m_was; }
void SheetStyleScope::setPtPerMm(double ptPerMm) { g_style.ptPerMm = ptPerMm; }
