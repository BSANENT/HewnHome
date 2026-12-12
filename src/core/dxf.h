#pragma once
// A small writer for AutoCAD DXF files (release 12, ASCII), the format every
// CAD program reads. AutoCAD saves it on as DWG. Model millimetres go in;
// imperial drawings are written in inches, metric ones in millimetres.
#include "geometry.h"
#include "units.h"

#include <QByteArray>
#include <QString>
#include <vector>

namespace hewn {

class DxfWriter {
public:
    explicit DxfWriter(units::System system);

    // ACI colour (1 red, 2 yellow, 3 green, 4 cyan, 5 blue, 6 magenta, 7 black/white, 8 grey).
    void addLayer(const QString &name, int colour, bool dashed = false);
    bool hasLayer(const QString &name) const;

    void line(const QString &layer, Vec2 a, Vec2 b);
    void polyline(const QString &layer, const Polygon &points, bool closed);
    void circle(const QString &layer, Vec2 centre, double radius);
    // Text centred on `at`, `height` in model millimetres.
    void text(const QString &layer, Vec2 at, double height, const QString &text);

    int entityCount() const { return m_entities; }
    QByteArray finish() const;  // the whole file

private:
    struct Layer {
        QString name;
        int colour;
        bool dashed;
    };
    double u(double mm) const { return mm * m_scale; }
    void grow(Vec2 p);
    void pair(int code, const QString &value);
    void pair(int code, double value);
    void pair(int code, int value);

    units::System m_system;
    double m_scale;
    std::vector<Layer> m_layers;
    QByteArray m_body;
    int m_entities = 0;
    Vec2 m_lo{1e18, 1e18}, m_hi{-1e18, -1e18};
};

// Layer names and colours for the plan, following the US National CAD Standard.
struct DxfLayerSpec {
    const char *name;
    int colour;
    bool dashed;
};
const std::vector<DxfLayerSpec> &planDxfLayers();

// The layer a cabinet, fixture, device or piece of furniture goes on.
enum class FixtureKind;
QString dxfFixtureLayer(FixtureKind kind);

// DXF text is plain ASCII: degrees become %%d, anything else non-ASCII becomes '?'.
QString dxfText(const QString &text);

} // namespace hewn
