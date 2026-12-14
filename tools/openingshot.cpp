// Builds a long showcase house with one of every door and window style, and
// saves its plan, elevations and 3D views as PNGs, for checking how the styles
// draw without placing each one by hand.
// openingshot <outdir> [plan.hewn to also save]
#include "document.h"
#include "elevation.h"
#include "mainwindow.h"
#include "planscene.h"
#include "planview.h"
#include "serialization.h"
#include "view3d.h"

#include <QApplication>
#include <QDir>
#include <QImage>
#include <QPainter>

using namespace hewn;

namespace {

double ft(double v) { return units::feet(v); }
double inch(double v) { return units::inches(v); }

Project showcase()
{
    Project p;
    const double L = ft(96), D = ft(30);
    const Vec2 c0{0, 0}, c1{L, 0}, c2{L, D}, c3{0, D};
    Wall front = p.makeWall(c0, c1), right = p.makeWall(c1, c2), back = p.makeWall(c2, c3), left = p.makeWall(c3, c0);
    for (Wall *w : {&front, &right, &back, &left})
        p.addWall(*w);
    // Inside: a partition along the house with the interior doors in it.
    Wall inside = p.makeWall({ft(2), ft(15)}, {L - ft(2), ft(15)}, WallKind::Interior);
    p.addWall(inside);
    p.addRoom(p.makeRoom({{0, 0}, {L, 0}, {L, ft(15)}, {0, ft(15)}}, QStringLiteral("Front rooms")));
    p.addRoom(p.makeRoom({{0, ft(15)}, {L, ft(15)}, {L, D}, {0, D}}, QStringLiteral("Back rooms")));
    p.roof.enabled = true;
    p.roof.style = RoofStyle::Gable;

    double at = ft(3);
    auto door = [&](const Wall &w, DoorStyle st, DoorDesign design, double widthIn = 0, bool grids = false,
                    GarageDesign g = GarageDesign::RaisedPanel, CasingStyle casing = CasingStyle::Standard) {
        Opening o = p.makeOpening(w.id, OpeningKind::Door, 0);
        setDoorStyle(o, st, p.defaults);
        o.width = widthIn > 0 ? inch(widthIn) : typicalWidth(st);
        if (st == DoorStyle::Garage)
            o.height = ft(7);
        o.doorDesign = design;
        o.garageDesign = g;
        o.grids = grids;
        o.casing = casing;
        o.offset = at + o.width / 2;
        at += o.width + ft(2.5);
        p.addOpening(o);
    };
    // The front: outside doors.
    door(front, DoorStyle::Hinged, DoorDesign::Craftsman, 36, false, GarageDesign::RaisedPanel, CasingStyle::Craftsman);
    door(front, DoorStyle::EntrySidelights, DoorDesign::SixPanel, 64, true);
    door(front, DoorStyle::Dutch, DoorDesign::HalfGlass, 36);
    door(front, DoorStyle::Double, DoorDesign::FullGlass, 60, true, GarageDesign::RaisedPanel, CasingStyle::Wide);
    door(front, DoorStyle::MultiSlide, DoorDesign::Panel, 120);
    door(front, DoorStyle::FoldingPatio, DoorDesign::Panel, 120);
    door(front, DoorStyle::Garage, DoorDesign::Panel, 108, false, GarageDesign::CarriageHouse);
    door(front, DoorStyle::Garage, DoorDesign::Panel, 108, false, GarageDesign::FullView);
    door(front, DoorStyle::Garage, DoorDesign::Panel, 96, false, GarageDesign::WindowsTop);

    // Inside: the interior doors in the partition.
    at = ft(3);
    door(inside, DoorStyle::Hinged, DoorDesign::Panel, 32);
    door(inside, DoorStyle::Hinged, DoorDesign::SixPanel, 32);
    door(inside, DoorStyle::Hinged, DoorDesign::Shaker, 32);
    door(inside, DoorStyle::Hinged, DoorDesign::Flush, 32);
    door(inside, DoorStyle::Barn, DoorDesign::BarnZ, 36);
    at += ft(3);
    door(inside, DoorStyle::DoubleBarn, DoorDesign::BarnX, 60);
    at += ft(2.5);
    door(inside, DoorStyle::Pocket, DoorDesign::Shaker, 30);
    at += ft(2.5);
    door(inside, DoorStyle::DoublePocket, DoorDesign::FullGlass, 60);
    at += ft(2.5);
    door(inside, DoorStyle::Bifold, DoorDesign::Louvered, 48);
    door(inside, DoorStyle::Double, DoorDesign::FullGlass, 60, true);

    // The back: every window style, with grid patterns, trim and shutters.
    at = ft(3);
    auto window = [&](WindowStyle st, double widthIn, double heightIn, bool grids = false, GridPattern g = GridPattern::Colonial,
                      CasingStyle casing = CasingStyle::Standard, ShutterStyle shutters = ShutterStyle::None) {
        Opening o = p.makeOpening(back.id, OpeningKind::Window, 0);
        o.windowStyle = st;
        o.width = inch(widthIn);
        const double head = o.sill + o.height;
        o.height = inch(heightIn);
        o.sill = head - o.height;
        o.grids = grids;
        o.gridPattern = g;
        o.casing = casing;
        o.shutters = shutters;
        const double extra = shutters != ShutterStyle::None ? std::clamp(o.width / 2, inch(12), inch(24)) + inch(4) : 0.0;
        at += extra;
        o.offset = back.length() - (at + o.width / 2);  // the back wall runs right to left
        at += o.width + extra + ft(2.5);
        p.addOpening(o);
    };
    window(WindowStyle::Fixed, 48, 48);
    window(WindowStyle::Sliding, 48, 36, true, GridPattern::Colonial);
    window(WindowStyle::Casement, 24, 48, true, GridPattern::Craftsman, CasingStyle::Craftsman);
    window(WindowStyle::DoubleHung, 32, 60, true, GridPattern::Colonial, CasingStyle::Standard, ShutterStyle::Louvered);
    window(WindowStyle::SingleHung, 32, 60, true, GridPattern::Prairie, CasingStyle::Wide, ShutterStyle::Panel);
    window(WindowStyle::DoubleHung, 32, 60, true, GridPattern::TopOnly, CasingStyle::Narrow, ShutterStyle::BoardAndBatten);
    window(WindowStyle::Awning, 36, 24, false);
    window(WindowStyle::Hopper, 32, 20, false);
    window(WindowStyle::ArchTop, 36, 60, true);
    window(WindowStyle::Round, 30, 30, true);
    window(WindowStyle::Fixed, 36, 48, true, GridPattern::Diamond);
    window(WindowStyle::Casement, 30, 48, false, GridPattern::Colonial, CasingStyle::None);
    return p;
}

} // namespace

int main(int argc, char **argv)
{
    View3D::setDefaultSurfaceFormat();
    QApplication app(argc, argv);
    if (argc < 2)
        return 2;
    const QDir out(QString::fromLocal8Bit(argv[1]));
    const Project project = showcase();
    const QString file = argc > 2 ? QString::fromLocal8Bit(argv[2]) : out.filePath(QStringLiteral("openings.hewn"));
    QString error;
    if (!saveProject(project, file, &error))
        return 1;

    // Elevations, front and back.
    for (Facing f : {Facing::South, Facing::North}) {
        const Elevation e = renderElevation(project, f, 0.12);
        QImage img(int(e.image.width() + 200), int(e.image.height() + 80), QImage::Format_ARGB32);
        img.fill(Qt::white);
        QPainter painter(&img);
        painter.setRenderHint(QPainter::Antialiasing);
        paintElevation(painter, QPointF(20, 20), 0.12, e, project, 9);
        painter.end();
        img.save(out.filePath(f == Facing::South ? QStringLiteral("elevation-front.png") : QStringLiteral("elevation-back.png")));
    }
    {
        // Inside, from the front rooms looking at the partition and its doors.
        ElevationCamera cam;
        cam.look = {0, 1};
        cam.at = Vec2{ft(48), ft(10)};
        const Elevation e = renderElevation(project, cam, 0.12);
        QImage img(int(e.image.width() + 200), int(e.image.height() + 80), QImage::Format_ARGB32);
        img.fill(Qt::white);
        QPainter painter(&img);
        painter.setRenderHint(QPainter::Antialiasing);
        paintElevation(painter, QPointF(20, 20), 0.12, e, project, 9);
        painter.end();
        img.save(out.filePath(QStringLiteral("elevation-inside.png")));
    }

    // The plan, in the real window.
    MainWindow w;
    w.resize(2000, 1100);
    if (!w.openFile(file))
        return 1;
    w.show();
    QApplication::processEvents();
    auto *view = w.findChild<PlanView *>();
    view->zoomToFit();
    QApplication::processEvents();
    view->viewport()->grab().toImage().save(out.filePath(QStringLiteral("plan.png")));
    w.grab().toImage().save(out.filePath(QStringLiteral("window.png")));
    // The Door and Window bars, with every style.
    view->setDoorStyle(DoorStyle::Hinged);
    QApplication::processEvents();
    w.grab(QRect(0, 0, w.width(), 120)).toImage().save(out.filePath(QStringLiteral("door-bar.png")));
    view->setWindowStyle(WindowStyle::Fixed);
    QApplication::processEvents();
    w.grab(QRect(0, 0, w.width(), 120)).toImage().save(out.filePath(QStringLiteral("window-bar.png")));
    view->setTool(Tool::Select);
    QApplication::processEvents();
    // Close-ups along the house, a third of it at a time.
    view->resetTransform();
    view->scale(0.06, 0.06);
    for (int i = 0; i < 3; ++i) {
        view->centerOn(QPointF(ft(16 + 32 * i), -ft(15)));
        QApplication::processEvents();
        view->viewport()->grab().toImage().save(out.filePath(QStringLiteral("plan-%1.png").arg(i + 1)));
    }

    // 3D, outside front and back.
    Document doc;
    doc.newProject(project);
    View3D v3(&doc);
    v3.resize(1600, 900);
    v3.show();
    for (int i = 0; i < 5; ++i)
        QApplication::processEvents();
    // Closer views along the front and back: target (metres), yaw, pitch, distance.
    struct Shot {
        const char *name;
        QVector3D target;
        float yaw, pitch, distance;
    } list[] = {{"3d-front-doors.png", {6.5f, 0, 1.6f}, -90, 6, 11},
                {"3d-front-patio-garage.png", {21.5f, 0, 1.6f}, -90, 6, 13},
                {"3d-back-windows-1.png", {21.0f, 9.1f, 1.6f}, 90, 6, 10},
                {"3d-back-windows-2.png", {11.5f, 9.1f, 1.6f}, 90, 6, 10},
                {"3d-corner.png", {14.6f, 4.5f, 1.5f}, -60, 18, 24}};
    for (const Shot &s : list) {
        v3.setOrbit(s.target, s.yaw, s.pitch, s.distance);
        for (int i = 0; i < 5; ++i)
            QApplication::processEvents();
        v3.grabFramebuffer().save(out.filePath(QLatin1String(s.name)));
    }
    return 0;
}
