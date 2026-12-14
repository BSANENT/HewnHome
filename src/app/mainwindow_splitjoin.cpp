// Split wall and Join walls: the Split wall tool on the Wall bar and in the
// Draw menu, Join walls in the Edit menu, and both on the right-click menu.
#include "mainwindow.h"

#include "document.h"
#include "planscene.h"
#include "planview.h"
#include "splitjoin.h"
#include "theme.h"

#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
#include <QStatusBar>

using namespace hewn;

namespace {

QMenu *menuNamed(QMenuBar *bar, const QString &title)
{
    for (QAction *a : bar->actions())
        if (a->menu() && a->text() == title)
            return a->menu();
    return nullptr;
}

// Drawn like the other tool icons (icons.cpp): a 24-unit square, 1.6 strokes.
QIcon splitJoinIcon(bool join)
{
    auto render = [join](const QColor &c, qreal dpr) {
        QPixmap pm(int(24 * dpr), int(24 * dpr));
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        QColor fill = c;
        fill.setAlphaF(0.22);
        p.setPen(QPen(c, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (join) {
            // Two pieces of wall pushed into one, with arrows meeting.
            QPainterPath w;
            w.addRect(QRectF(2, 13, 20, 5));
            p.fillPath(w, fill);
            p.drawPath(w);
            p.drawLine(QPointF(4, 7), QPointF(10, 7));
            p.drawLine(QPointF(8, 5), QPointF(10, 7));
            p.drawLine(QPointF(8, 9), QPointF(10, 7));
            p.drawLine(QPointF(20, 7), QPointF(14, 7));
            p.drawLine(QPointF(16, 5), QPointF(14, 7));
            p.drawLine(QPointF(16, 9), QPointF(14, 7));
        } else {
            // A wall cut in two, the cut marked across it.
            QPainterPath a, b;
            a.addRect(QRectF(2, 10, 8.5, 5));
            b.addRect(QRectF(13.5, 10, 8.5, 5));
            p.fillPath(a, fill);
            p.fillPath(b, fill);
            p.drawPath(a);
            p.drawPath(b);
            QPen cut(c, 1.6, Qt::DotLine, Qt::RoundCap);
            p.setPen(cut);
            p.drawLine(QPointF(12, 4), QPointF(12, 21));
        }
        return pm;
    };
    QIcon icon;
    for (qreal dpr : {1.0, 2.0}) {
        icon.addPixmap(render(theme().text, dpr), QIcon::Normal, QIcon::Off);
        icon.addPixmap(render(theme().accentText, dpr), QIcon::Normal, QIcon::On);
        icon.addPixmap(render(theme().mutedText, dpr), QIcon::Disabled, QIcon::Off);
    }
    return icon;
}

} // namespace

void MainWindow::createSplitJoinTools()
{
    QMenu *draw = menuNamed(menuBar(), tr("&Draw"));
    QMenu *edit = menuNamed(menuBar(), tr("&Edit"));

    auto *split = new QAction(splitJoinIcon(false), tr("Split wall"), this);
    split->setCheckable(true);
    split->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_X));
    split->setShortcutContext(Qt::WindowShortcut);
    split->setToolTip(tr("Click a wall to split it in two there, or type the distance from the nearer end; "
                         "each piece can then take its own type, height or roof (Shift+X)"));
    connect(split, &QAction::triggered, this, [this] { m_view->setTool(Tool::SplitWall); });
    addAction(split);
    connect(m_view, &PlanView::toolChanged, this, [split](Tool t) { split->setChecked(t == Tool::SplitWall); });

    auto *join = new QAction(splitJoinIcon(true), tr("Join walls"), this);
    join->setShortcut(QKeySequence(Qt::SHIFT | Qt::CTRL | Qt::Key_J));
    join->setShortcutContext(Qt::WindowShortcut);
    join->setToolTip(tr("Make two walls that run on in a line into one wall; select both, or one and it finds the other"));
    connect(join, &QAction::triggered, this, [this] { statusBar()->showMessage(m_view->joinSelectedWalls(), 6000); });
    addAction(join);

    if (draw) {
        draw->addSeparator();
        draw->addAction(split);
    }
    if (edit) {
        edit->addSeparator();
        edit->addAction(split);
        edit->addAction(join);
    }
    // In the Modify drop-down (made before these), ahead of Move point to point.
    for (QAction *a : findChildren<QAction *>())
        if (a->menu() && QString(a->text()).remove(QLatin1Char('&')) == tr("Modify")) {
            QMenu *menu = a->menu();
            QAction *before = nullptr;
            for (QAction *m : menu->actions())
                if (QString(m->text()).remove(QLatin1Char('&')) == tr("Move point to point"))
                    before = m;
            menu->insertActions(before, {split, join});
            menu->insertSeparator(before);
            break;
        }
    // On the Wall tool's bar, beside Bump-out.
    m_options[Tool::Wall].push_back(nullptr);
    m_options[Tool::Wall].push_back(split);
    m_options[Tool::Wall].push_back(join);
    m_options[Tool::BumpOut] = m_options[Tool::Wall];
    m_options[Tool::SplitWall] = m_options[Tool::Wall];
}

void MainWindow::addSplitJoinMenuItems(QMenu &menu, Vec2 at)
{
    const Project &p = m_doc->project();
    std::vector<Id> walls;
    for (Id id : m_scene->selectedIds())
        if (p.wall(id))
            walls.push_back(id);
    if (walls.size() == 1) {
        const Wall *w = p.wall(walls.front());
        const Vec2 near = closestPointOnSegment(at, w->start, w->end);
        if (!w->curve && distance(near, at) <= w->thickness / 2 + units::inches(12))
            menu.addAction(splitJoinIcon(false), tr("Split wall here"), this, [this, at] {
                if (!m_view->splitWallHere(at))
                    statusBar()->showMessage(tr("Too close to the end of the wall to split there"), 4000);
            });
    }
    const bool joinable = (walls.size() == 1 && joinPartner(p, walls.front())) ||
                          (walls.size() == 2 && whyNotJoin(p, walls[0], walls[1]).isEmpty());
    if (joinable)
        menu.addAction(splitJoinIcon(true), tr("Join walls"), this, [this] { statusBar()->showMessage(m_view->joinSelectedWalls(), 6000); });
}
