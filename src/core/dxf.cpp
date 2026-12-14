#include "dxf.h"

#include "model.h"

#include <algorithm>

namespace hewn {

DxfWriter::DxfWriter(units::System system)
    : m_system(system), m_scale(system == units::System::Metric ? 1.0 : 1.0 / units::kMmPerInch)
{
    addLayer(QStringLiteral("0"), 7);
}

void DxfWriter::addLayer(const QString &name, int colour, bool dashed)
{
    if (!hasLayer(name))
        m_layers.push_back({name, colour, dashed});
}

bool DxfWriter::hasLayer(const QString &name) const
{
    return std::any_of(m_layers.begin(), m_layers.end(), [&](const Layer &l) { return l.name == name; });
}

void DxfWriter::grow(Vec2 p)
{
    m_lo = {std::min(m_lo.x, p.x), std::min(m_lo.y, p.y)};
    m_hi = {std::max(m_hi.x, p.x), std::max(m_hi.y, p.y)};
}

void DxfWriter::pair(int code, const QString &value)
{
    m_body += QByteArray::number(code).rightJustified(3, ' ') + '\n' + value.toLatin1() + '\n';
}
void DxfWriter::pair(int code, double value) { pair(code, QString::number(value, 'f', 4)); }
void DxfWriter::pair(int code, int value) { pair(code, QString::number(value)); }

void DxfWriter::line(const QString &layer, Vec2 a, Vec2 b)
{
    pair(0, QStringLiteral("LINE"));
    pair(8, layer);
    pair(10, u(a.x)), pair(20, u(a.y)), pair(30, 0.0);
    pair(11, u(b.x)), pair(21, u(b.y)), pair(31, 0.0);
    grow(a), grow(b);
    ++m_entities;
}

void DxfWriter::polyline(const QString &layer, const Polygon &points, bool closed)
{
    if (points.size() < 2)
        return;
    if (points.size() == 2) {
        line(layer, points[0], points[1]);
        return;
    }
    pair(0, QStringLiteral("POLYLINE"));
    pair(8, layer);
    pair(66, 1);
    pair(10, 0.0), pair(20, 0.0), pair(30, 0.0);
    pair(70, closed ? 1 : 0);
    for (Vec2 v : points) {
        pair(0, QStringLiteral("VERTEX"));
        pair(8, layer);
        pair(10, u(v.x)), pair(20, u(v.y)), pair(30, 0.0);
        grow(v);
    }
    pair(0, QStringLiteral("SEQEND"));
    pair(8, layer);
    ++m_entities;
}

void DxfWriter::circle(const QString &layer, Vec2 c, double r)
{
    pair(0, QStringLiteral("CIRCLE"));
    pair(8, layer);
    pair(10, u(c.x)), pair(20, u(c.y)), pair(30, 0.0);
    pair(40, u(r));
    grow(c - Vec2{r, r}), grow(c + Vec2{r, r});
    ++m_entities;
}

void DxfWriter::text(const QString &layer, Vec2 at, double height, const QString &t)
{
    const QString s = dxfText(t).trimmed();
    if (s.isEmpty())
        return;
    pair(0, QStringLiteral("TEXT"));
    pair(8, layer);
    pair(10, u(at.x)), pair(20, u(at.y)), pair(30, 0.0);
    pair(40, u(height));
    pair(1, s);
    pair(72, 1);  // centre
    pair(73, 2);  // middle
    pair(11, u(at.x)), pair(21, u(at.y)), pair(31, 0.0);
    grow(at);
    ++m_entities;
}

QByteArray DxfWriter::finish() const
{
    DxfWriter out(m_system);
    out.m_body.clear();
    const bool metric = m_system == units::System::Metric;
    const Vec2 lo = m_lo.x <= m_hi.x ? m_lo : Vec2{}, hi = m_lo.x <= m_hi.x ? m_hi : Vec2{};
    out.pair(0, QStringLiteral("SECTION"));
    out.pair(2, QStringLiteral("HEADER"));
    out.pair(9, QStringLiteral("$ACADVER"));
    out.pair(1, QStringLiteral("AC1009"));
    out.pair(9, QStringLiteral("$INSUNITS"));
    out.pair(70, metric ? 4 : 1);
    out.pair(9, QStringLiteral("$MEASUREMENT"));
    out.pair(70, metric ? 1 : 0);
    out.pair(9, QStringLiteral("$EXTMIN"));
    out.pair(10, out.u(lo.x)), out.pair(20, out.u(lo.y)), out.pair(30, 0.0);
    out.pair(9, QStringLiteral("$EXTMAX"));
    out.pair(10, out.u(hi.x)), out.pair(20, out.u(hi.y)), out.pair(30, 0.0);
    out.pair(0, QStringLiteral("ENDSEC"));

    out.pair(0, QStringLiteral("SECTION"));
    out.pair(2, QStringLiteral("TABLES"));
    out.pair(0, QStringLiteral("TABLE"));
    out.pair(2, QStringLiteral("LTYPE"));
    out.pair(70, 2);
    out.pair(0, QStringLiteral("LTYPE"));
    out.pair(2, QStringLiteral("CONTINUOUS"));
    out.pair(70, 0);
    out.pair(3, QStringLiteral("Solid line"));
    out.pair(72, 65);
    out.pair(73, 0);
    out.pair(40, 0.0);
    const double dash = metric ? 150.0 : 6.0;  // 6" dashes in the model
    out.pair(0, QStringLiteral("LTYPE"));
    out.pair(2, QStringLiteral("DASHED"));
    out.pair(70, 0);
    out.pair(3, QStringLiteral("__ __ __"));
    out.pair(72, 65);
    out.pair(73, 2);
    out.pair(40, dash * 1.5);
    out.pair(49, dash);
    out.pair(49, -dash / 2);
    out.pair(0, QStringLiteral("ENDTAB"));
    out.pair(0, QStringLiteral("TABLE"));
    out.pair(2, QStringLiteral("LAYER"));
    out.pair(70, int(m_layers.size()));
    for (const Layer &l : m_layers) {
        out.pair(0, QStringLiteral("LAYER"));
        out.pair(2, l.name);
        out.pair(70, 0);
        out.pair(62, l.colour);
        out.pair(6, l.dashed ? QStringLiteral("DASHED") : QStringLiteral("CONTINUOUS"));
    }
    out.pair(0, QStringLiteral("ENDTAB"));
    out.pair(0, QStringLiteral("ENDSEC"));

    out.pair(0, QStringLiteral("SECTION"));
    out.pair(2, QStringLiteral("ENTITIES"));
    QByteArray file = out.m_body + m_body;
    DxfWriter tail(m_system);
    tail.m_body.clear();
    tail.pair(0, QStringLiteral("ENDSEC"));
    tail.pair(0, QStringLiteral("EOF"));
    return file + tail.m_body;
}

const std::vector<DxfLayerSpec> &planDxfLayers()
{
    static const std::vector<DxfLayerSpec> layers = {
        {"A-WALL", 7, false},      {"A-DOOR", 3, false},      {"A-GLAZ", 4, false},      {"A-AREA-IDEN", 2, false},
        {"A-FLOR-PATT", 8, false}, {"A-FLOR-STRS", 6, false}, {"A-FLOR-CASE", 30, false}, {"P-FIXT", 5, false},
        {"E-DEVC", 1, false},      {"I-FURN", 8, false},      {"A-ROOF-OTLN", 6, true},  {"A-DECK", 32, false},
        {"A-ANNO-DIMS", 2, false}, {"A-ANNO-NOTE", 2, false}, {"A-ANNO-SYMB", 7, false}, {"A-ANNO-REFR", 8, true},
        {"A-ANNO-TTLB", 7, false}, {"A-WALL-EXST", 8, false}, {"A-WALL-DEMO", 1, true},
        {"A-AREA-BNDY", 2, true},  // room dividers, dashed
    };
    return layers;
}

QString dxfFixtureLayer(FixtureKind k)
{
    using K = FixtureKind;
    if (isFurniture(k))
        return QStringLiteral("I-FURN");
    if (isElectrical(k))
        return QStringLiteral("E-DEVC");
    k = plumbingRole(k);
    if (k == K::Toilet || k == K::Vanity || k == K::DoubleVanity || k == K::Bathtub || k == K::Shower || k == K::WaterHeater ||
        k == K::Washer || k == K::SinkBase)
        return QStringLiteral("P-FIXT");
    return QStringLiteral("A-FLOR-CASE");
}

QString dxfText(const QString &text)
{
    QString out;
    for (QChar c : text) {
        if (c == QChar(0x00B0))
            out += QStringLiteral("%%d");
        else if (c == QChar(0x00D7))
            out += QLatin1Char('x');
        else if (c == QChar(0x2019) || c == QChar(0x2018))
            out += QLatin1Char('\'');
        else if (c == QChar(0x201C) || c == QChar(0x201D) || c == QChar(0x2033))
            out += QLatin1Char('"');
        else if (c == QChar(0x2026))
            out += QStringLiteral("...");
        else if (c == QChar(0x2013) || c == QChar(0x2014))
            out += QLatin1Char('-');
        else if (c.unicode() == '\n' || c.unicode() == '\r')
            out += QLatin1Char(' ');
        else if (c.unicode() < 32 || c.unicode() > 126)
            out += QLatin1Char('?');
        else
            out += c;
    }
    return out;
}

} // namespace hewn
