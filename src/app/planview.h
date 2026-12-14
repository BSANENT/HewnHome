#pragma once
#include "curvedwalls.h"
#include "drafting.h"
#include "model.h"
#include "editing.h"
#include "selection.h"
#include "snapping.h"

#include <QGraphicsView>
#include <QPainterPath>
#include <functional>
#include <optional>

class Document;
class PlanScene;
class QGraphicsItem;
class QGraphicsItemGroup;
class QGraphicsPathItem;
class QGraphicsEllipseItem;
class QLabel;
class QLineEdit;
class QFrame;

enum class Tool { Select, Wall, InsideWall, Room, CustomRoom, Door, Window, Stairs, Fixture, Note, Dimension, Deck, Preset, TraceScale, TraceMove, RoofPlane, OutdoorShape, Point, MovePoints, ElevationCamera,
                  SplitRoom, ConnectRooms,  // see planviewdrafting.cpp
                  BumpOut,                  // see planviewassist.cpp
                  Beam,                     // see planviewbeams.cpp
                  MatchProperties,          // click what to copy from, then what to copy onto
                  SplitWall,                // click a wall to split it in two there (planviewsplit.cpp)
                  Measure };                // tape measure: two clicks, nothing added (planviewfeedback.cpp)

// The 2D plan canvas: grid, zoom and pan, and the drawing tools.
class PlanView : public QGraphicsView {
    Q_OBJECT
public:
    // Foundation plan: place posts (1) or girders (2) with clicks; 0 stops.
    void startFoundationTool(int kind);
    int foundationTool() const { return m_foundationTool; }
    // Site plan: place trees, shrubs and landscape lights (LandscapeKind + 1) with clicks; 0 stops. See planviewsite.cpp.
    void startSiteTool(int kind);
    int siteTool() const { return m_siteTool; }
    PlanView(Document *doc, PlanScene *scene, QWidget *parent = nullptr);

    Tool tool() const { return m_tool; }
    void setTool(Tool tool);
    // Switches to placing cabinets or fixtures of this kind.
    void setFixtureKind(hewn::FixtureKind kind);
    // Drop a ready-made room (see presets.h) with each click.
    void setRoomPreset(int index);
    void setFurnishPresets(bool on) { m_furnish = on; }
    hewn::FixtureKind fixtureKind() const { return m_fixtureKind; }
    // Size for the next items placed (0: the catalog's usual size).
    void setFixtureSize(double width, double height) { m_fixtureWidth = width; m_fixtureHeight = height; }
    double fixtureWidth() const { return m_fixtureWidth; }
    double fixtureHeight() const { return m_fixtureHeight; }
    // Hand-drawn roof planes: click the corners, the first side is the eave it slopes up from.
    double roofPlanePitch() const { return m_roofPlanePitch; }
    // The Outdoor tool: decks and porches, patios, walks and driveways, by two corners or any shape.
    hewn::OutdoorKind outdoorKind() const { return m_outdoorKind; }
    bool outdoorAnyShape() const { return m_outdoorAnyShape; }
    void setOutdoor(hewn::OutdoorKind kind, bool anyShape);
    // The Closet tool: the Room tool drawing a closet (walls, door and shelving, see builtins.h).
    void startClosetTool();
    bool closetTool() const { return m_closet; }
    void setRoofPlanePitch(double pitch);

    // Wall types for the one Wall tool, like a CAD wall-type picker.
    struct WallType {
        QString name;
        hewn::WallKind kind;
        double thickness;  // 0: the project's default for the kind
        double height;     // 0: full height
        bool divider = false;  // a room divider: an invisible wall that only splits rooms
    };
    static const std::vector<WallType> &wallTypes();
    int wallType() const { return m_wallType; }
    void setWallType(int index);
    // How the Wall tool draws (planviewcurves.cpp): straight, a curve by its two
    // ends and a point on it, or a curve by its centre, start and turn.
    enum class WallShape { Straight, Arc, ArcFromCentre };
    WallShape wallShape() const { return m_wallShape; }
    void setWallShape(WallShape shape);
    // Bump-out tool: a box bump (0) or a curved bay (a bow) with this many flat sections (-1: smooth).
    int bumpCurve() const { return m_bumpCurve; }
    void setBumpCurve(int sections);

    // Styles for the Door and Window tools.
    hewn::DoorStyle doorStyle() const { return m_doorStyle; }
    hewn::WindowStyle windowStyle() const { return m_windowStyle; }
    void setDoorStyle(hewn::DoorStyle s);
    void setWindowStyle(hewn::WindowStyle s);

    bool buildWallsForRooms() const { return m_buildWalls; }
    void setBuildWallsForRooms(bool on) { m_buildWalls = on; }

    // Toilets, tubs and sinks placed against a 2x4 wall make it 2x6.
    void setAutoPlumbingWalls(bool on) { m_autoPlumbingWalls = on; }
    bool snappingEnabled() const { return m_snapOn; }
    void setSnappingEnabled(bool on) { m_snapOn = on; }
    // What snaps (grid, ends, midpoints, faces, openings, angles) and the ortho lock.
    const hewn::SnapSettings &snapOptions() const { return m_snapOptions; }
    void setSnapOptions(const hewn::SnapSettings &options);
    bool orthoOn() const { return m_snapOptions.ortho; }

    void zoomToFit();
    void zoomBy(double factor);
    void deleteSelection();
    // Puts a note on the plan at `at` (the Note tool asks for the words first).
    void addNote(const hewn::Vec2 &at, const QString &text, std::optional<hewn::Vec2> tip = std::nullopt);
    // Double-click on a room: its name, type and label; makes the room if walls enclose the spot.
    bool editRoomAt(hewn::Vec2 at);
    // Note tool: click what the note points to first, for an arrow to it.
    void setNoteLeader(bool on);
    void setStairShape(hewn::StairShape shape) { m_stairShape = shape; }
    // Move (or copy) the selection from a base point to a destination point.
    void startPointToPoint(bool copy);
    bool noteLeader() const { return m_noteLeader; }

    // Whole-selection edits (Edit menu).
    void copySelection();
    void paste();
    void duplicateSelection();
    void mirrorSelection(bool leftRight);
    void rotateSelection(bool clockwise);
    // Slides the selected doors, windows and wall cabinets to the middle of their stretch of wall.
    void centreSelectionBetweenWalls();
    void alignSelection(hewn::AlignEdge edge);
    void distributeSelection(bool acrossX);
    void spaceSelection(bool acrossX);
    void offsetSelectedWall();
    // Two parallel walls selected: moves the thinner so a face is flush with the other's.
    void lineUpWallFaces();
    // Next click on the plan is what the bubble points at, the one after that where the bubble goes.
    void startDetailCallout(const QString &detailId);
    // "north", "southeast" and so on, for a direction on the plan.
    static QString compassWord(hewn::Vec2 d);
    // Splits typed wall input into its length and angle: "12' 6\" < 45".
    static std::pair<QString, std::optional<double>> splitTypedAngle(const QString &text);
    void nudgeSelection(hewn::Vec2 delta);
    // Adds everything on this floor like what is selected (similar.h).
    void selectSimilar();

    // One undoable change to the project, without moving the view.
    void applyEdit(const QString &undoText, const std::function<void(hewn::Project &)> &change);

    // Drafting helpers (planviewdrafting.cpp).
    // Split and join walls (planviewsplit.cpp). Splits the wall under `at` there; false if none.
    bool splitWallHere(hewn::Vec2 at);
    // Joins the two selected walls (or the one selected and the wall in line with it)
    // into one. Returns what happened, for the status bar.
    QString joinSelectedWalls();
    // Fixes T and L joins, overlaps and small gaps between walls on this floor.
    void cleanupWallJoinsOnFloor();
    // Puts N doors or windows evenly along the selected wall (asks how many).
    void spaceOpeningsOnSelectedWall();
    // Centres the view on `at` and selects `ids` (the plan checker's "show me").
    void focusOn(hewn::Vec2 at, const std::vector<hewn::Id> &ids);
    // The tool last used before going back to Select, for Space/Enter to repeat.
    Tool lastTool() const { return m_lastTool; }

signals:
    // Space or Enter tapped with the Select tool and nothing in hand: repeat the last command.
    void repeatRequested();
    void hintChanged(const QString &text);
    void toolChanged(Tool tool);
    void cursorInfo(const QString &text);
    // The elevation camera was placed: standing at `at`, looking along `look`.
    void elevationRequested(hewn::Vec2 at, hewn::Vec2 look);
    // Right-click on the plan with the Select tool: `at` in the model, and whether something is selected now.
    void contextMenuRequested(QPoint globalPos, hewn::Vec2 at, bool selection);

protected:
    bool event(QEvent *event) override;
    void drawBackground(QPainter *painter, const QRectF &rect) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;

private:
    QPoint m_lastPressPos;
    // Guides from any corner (planviewguides.cpp): set by snap(), drawn by showCornerGuide().
    mutable std::optional<hewn::CornerGuide> m_cornerGuide;
    QGraphicsPathItem *m_guideLines = nullptr;
    bool usesCornerGuides() const;
    void applyCornerGuide(hewn::SnapResult &r, QPointF viewPos, const hewn::Vec2 *anchor) const;
    void showCornerGuide();
    // Split wall tool (planviewsplit.cpp).
    hewn::Id m_splitWall = 0;
    double m_splitAlong = 0;
    bool m_splitFromEnd = false;  // a typed distance counts from the wall's end (else its start)
    std::vector<QGraphicsItem *> m_splitItems;
    void updateWallSplitPreview(hewn::Vec2 p);
    void clearWallSplitPreview();
    void commitWallSplit();
    QString splitWallHint() const;
    // The typing box (D13): while drawing lines it shows Length and Angle; Tab
    // switches which one the keys go to. m_typed stays "length < angle".
    bool m_angleField = false;
    bool typesLengthAndAngle() const;
    QString typedLengthPart() const;
    QString typedAnglePart() const;
    void setTypedParts(const QString &length, const QString &angle);
    bool switchTypingField();
    void showLengthAngleBox();
    void placeEntryBox();
    const hewn::Vec2 *angleAnchor() const;
    bool keepsStraight() const;  // the keep-straight snap applies to the current tool
    hewn::SnapResult snap(QPointF viewPos, const hewn::Vec2 *anchor = nullptr) const;
    hewn::SnapResult snapUnlocked(QPointF viewPos, const hewn::Vec2 *anchor) const;  // snap() before the ortho lock
    void updatePreview(const hewn::Vec2 &p);
    void clearPreview();
    void cancelTool();
    void finishRoom();
    void finishCustomRoom();
    // Sizes along the walls that run into the selected wall; click one to type a new size.
    void updateSpanDims();
    void scheduleSpanDims();
    bool m_spanQueued = false;
    bool editSpanAt(QPoint viewPos);
    std::optional<double> nearestWallCentre(const hewn::Wall &wall, double offset) const;
    bool isWallCentre(const hewn::Wall &wall, double offset) const;
    QPainterPath centreMark(const hewn::Wall &wall, double offset) const;
    bool isDrawingTool() const;
    bool isWallTool() const { return m_tool == Tool::Wall || m_tool == Tool::InsideWall; }
    bool isRectTool() const { return m_tool == Tool::Room || m_tool == Tool::Deck; }
    bool isPolygonTool() const { return m_tool == Tool::CustomRoom || m_tool == Tool::RoofPlane || m_tool == Tool::OutdoorShape; }
    hewn::WallKind wallKind() const;
    // The Wall tool is drawing room dividers (invisible walls).
    bool drawingDivider() const { return m_tool == Tool::Wall && wallTypes().at(size_t(m_wallType)).divider; }
    bool drawsLines() const;  // tools that lock to angles and take typed lengths
    // The opening the Door or Window tool would place at p, and its wall (null when no wall is near).
    std::optional<hewn::Opening> openingAt(const hewn::Vec2 &p, QString *problem = nullptr);
    void showOpeningPreview(const hewn::Vec2 &p);
    void placeOpening(const hewn::Vec2 &p);
    hewn::Fixture fixtureAt(const hewn::Vec2 &cursor) const;  // where the fixture tool would put it
    void showFixturePreview(const hewn::Vec2 &cursor);
    void showPresetPreview(const hewn::Vec2 &corner);
    void commitPoint(hewn::Vec2 p);
    double dimensionOffset(const hewn::Vec2 &cursor) const;

    // Typed lengths: while drawing, the user can type a length (walls) or a
    // size like 12x14 (rooms) and press Return instead of clicking.
    bool acceptsTyping() const;
    bool isTypingKey(const QKeyEvent *event) const;
    std::optional<hewn::Vec2> typedPoint() const;
    hewn::Vec2 effectivePoint() const;
    void setTyped(const QString &text);
    void updateEntryLabel();

    // Select tool: drag corners, push walls, slide doors and windows.
    bool beginDrag(QMouseEvent *event);
    void updateDrag(QMouseEvent *event);
    void endDrag();
    void selectOnly(hewn::Id id);
    void selectIds(const std::vector<hewn::Id> &ids);
    bool shiftClickSelect(QMouseEvent *event);
    void updateHoverCursor(QPointF viewPos);
    QString hintForTool() const;
    // Drafting helpers (planviewdrafting.cpp).
    void showReadouts(const hewn::Polygon &outline, const std::vector<hewn::Id> &ignore);
    void clearReadouts();
    void showDragReadouts();
    bool beginRoomEdgeDrag(QMouseEvent *event);
    bool roomEdgeUnder(hewn::Vec2 p, hewn::Id *room, int *edge) const;
    void updateSplitPreview(hewn::Vec2 p);
    void commitSplit(std::optional<double> typed);
    void connectRoomsClick(hewn::Vec2 p);
    void updateClosingGhost();
    QString draftingHint() const;
    std::optional<double> guidedOffset(const hewn::Wall &wall, const hewn::Opening &o, double offset, QPainterPath *guide) const;
    std::vector<QGraphicsItem *> m_readoutItems;
    QGraphicsPathItem *m_closingGhost = nullptr;
    hewn::Id m_splitRoom = 0;
    int m_splitEdge = -1;
    double m_splitDistance = 0;
    hewn::Id m_connectFirst = 0;
    Tool m_lastTool = Tool::Wall;
    // Bump-outs and plumbing walls (planviewassist.cpp).
    QString bumpHint() const;
    // Beam tool (planviewbeams.cpp): click its two ends; dropped or flush.
    QString beamHint() const;
    QPainterPath beamPreview(hewn::Vec2 a, hewn::Vec2 b);
    bool commitBeamPoint(hewn::Vec2 point);  // true when the tool is done with the click
    bool m_beamFlush = false;
public:
    void setBeamFlush(bool flush);
    bool beamFlush() const { return m_beamFlush; }
private:
    const hewn::Wall *wallUnder(hewn::Vec2 p) const;
    void bumpClick(hewn::Vec2 p);
    void updateBumpPreview(hewn::Vec2 p);
    void commitBump();
    void cancelBump();
    QString bumpEntryText(bool *ok) const;
    void placeFixtureChecked(const hewn::Fixture &f);
    // Curved walls (planviewcurves.cpp).
    QString arcHint() const;
    bool commitArcPoint(hewn::Vec2 p);           // true when it took the click
    bool drawArcPreview(hewn::Vec2 p);           // true when it drew the preview
    std::optional<hewn::Arc> pendingArc(hewn::Vec2 p) const;
    hewn::Wall newWallLike() const;              // a wall of the picked type, for curves
    WallShape m_wallShape = WallShape::Straight;
    std::optional<hewn::Vec2> m_arcSecond;       // the curve's end (by 3 points) or start (from its centre)
    double m_arcSweep = 0, m_arcLastAngle = 0;   // from its centre: the turn so far, followed as the mouse goes round
    int m_bumpCurve = 0;
    hewn::Id m_bumpWall = 0;
    hewn::Id m_matchSource = 0;  // Match properties: what is being copied
    void matchClick(QMouseEvent *event);
    double m_bumpCentre = 0, m_bumpWidth = 2438.4, m_bumpDepth = 0;  // 8' wide by default
    bool m_autoPlumbingWalls = true;

    Document *m_doc;
    struct SpanDim {
        hewn::WallSpan span;
        double value = 0;
        hewn::Vec2 label;
        QString what;
        hewn::Id opening = 0;  // a door or window's distance to a wall face: moves the opening
        bool before = false;   // the face before the opening along its wall (else after)
    };
    // Typing a new size into a temporary dimension, right on the plan.
    QLineEdit *m_spanEdit = nullptr;
    void applySpanValue(const SpanDim &dim, hewn::Id wallId, double value);
    void addSpanDim(hewn::Vec2 a, hewn::Vec2 b, hewn::Vec2 side, double value, const QString &what, const SpanDim &base);
    // Double-click to edit on the plan (planviewinline.cpp): a box where the thing is drawn.
    QLineEdit *m_inlineEdit = nullptr;
    void inlineEditor(hewn::Vec2 where, const QString &text, const QString &tip, int width,
                      const std::function<void(const QString &)> &apply);
public:
    // Opens a box on the plan for what is under viewPos (note, dimension, wall length,
    // door or window size, cabinet width). False if there is nothing to type there.
    bool editInPlaceAt(QPoint viewPos);
private:
    // Quick tools beside a selected door, window or other object (planviewquick.cpp).
    QFrame *m_quick = nullptr;
    void updateQuickTools();
    void placeQuickTools();
    std::vector<SpanDim> m_spanDims;
    std::vector<QGraphicsItem *> m_spanItems;
    hewn::Id m_spanWall = 0;
    PlanScene *m_scene;
    Tool m_tool = Tool::Select;
    hewn::FixtureKind m_fixtureKind = hewn::FixtureKind::BaseCabinet;
    double m_fixtureWidth = 0, m_fixtureHeight = 0;
    bool m_buildWalls = true;
    int m_wallType = 0;
    hewn::DoorStyle m_doorStyle = hewn::DoorStyle::Hinged;
    hewn::WindowStyle m_windowStyle = hewn::WindowStyle::Sliding;
    int m_preset = 0;
    double m_roofPlanePitch = 4;
    hewn::OutdoorKind m_outdoorKind = hewn::OutdoorKind::Deck;
    bool m_outdoorAnyShape = false;
    bool m_closet = false;
    bool m_presetTurned = false;
    int m_fixtureTurns = 0;
    hewn::StairShape m_stairShape = hewn::StairShape::Straight;  // quarter turns clockwise for the next fixture (R)
    bool m_furnish = true;
    bool m_snapOn = true;
    hewn::SnapSettings m_snapOptions;  // the user's choices; gridSpacing and tolerance are filled in per use
    bool gridSnapOn() const { return m_snapOn && m_snapOptions.grid; }
    hewn::SnapSettings baseSnap() const;  // the user's choices at this zoom and grid, no ortho
    bool m_shown = false;

    // In-progress drawing state.
    std::optional<hewn::Vec2> m_dimEnd;  // a dimension's second point, while its offset is chosen
    hewn::Id m_dimStartRef = 0, m_dimEndRef = 0;
    QString m_pendingDetail;
    bool m_noteLeaderWas = false;  // the Note tool places a detail bubble for this detail
    bool m_noteLeader = false;
    std::vector<hewn::Id> m_moveIds;  // point-to-point move: what moves
    bool m_moveCopy = false;  // reference points the dimension's ends sit on
    std::optional<hewn::Vec2> m_anchor;  // wall start, room first corner, or last custom-room corner
    std::optional<hewn::Vec2> m_chainStart;  // where a run of walls began
    std::vector<hewn::Id> m_chainWalls;      // the walls drawn in this run
    hewn::Polygon m_points;              // custom-room corners placed so far
    QGraphicsPathItem *m_preview = nullptr;
    QGraphicsPathItem *m_guide = nullptr;  // polar tracking line while drawing walls
    QGraphicsItemGroup *m_previewDim = nullptr;
    QGraphicsEllipseItem *m_snapMarker = nullptr;
    // What the point snapped to, in words beside the marker ("End", "Midpoint", "Wall face").
    class QGraphicsSimpleTextItem *m_snapLabel = nullptr;
    void showSnapLabel(hewn::SnapKind kind);
    bool snapOptionsShowLabels() const { return m_snapLabels; }
    bool m_snapLabels = true;
public:
    static QString snapLabelText(hewn::SnapKind kind);
    // The words beside the snap marker can be turned off (Settings).
    void setSnapLabels(bool on) { m_snapLabels = on; }
    bool snapLabels() const { return m_snapLabels; }
    // The snap marker's words, as showing now (empty when hidden): for tests.
    QString snapLabelShowing() const;
    // A click that did nothing: why, in a note by the cursor (planviewfeedback.cpp).
    void explainClick(const QString &why);
    QString clickExplanation() const;  // the note showing now, or empty
    // Problems on the plan: a badge where each of the plan checker's problems is,
    // on the floor showing. Click one to pick what it is about.
    void setIssueMarkers(const std::vector<hewn::PlanIssue> &issues);
    void setShowIssues(bool on);
    bool showIssues() const { return m_showIssues; }
    void setShowSuggestions(bool on) { m_showSuggestions = on; }
    const std::vector<hewn::PlanIssue> &issueMarkers() const { return m_issues; }
signals:
    void issueClicked(const hewn::PlanIssue &issue);
private:
    bool issueMarkerClick(QPoint viewPos);
    // Tape measure.
    std::optional<hewn::Vec2> m_measureStart, m_measureEnd;
    QGraphicsPathItem *m_measureLine = nullptr;
    class QGraphicsSimpleTextItem *m_measureText = nullptr;
    void measureClick(hewn::Vec2 p);
    void showMeasure(hewn::Vec2 a, hewn::Vec2 b);
    void clearMeasure();
public:
    QString measureReadout() const;  // the tape measure's words showing now (for tests)
private:
    std::vector<QGraphicsItem *> m_issueMarkers;
    std::vector<hewn::PlanIssue> m_issues;
    bool m_showIssues = true;
    bool m_showSuggestions = false;
    QLabel *m_explain = nullptr;
    class QTimer *m_explainTimer = nullptr;
    hewn::Vec2 m_cursor;                 // last snapped mouse position
    QString m_typed;                     // what the user has typed so far
    QLabel *m_entry = nullptr;           // floating box showing m_typed

    struct Drag {
        hewn::Hit hit;
        hewn::Vec2 pressModel;
        QPoint pressPos;
        hewn::Project before;
        bool active = false;
        int roomEdge = -1;  // dragging a side of room hit.id (no wall on it needed)
        std::vector<hewn::Id> walls;  // the selected walls that move together (hit.id among them)
        int wallEnd = -1;   // dragging the end handle of wall hit.id: 0 its start, 1 its end
    };
    // End handles of a selected straight wall: which end (0 start, 1 end) is under p, or -1.
    int wallEndHandleAt(hewn::Id wall, hewn::Vec2 p) const;
    void wallEndDrag(const Drag &d, hewn::Project &proj, hewn::Vec2 raw);
    std::optional<Drag> m_drag;
    int m_foundationTool = 0;
    std::optional<hewn::Vec2> m_beamStart;
    QGraphicsLineItem *m_beamPreview = nullptr;
    bool foundationPress(QMouseEvent *event);
    void stopFoundationTool();
    int m_siteTool = 0;
    bool sitePress(QMouseEvent *event);
    bool siteDrag(const Drag &d, hewn::Project &proj, hewn::Vec2 raw);
    void beamDrag(const Drag &d, hewn::Project &proj, hewn::Vec2 raw);  // planviewbeams.cpp

    hewn::Selection m_clipboard;
    std::optional<hewn::Opening> m_openingClip;      // a door or window copied on its own
    std::optional<hewn::Opening> m_openingTemplate;  // the Door or Window tool places copies of this
    int m_pasteCount = 0;

    // Panning with the middle button or space + drag.
    bool m_panning = false;
    bool m_spaceDown = false;
    bool m_spacePanned = false;  // a tap of Space goes back to Select; a hold pans
    QPoint m_panLast;
};
