// Quick tools: a small bar of one-click actions that pops up in the plan right
// beside a selected door, window or other object (flip swing, flip hinge,
// centre, rotate and so on), instead of a toolbar along the bottom.
#include "planview.h"
#include "document.h"
#include "planscene.h"
#include "theme.h"

#include "openingsizes.h"

#include <QComboBox>
#include <QFrame>
#include <QKeyEvent>
#include <QLineEdit>
#include <QGraphicsItem>
#include <QHBoxLayout>
#include <QToolButton>

using namespace hewn;

namespace {
// Keeps Return and Escape typed into the quick tools' size box from reaching the plan, where they would start a tool.
class KeySink : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject *, QEvent *e) override
    {
        if (e->type() == QEvent::KeyPress) {
            const int k = static_cast<QKeyEvent *>(e)->key();
            return k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Escape;
        }
        return false;
    }
};
} // namespace

void PlanView::updateQuickTools()
{
    delete m_quick;
    m_quick = nullptr;
    if (m_tool != Tool::Select || m_scene->mode() != PlanMode::Floor)
        return;
    const auto ids = m_scene->selectedIds();
    if (ids.size() != 1)
        return;
    const Project &proj = m_doc->project();
    const Id id = ids.front();
    if (proj.wall(id) || proj.room(id))
        return;  // walls have their sizes to type into; rooms their own handles

    struct Action {
        QString text, tip, name;
        std::function<void()> run;
    };
    std::vector<Action> actions;
    auto editOpening = [this, id](const QString &undo, const std::function<void(Opening &)> &change) {
        applyEdit(undo, [&](Project &p) {
            if (const Opening *o = p.opening(id)) {
                Opening next = *o;
                change(next);
                p.replaceOpening(next);
            }
        });
        selectIds({id});
    };
    if (const Opening *o = proj.opening(id)) {
        const bool door = o->kind == OpeningKind::Door;
        if (door && (isSwingDoor(o->doorStyle) || o->doorStyle == DoorStyle::Bifold || isBarnDoor(o->doorStyle)))
            actions.push_back({tr("Flip in/out"), tr("Swing the door into the other side of the wall"), QStringLiteral("quickSwing"),
                               [editOpening] { editOpening(tr("Flip door swing"), [](Opening &x) { x.swingFlipped = !x.swingFlipped; }); }});
        if (door && (o->doorStyle == DoorStyle::Hinged || o->doorStyle == DoorStyle::Dutch || o->doorStyle == DoorStyle::EntrySidelights))
            actions.push_back({tr("Flip hinge"), tr("Put the hinges on the other jamb"), QStringLiteral("quickHinge"),
                               [editOpening] { editOpening(tr("Flip door hinge"), [](Opening &x) { x.hingeAtEnd = !x.hingeAtEnd; }); }});
        if (!door)
            actions.push_back({o->grids ? tr("No grids") : tr("Grids"), tr("Grilles dividing the glass, on or off"), QStringLiteral("quickGrids"),
                               [editOpening] { editOpening(tr("Change window grids"), [](Opening &x) { x.grids = !x.grids; }); }});
        actions.push_back({tr("Centre"), tr("Slide it to the middle of its stretch of wall"), QStringLiteral("quickCentre"),
                           [this] { centreSelectionBetweenWalls(); }});
    } else {
        actions.push_back({tr("Rotate"), tr("Turn it a quarter turn clockwise"), QStringLiteral("quickRotate"),
                           [this] { rotateSelection(true); }});
        actions.push_back({tr("Mirror"), tr("Flip it left to right"), QStringLiteral("quickMirror"),
                           [this] { mirrorSelection(true); }});
        if (const Fixture *f = proj.fixture(id); f && wallBehind(proj, *f))
            actions.push_back({tr("Centre"), tr("Slide it to the middle of its stretch of wall"), QStringLiteral("quickCentre"),
                               [this] { centreSelectionBetweenWalls(); }});
        actions.push_back({tr("Duplicate"), tr("Place a copy beside it"), QStringLiteral("quickDuplicate"),
                           [this] { duplicateSelection(); }});
    }
    actions.push_back({tr("Delete"), tr("Remove it from the plan"), QStringLiteral("quickDelete"), [this] { deleteSelection(); }});

    m_quick = new QFrame(viewport());
    m_quick->setObjectName(QStringLiteral("quickTools"));
    m_quick->setStyleSheet(QStringLiteral("QFrame#quickTools { background: %1; border: 1px solid %2; border-radius: 6px; }"
                                          "QToolButton { color: %3; border: none; padding: 3px 7px; border-radius: 4px; }"
                                          "QToolButton:hover { background: %2; color: %1; }")
                               .arg(theme().paper.name(), theme().selection.name(), theme().ink.name()));
    m_quick->installEventFilter(new KeySink(m_quick));
    auto *row = new QHBoxLayout(m_quick);
    row->setContentsMargins(3, 3, 3, 3);
    row->setSpacing(2);
    if (const Opening *o = proj.opening(id)) {
        // Standard sizes for this kind of door or window, or a typed one (3050, 3068, 16x7, 36 x 80).
        auto *size = new QComboBox(m_quick);
        size->setObjectName(QStringLiteral("quickSize"));
        size->setToolTip(tr("Pick a standard size or type one (3050, 3068, 16x7, 36 x 80) and press Return"));
        size->setEditable(true);
        size->setInsertPolicy(QComboBox::NoInsert);
        size->setMinimumContentsLength(12);
        size->setFocusPolicy(Qt::ClickFocus);
        const auto sizes = standardSizes(sizeFamily(*o));
        int at = -1;
        for (size_t k = 0; k < sizes.size(); ++k) {
            size->addItem(sizes[k].label);
            if (std::abs(sizes[k].width - o->width) < 1 && std::abs(sizes[k].height - o->height) < 1)
                at = int(k);
        }
        size->setCurrentIndex(at);
        if (at < 0)
            size->setEditText(sizeName(o->width, o->height, usesSizeCode(sizeFamily(*o))));
        const bool door = o->kind == OpeningKind::Door;
        auto apply = [this, editOpening, door](double w, double h) {
            QMetaObject::invokeMethod(this, [editOpening, door, w, h] {
                editOpening(door ? tr("Change door size") : tr("Change window size"), [w, h](Opening &x) { setOpeningSize(x, w, h); });
            }, Qt::QueuedConnection);
        };
        connect(size, &QComboBox::activated, this, [sizes, apply](int k) {
            if (k >= 0 && k < int(sizes.size()))
                apply(sizes[size_t(k)].width, sizes[size_t(k)].height);
        });
        const units::System system = m_doc->project().unitSystem;
        connect(size->lineEdit(), &QLineEdit::returnPressed, this, [size, apply, system] {
            if (const auto s = parseOpeningSize(size->currentText(), system))
                apply(s->first, s->second);
        });
        row->addWidget(size);
    }
    for (const Action &a : actions) {
        auto *b = new QToolButton(m_quick);
        b->setObjectName(a.name);
        b->setText(a.text);
        b->setToolTip(a.tip);
        b->setFocusPolicy(Qt::NoFocus);
        const auto run = a.run;
        // Later, so the bar can be rebuilt (and this button deleted) by the change it makes.
        connect(b, &QToolButton::clicked, this, [this, run] { QMetaObject::invokeMethod(this, run, Qt::QueuedConnection); });
        row->addWidget(b);
    }
    m_quick->adjustSize();
    placeQuickTools();
}

void PlanView::placeQuickTools()
{
    if (!m_quick)
        return;
    if (m_drag && m_drag->active) {  // only while something is being dragged, not on the press that selects
        m_quick->hide();
        return;
    }
    QRectF box;
    for (QGraphicsItem *item : m_scene->selectedItems())
        box = box.isNull() ? item->sceneBoundingRect() : box.united(item->sceneBoundingRect());
    if (box.isNull()) {
        m_quick->hide();
        return;
    }
    // Centred above what is selected, else below, left or right: wherever it
    // stays in view and clear of the temporary dimensions' size tags.
    const QRect r = mapFromScene(box).boundingRect();
    const QSize s = m_quick->size();
    std::vector<QRect> tags;
    for (const SpanDim &d : m_spanDims)
        tags.push_back(QRect(mapFromScene(toScene(d.label)) - QPoint(50, 14), QSize(100, 28)));
    const int gap = 14;
    const QPoint tries[] = {{r.center().x() - s.width() / 2, r.top() - s.height() - gap},
                            {r.center().x() - s.width() / 2, r.bottom() + gap},
                            {r.left() - s.width() - gap, r.center().y() - s.height() / 2},
                            {r.right() + gap, r.center().y() - s.height() / 2},
                            {r.center().x() - s.width() / 2, r.top() - s.height() - gap - 36},
                            {r.center().x() - s.width() / 2, r.bottom() + gap + 36}};
    auto clampIn = [&](QPoint p) {
        return QPoint(std::clamp(p.x(), 4, std::max(4, viewport()->width() - s.width() - 4)),
                      std::clamp(p.y(), 4, std::max(4, viewport()->height() - s.height() - 4)));
    };
    QPoint best = clampIn(tries[0]);
    for (const QPoint &t : tries) {
        const QPoint c = clampIn(t);
        const QRect at(c, s);
        if (c == t && std::none_of(tags.begin(), tags.end(), [&](const QRect &g) { return g.intersects(at); })) {
            best = c;
            break;
        }
    }
    const int x = best.x(), y = best.y();
    if (m_quick->pos() != QPoint(x, y))
        m_quick->move(x, y);
    if (!m_quick->isVisible())
        m_quick->show();
}
