// Double-click to edit right on the plan: a note's words, a dimension's label,
// a wall's length, a door's or window's size and a cabinet's width open a box
// where they are drawn. Return applies, Escape or clicking away leaves it.
#include "planview.h"

#include "document.h"
#include "editing.h"
#include "openingsizes.h"
#include "planscene.h"
#include "theme.h"
#include "units.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>

using namespace hewn;

namespace {
class InlineKeys : public QObject {
public:
    explicit InlineKeys(QObject *parent) : QObject(parent) {}
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            watched->setObjectName(QStringLiteral("cancelled"));
            return true;
        }
        return QObject::eventFilter(watched, event);
    }
};
} // namespace

void PlanView::inlineEditor(Vec2 where, const QString &text, const QString &tip, int width,
                            const std::function<void(const QString &)> &apply)
{
    delete m_inlineEdit;
    auto *edit = new QLineEdit(text, viewport());
    m_inlineEdit = edit;
    edit->setObjectName(QStringLiteral("inlineEdit"));
    edit->setToolTip(tip);
    edit->setAlignment(Qt::AlignCenter);
    edit->setStyleSheet(QStringLiteral("QLineEdit { background: white; color: #1e1e1e; border: 2px solid %1; "
                                       "border-radius: 4px; padding: 1px 4px; font-weight: bold; }")
                            .arg(theme().selection.name()));
    edit->resize(width, 26);
    edit->move(mapFromScene(toScene(where)) - QPoint(width / 2, 13));
    edit->selectAll();
    edit->show();
    edit->setFocus();
    edit->installEventFilter(new InlineKeys(edit));
    emit hintChanged(tip);
    auto close = [this, edit] {
        if (edit->property("done").toBool())
            return false;
        edit->setProperty("done", true);
        if (m_inlineEdit == edit)
            m_inlineEdit = nullptr;
        edit->hide();
        edit->deleteLater();
        setFocus();
        return true;
    };
    connect(edit, &QLineEdit::returnPressed, this, [edit, close, apply] {
        const QString typed = edit->text();
        if (close())
            apply(typed);
    });
    // Focus going to another window or panel leaves it as it was. A click on the
    // plan itself closes it in mousePressEvent (the end of the double-click that
    // opened it comes back to the plan too, and must not close it).
    connect(edit, &QLineEdit::editingFinished, this, [this, edit, close] {
        if (!edit->hasFocus() && QApplication::focusWidget() != this && QApplication::focusWidget() != viewport())
            close();
    });
    connect(edit, &QObject::objectNameChanged, this, [close](const QString &name) {
        if (name == QLatin1String("cancelled"))
            close();
    });
}

bool PlanView::editInPlaceAt(QPoint viewPos)
{
    const Project &p = m_doc->project();
    const Vec2 at = toModel(mapToScene(viewPos));
    const Hit hit = hitTest(p, at, 12.0 / transform().m11());
    const units::System system = p.unitSystem;
    const Id id = hit.id;

    switch (hit.kind) {
    case HitKind::Annotation: {
        const Annotation *a = p.annotation(id);
        if (!a || a->kind == AnnotationKind::Revision || a->text.contains(QLatin1Char('\n')))
            return false;
        selectOnly(id);
        if (a->kind == AnnotationKind::Dimension) {
            const Vec2 mid = (a->start + a->end) * 0.5;
            inlineEditor(mid, a->text.isEmpty() ? units::formatLength(distance(a->start, a->end), system) : a->text,
                         tr("Type a label for this dimension, such as \"Verify in field\", or clear it to show the length. Return applies."), 160,
                         [this, id, system](const QString &typed) {
                             applyEdit(tr("Change dimension label"), [&](Project &proj) {
                                 const Annotation *cur = proj.annotation(id);
                                 if (!cur)
                                     return;
                                 Annotation d = *cur;
                                 const QString measured = units::formatLength(distance(d.start, d.end), system);
                                 d.text = typed.trimmed() == measured ? QString() : typed.trimmed();
                                 proj.replaceAnnotation(d);
                             });
                         });
            return true;
        }
        inlineEditor(a->start, a->text, a->kind == AnnotationKind::Point ? tr("Rename the point. Return applies.") : tr("Change the note. Return applies."),
                     220, [this, id](const QString &typed) {
                         if (typed.trimmed().isEmpty())
                             return;
                         applyEdit(tr("Change note"), [&](Project &proj) {
                             if (const Annotation *cur = proj.annotation(id)) {
                                 Annotation n = *cur;
                                 n.text = typed.trimmed();
                                 proj.replaceAnnotation(n);
                             }
                         });
                     });
        return true;
    }
    case HitKind::Opening: {
        const Opening *o = p.opening(id);
        const Wall *w = o ? p.wall(o->wallId) : nullptr;
        if (!o || !w || w->length() < 1)
            return false;
        selectOnly(id);
        const Vec2 centre = w->start + (w->end - w->start) * (o->offset / w->length());
        const bool code = usesSizeCode(sizeFamily(*o));
        inlineEditor(centre, sizeName(o->width, o->height, code),
                     tr("Type a size such as 3068, 3050, 16x7 or 36 x 80 and press Return. The centre stays put."), 120,
                     [this, id, system](const QString &typed) {
                         const auto size = parseOpeningSize(typed, system);
                         if (!size) {
                             emit hintChanged(tr("Type a size such as 3068 or 36 x 80."));
                             return;
                         }
                         applyEdit(tr("Change size"), [&](Project &proj) {
                             if (const Opening *cur = proj.opening(id)) {
                                 Opening next = *cur;
                                 setOpeningSize(next, size->first, size->second);
                                 proj.replaceOpening(next);
                             }
                         });
                     });
        return true;
    }
    case HitKind::Wall: {
        const Wall *w = p.wall(id);
        if (!w || w->curve)
            return false;
        selectOnly(id);
        const double length = w->length();
        inlineEditor((w->start + w->end) * 0.5, units::formatLength(length, system),
                     tr("Type the wall's length (12' 6\", +2', 10'/2) and press Return. Its start stays put."), 120,
                     [this, id, length, system](const QString &typed) {
                         const auto v = units::parseLengthChange(typed, length, system);
                         if (!v || *v < 1) {
                             emit hintChanged(tr("Type a length such as 12' 6\"."));
                             return;
                         }
                         applyEdit(tr("Change wall length"), [&](Project &proj) {
                             if (proj.wall(id))
                                 setWallLength(proj, id, *v);
                         });
                     });
        return true;
    }
    case HitKind::Fixture: {
        const Fixture *f = p.fixture(id);
        if (!f)
            return false;
        selectOnly(id);
        const double width = f->width;
        inlineEditor(f->position, units::formatLength(width, system), tr("Type a width such as 36\" and press Return."), 110,
                     [this, id, width, system](const QString &typed) {
                         const auto v = units::parseLengthChange(typed, width, system);
                         if (!v || *v < units::inches(3)) {
                             emit hintChanged(tr("Type a width such as 36\"."));
                             return;
                         }
                         applyEdit(tr("Change width"), [&](Project &proj) {
                             if (const Fixture *cur = proj.fixture(id)) {
                                 Fixture next = *cur;
                                 next.width = *v;
                                 proj.replaceFixture(next);
                             }
                         });
                     });
        return true;
    }
    default:
        return false;
    }
}
