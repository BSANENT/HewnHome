#pragma once
// Draws the model as a plan. The scene is rebuilt from the model whenever the
// document changes; tools draw their previews on top with temporary items.
#include "model.h"
#include "details.h"
#include <map>
#include <optional>

#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QPixmap>
#include <QPainterPath>
#include <QPointF>
#include <vector>

// Model is y-up in millimetres; the scene is y-down in millimetres.
inline QPointF toScene(hewn::Vec2 p) { return {p.x, -p.y}; }
inline hewn::Vec2 toModel(QPointF p) { return {p.x(), -p.y()}; }

enum ItemData { kIdRole = 0, kKindRole = 1, kCadLayerRole = 2, kAutoDimRole = 3 };  // auto dim: "wall:<id>" or "ext:<i>"  // CAD layer: see dxfexport

// Text that stays the same size on screen however far you zoom.
class LabelItem : public QGraphicsItem {
public:
    LabelItem(const QStringList &lines, QGraphicsItem *parent = nullptr);
    QRectF boundingRect() const override;
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget) override;
    void setLines(const QStringList &lines);
    void setBold(bool bold) { m_bold = bold; update(); }
    void setDimension(bool on) { m_dimension = on; }  // takes a sheet's dimension colour
    // Tidy dimensions: the length the label measures (model mm). On screen, a label
    // that no longer fits along its line when zoomed out is left off; prints keep it.
    void setSpan(double mm) { m_span = mm; }
    static inline bool tidy = true;
    // Whether the label shows on a view at this zoom (pixels per mm).
    bool fitsAtScale(double scale) const;
    const QStringList &lines() const { return m_lines; }

private:
    QStringList m_lines;
    bool m_bold = false;
    bool m_dimension = false;
    double m_span = 0;
};

// What the plan shows: the floor plan you draw on, or a drawing worked out from it.
enum class PlanMode { Floor, Foundation, Framing, Plumbing, Hvac, Site, Ceiling };

class PlanScene : public QGraphicsScene {
    Q_OBJECT
public:
    explicit PlanScene(QObject *parent = nullptr);

    void rebuild(const hewn::Project &project);
    PlanMode mode() const { return m_mode; }
    void setMode(PlanMode mode) { m_mode = mode; }
    // Text as outlines in model units (left-aligned at `topLeft`, scene coordinates), so it prints like the drawing.
    static QPainterPath modelText(const QStringList &lines, QPointF topLeft, double lineHeight, bool bold = false);
    std::vector<hewn::Id> selectedIds() const;

    // A dimension line between a and b (model coords), offset to one side.
    static QGraphicsItemGroup *makeDimension(hewn::Vec2 a, hewn::Vec2 b, double offset, const QString &text);

    // The plan symbol for a door or window, in scene coordinates.
    static QPainterPath openingSymbol(const hewn::Wall &wall, const hewn::Opening &opening);

    // Plan symbol for a stair: outline, tread lines and the walking arrow.
    // Plan symbol for a cabinet or fixture, in scene coordinates (outline included).
    static QPainterPath fixtureSymbol(const hewn::Fixture &fixture);
    // Short text such as REF or DW, upright, centred on the fixture (empty if none).
    static QPainterPath fixtureText(const hewn::Fixture &fixture);
    static QPainterPath noteText(const hewn::Annotation &note);
    std::optional<std::map<QString, hewn::DetailRef>> m_detailRefs;  // bubble numbers, worked out once per rebuild
    static QPainterPath stairSymbol(const hewn::Project &project, const hewn::Stair &stair, bool arrow = true);

    // Used by PDF export: hide selection highlights while printing.
    void setPrintMode(bool on);
    // Electrical plans: dashed switch legs from each switch to what it turns on.
    void setShowWiring(bool on) { m_showWiring = on; }
    bool showWiring() const { return m_showWiring; }
    // Plan helpers drawn over the floor plan (see planscene_overlays.cpp).
    enum Overlay { BearingWalls = 1, HeaderTags = 2, Clearances = 4, SpanChecks = 8 };
    void setOverlays(int overlays) { m_overlays = overlays; }
    int overlays() const { return m_overlays; }

private:
    void addFoundation(const hewn::Project &p);
    void addSite(const hewn::Project &p);
    void addFraming(const hewn::Project &p);
    void addMep(const hewn::Project &p, bool plumbing);
    void addCeilingPlan(const hewn::Project &p);  // planscene_ceiling.cpp
    void addWalls(const hewn::Project &p);
    void addDividers(const hewn::Project &p);  // room dividers: dashed lines
    // Beams over this floor and their posts: dashed overhead on the floor plan, solid on the framing plan.
    void addFloorBeams(const hewn::Project &p, bool framing);
    void addOpenings(const hewn::Project &p);
    void addFloorBelow(const hewn::Project &p);
    void addTrace(const hewn::Project &p);
    void addSectionMark(const hewn::Project &p);
    void addWallSectionMarks(const hewn::Project &p);
    void addStairs(const hewn::Project &p);
    void addRoof(const hewn::Project &p);
    void addFixtures(const hewn::Project &p);
    void addAnnotations(const hewn::Project &p);
    void addDecks(const hewn::Project &p);
    void addFloorPattern(const hewn::Room &room);
    void addRooms(const hewn::Project &p);
    void addDimensions(const hewn::Project &p);
    void addCurveDimensions(const hewn::Project &p, bool outsideStrings);  // radius and length along each curved wall
    void track(QGraphicsItem *item, hewn::Id id = 0);
    // The traced sketch decodes once and is reused across rebuilds.
    QByteArray m_traceBytes;
    QPixmap m_tracePixmap;
    QGraphicsItem *m_traceItem = nullptr;
    QString m_cadLayer;  // stamped on items as they are tracked, for DXF export

    std::vector<QGraphicsItem *> m_modelItems;
    PlanMode m_mode = PlanMode::Floor;
    bool m_showWiring = false;
    void addWiring(const hewn::Project &p);
    void addPlanOverlays(const hewn::Project &p);
    int m_overlays = 0;
};
