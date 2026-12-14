#include "propertiespanel.h"
#include "openingsizes.h"

#include "builtins.h"
#include "beams.h"
#include "curvedwalls.h"
#include "deckframingview.h"
#include "landscape.h"
#include "planassist.h"
#include "electrical.h"
#include "schedule.h"

#include "cabinets.h"
#include "refpoints.h"
#include "ceiling.h"
#include "porch.h"
#include "framing.h"
#include "finishes.h"
#include "foundation.h"

#include "decks.h"
#include "finishesdialog.h"

#include "commands.h"
#include "document.h"
#include "editing.h"
#include "planscene.h"
#include "fixtures.h"
#include "stairs.h"
#include "spans.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QUndoStack>
#include <QVBoxLayout>

using namespace hewn;

PropertiesPanel::PropertiesPanel(Document *doc, PlanScene *scene, QWidget *parent)
    : QWidget(parent), m_doc(doc), m_scene(scene)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(8, 8, 8, 8);
    outer->addStretch();
    connect(scene, &QGraphicsScene::selectionChanged, this, &PropertiesPanel::scheduleRefresh);
    connect(doc, &Document::changed, this, &PropertiesPanel::scheduleRefresh);
    refresh();
}

void PropertiesPanel::scheduleRefresh()
{
    // Rebuilding the form from inside a field's own signal would delete the
    // field while it is still in use, so always rebuild on the next turn of the event loop.
    if (m_refreshQueued)
        return;
    m_refreshQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_refreshQueued = false;
        refresh();
    });
}

void PropertiesPanel::refresh()
{
    if (m_form)
        m_form->deleteLater();
    m_form = new QWidget(this);
    m_layout = new QFormLayout(m_form);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    static_cast<QVBoxLayout *>(layout())->insertWidget(0, m_form);

    const auto ids = m_scene->selectedIds();
    const Project &p = m_doc->project();
    if (ids.empty()) {
        showMessage(tr("Select a wall, room, door, window, stair, cabinet, deck, note or dimension to see and change its details."));
        return;
    }
    if (ids.size() > 1) {
        showMany(ids);
        return;
    }
    if (const Wall *w = p.wall(ids.front()))
        showWall(*w);
    else if (const Room *r = p.room(ids.front()))
        showRoom(*r);
    else if (const Opening *o = p.opening(ids.front()))
        showOpening(*o);
    else if (const Stair *s = p.stair(ids.front()))
        showStair(*s);
    else if (const Fixture *f = p.fixture(ids.front()))
        showFixture(*f);
    else if (const Annotation *a = p.annotation(ids.front()))
        showAnnotation(*a);
    else if (const Deck *d = p.deck(ids.front()))
        showDeck(*d);
    else if (const FoundationBeam *b = foundationBeam(p, ids.front()))
        showFoundationBeam(*b);
    else if (const FloorBeam *fb = floorBeam(p, ids.front()))
        showFloorBeam(*fb);
    else if (const FoundationPost *q = foundationPost(p, ids.front()))
        showFoundationPost(*q);
    else if (const LandscapeItem *it = landscapeItem(p, ids.front()))
        showLandscape(*it);
}

void PropertiesPanel::showLandscape(const LandscapeItem &item)
{
    const Id id = item.id;
    m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(landscapeKindName(item.kind)), m_form));
    auto *kind = new QComboBox(m_form);
    for (int k = 0; k <= int(kLastLandscapeKind); ++k)
        kind->addItem(landscapeKindName(LandscapeKind(k)), k);
    kind->setCurrentIndex(int(item.kind));
    m_layout->addRow(tr("Kind"), kind);
    connect(kind, &QComboBox::activated, this, [this, id, kind] {
        const auto k = LandscapeKind(kind->currentData().toInt());
        edit(tr("Change planting"), [&](Project &p) {
            if (LandscapeItem *it = landscapeItem(p, id)) {
                it->kind = k;
                it->name.clear();
                it->spread = 0;
            }
        });
    });
    // The plant: pick from the list for its kind, or type any name.
    auto *name = new QComboBox(m_form);
    name->setEditable(true);
    for (const PlantChoice &c : plantChoices(item.kind))
        name->addItem(c.name, c.name);
    name->setCurrentText(landscapeName(item));
    name->setToolTip(tr("Common and botanical name. Pick one or type your own."));
    m_layout->addRow(isLandscapeLight(item.kind) ? tr("Fixture") : tr("Plant"), name);
    auto applyName = [this, id, name] {
        const QString text = name->currentText().trimmed();
        edit(tr("Change plant"), [&](Project &p) {
            if (LandscapeItem *it = landscapeItem(p, id)) {
                it->name = text;
                it->spread = 0;  // the new plant's own spread
            }
        });
    };
    connect(name, &QComboBox::activated, this, applyName);
    connect(name->lineEdit(), &QLineEdit::editingFinished, this, [applyName, name, item] {
        if (name->currentText().trimmed() != landscapeName(item))
            applyName();
    });
    if (!isLandscapeLight(item.kind)) {
        lengthField(tr("Mature spread"), landscapeSpread(item), tr("Change spread"), [id](Project &p, double v) {
            if (LandscapeItem *it = landscapeItem(p, id))
                it->spread = std::clamp(v, units::inches(6), units::feet(100));
        }, units::inches(6));
        if (const PlantChoice *c = plantChoice(item.kind, landscapeName(item)); c && !c->size.isEmpty())
            m_layout->addRow(tr("Size to buy"), new QLabel(c->size, m_form));
    }
    m_layout->addRow(tr("Tag"), new QLabel(landscapeKey(item), m_form));
}

void PropertiesPanel::showFoundationBeam(const FoundationBeam &beam)
{
    const Id id = beam.id;
    const Project &proj = m_doc->project();
    const auto system = proj.unitSystem;
    m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(beam.flush ? tr("Flush beam") : tr("Girder")), m_form));

    auto *size = new QComboBox(m_form);
    for (const BeamSize &b : beamSizes())
        size->addItem(b.name, b.key);
    size->setCurrentIndex(std::max(0, size->findData(beamSize(beam.size).key)));
    size->setToolTip(tr("Built-up lumber, LVL, glulam or a steel W-shape. Have the size checked for the load it carries."));
    m_layout->addRow(tr("Size"), size);
    connect(size, &QComboBox::activated, this, [this, id, size] {
        const QString key = size->currentData().toString();
        edit(tr("Change girder size"), [&](Project &p) {
            if (FoundationBeam *b = foundationBeam(p, id))
                b->size = key;
        });
    });
    auto *sits = new QComboBox(m_form);
    sits->addItem(tr("Under the joists (dropped)"), false);
    sits->addItem(tr("Flush, joists in hangers"), true);
    sits->setCurrentIndex(beam.flush ? 1 : 0);
    m_layout->addRow(tr("Sits"), sits);
    connect(sits, &QComboBox::activated, this, [this, id, sits] {
        const bool flush = sits->currentData().toBool();
        edit(tr("Change girder"), [&](Project &p) {
            if (FoundationBeam *b = foundationBeam(p, id))
                b->flush = flush;
        });
    });
    const double len = distance(beam.a, beam.b);
    lengthField(tr("Length"), len, tr("Change girder length"), [id](Project &p, double v) {
        if (FoundationBeam *b = foundationBeam(p, id); b && distance(b->a, b->b) > 1)
            b->b = b->a + (b->b - b->a).normalized() * v;
    }, units::inches(12));
    const Vec2 u = (beam.b - beam.a).normalized();
    m_layout->addRow(tr("Runs"), new QLabel(std::abs(u.x) < 0.02 ? tr("Up and down the plan")
                                            : std::abs(u.y) < 0.02 ? tr("Across the plan")
                                                                   : tr("At an angle"), m_form));
    // What carries it.
    const FoundationPlan plan = foundationPlan(proj);
    const BeamBearing bearing = beamBearing(plan, beam);
    QStringList lines;
    for (int i = 0; i < bearing.supports.size(); ++i)
        lines << QStringLiteral("%1: %2").arg(units::formatLength(bearing.at[size_t(i)], system), bearing.supports[i]);
    if (!bearing.startSupported)
        lines.prepend(tr("<span style='color:#c0392b'>Start end has no support</span>"));
    if (!bearing.endSupported)
        lines << tr("<span style='color:#c0392b'>Far end has no support</span>");
    auto *bearings = new QLabel(lines.join(QStringLiteral("<br>")), m_form);
    bearings->setWordWrap(true);
    m_layout->addRow(tr("Bears on"), bearings);
    m_layout->addRow(tr("Longest span"), new QLabel(units::formatLength(bearing.longestSpan, system), m_form));

    auto *toWalls = new QPushButton(tr("Run it to the walls"), m_form);
    toWalls->setToolTip(tr("Stretch both ends to the foundation walls, where it bears in pockets"));
    connect(toWalls, &QPushButton::clicked, this, [this, id] { edit(tr("Run girder to walls"), [&](Project &p) { extendBeamToWalls(p, id); }); });
    auto *posts = new QPushButton(tr("Posts under it"), m_form);
    posts->setToolTip(tr("Add posts so no span is longer than 8'"));
    connect(posts, &QPushButton::clicked, this, [this, id] { edit(tr("Add posts under girder"), [&](Project &p) { addPostsUnderBeam(p, id); }); });
    auto *row = new QHBoxLayout;
    row->addWidget(toWalls);
    row->addWidget(posts);
    m_layout->addRow(row);
    auto *all = new QPushButton(tr("Make every girder this size"), m_form);
    connect(all, &QPushButton::clicked, this, [this, id] {
        edit(tr("Change girder sizes"), [&](Project &p) {
            const FoundationBeam *b = foundationBeam(p, id);
            if (!b)
                return;
            const QString key = b->size;
            for (FoundationBeam &other : p.foundation.beams)
                other.size = key;
            p.foundation.autoBeamSize = key;
        });
    });
    m_layout->addRow(all);
    auto *remove = new QPushButton(tr("Delete girder"), m_form);
    connect(remove, &QPushButton::clicked, this, [this, id] { edit(tr("Delete girder"), [&](Project &p) { removeFoundationSupport(p, id); }); });
    m_layout->addRow(remove);
}

void PropertiesPanel::showFloorBeam(const FloorBeam &beam)
{
    const Id id = beam.id;
    const Project &proj = m_doc->project();
    const auto system = proj.unitSystem;
    const BeamDesign d = designBeam(proj, beam);
    m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Beam %1").arg(d.mark)), m_form));

    auto *size = new QComboBox(m_form);
    size->addItem(tr("Sized from its load (%1)").arg(beam.size.isEmpty() ? d.sizeName : beamSize(autoBeamSize(proj, beam)).name), QString());
    for (const BeamSize &b : beamSizes())
        size->addItem(b.name, b.key);
    size->setCurrentIndex(beam.size.isEmpty() ? 0 : std::max(0, size->findData(beamSize(beam.size).key)));
    size->setToolTip(tr("Built-up lumber, LVL, glulam or a steel W-shape. Sized from its load, it picks the smallest that carries it."));
    m_layout->addRow(tr("Size"), size);
    connect(size, &QComboBox::activated, this, [this, id, size] {
        const QString key = size->currentData().toString();
        edit(tr("Change beam size"), [&](Project &p) {
            if (FloorBeam *b = floorBeam(p, id))
                b->size = key;
        });
    });
    auto *sits = new QComboBox(m_form);
    sits->addItem(tr("Dropped: joists sit on top"), false);
    sits->addItem(tr("Flush: joists in hangers"), true);
    sits->setCurrentIndex(beam.flush ? 1 : 0);
    sits->setToolTip(tr("A dropped beam shows below the ceiling. A flush beam's top is level with the joists', so the ceiling stays flat "
                        "where it is no deeper than they are."));
    m_layout->addRow(tr("Sits"), sits);
    connect(sits, &QComboBox::activated, this, [this, id, sits] {
        const bool flush = sits->currentData().toBool();
        edit(tr("Change beam"), [&](Project &p) {
            if (FloorBeam *b = floorBeam(p, id))
                b->flush = flush;
        });
    });
    lengthField(tr("Length"), d.length, tr("Change beam length"), [id](Project &p, double v) {
        if (FloorBeam *b = floorBeam(p, id); b && distance(b->a, b->b) > 1) {
            const double was = distance(b->a, b->b);
            b->b = b->a + (b->b - b->a).normalized() * v;
            for (double &x : b->posts)
                x = x > was - 1.0 ? v : std::min(x, v);
        }
    }, units::inches(12));
    auto *post = new QComboBox(m_form);
    for (int k = 0; k <= int(kLastBeamPostKind); ++k)
        post->addItem(beamPostKindName(BeamPostKind(k)), k);
    post->setCurrentIndex(int(beam.postKind));
    m_layout->addRow(tr("Posts"), post);
    connect(post, &QComboBox::activated, this, [this, id, post] {
        const auto k = BeamPostKind(post->currentData().toInt());
        edit(tr("Change beam posts"), [&](Project &p) {
            if (FloorBeam *b = floorBeam(p, id))
                b->postKind = k;
        });
    });

    // The check.
    auto *check = new QLabel(m_form);
    check->setWordWrap(true);
    check->setTextFormat(Qt::RichText);
    const QString verdict = d.ok() ? tr("<span style='color:#2e7d32'>Spans %1 of %2 allowed</span>")
                                         .arg(units::formatLength(d.longestSpan, system), units::formatLength(d.allowed, system))
                                   : tr("<span style='color:#c0392b'>Spans %1, only %2 allowed: needs %3</span>")
                                         .arg(units::formatLength(d.longestSpan, system), units::formatLength(d.allowed, system), d.needs);
    check->setText(QStringLiteral("%1<br><span style='color:gray'>%2. %3.</span>").arg(verdict, d.basis.toHtmlEscaped(), d.joists));
    m_layout->addRow(tr("Check"), check);
    QStringList lines;
    for (const BeamSupport &s : d.supports) {
        QString line = QStringLiteral("%1: %2, %3 lb; %4")
                           .arg(units::formatLength(s.along, system), s.text.toHtmlEscaped())
                           .arg(std::round(s.reaction / 10) * 10)
                           .arg(s.below.toHtmlEscaped());
        if (!s.belowOk)
            line = QStringLiteral("<span style='color:#c0392b'>%1</span>").arg(line);
        lines << line;
    }
    for (const QString &problem : d.problems)
        if (problem != d.undersized)
            lines << QStringLiteral("<span style='color:#c0392b'>%1</span>").arg(problem.toHtmlEscaped());
    auto *bearings = new QLabel(lines.join(QStringLiteral("<br>")), m_form);
    bearings->setWordWrap(true);
    bearings->setTextFormat(Qt::RichText);
    m_layout->addRow(tr("Bears on"), bearings);

    auto *toWalls = new QPushButton(tr("Run it to the walls"), m_form);
    toWalls->setToolTip(tr("Stretch both free ends along its line to the nearest wall, where it bears"));
    connect(toWalls, &QPushButton::clicked, this, [this, id] { edit(tr("Run beam to walls"), [&](Project &p) { extendFloorBeamToWalls(p, id); }); });
    auto *posts = new QPushButton(tr("Posts to fit"), m_form);
    posts->setToolTip(tr("Add posts so no span is longer than its size carries"));
    connect(posts, &QPushButton::clicked, this, [this, id] { edit(tr("Add posts under beam"), [&](Project &p) { addPostsToSpan(p, id); }); });
    auto *row = new QHBoxLayout;
    row->addWidget(toWalls);
    row->addWidget(posts);
    m_layout->addRow(row);
    auto *mid = new QPushButton(tr("Add a post in the middle"), m_form);
    connect(mid, &QPushButton::clicked, this, [this, id] {
        edit(tr("Add post"), [&](Project &p) {
            if (const FloorBeam *b = floorBeam(p, id))
                addBeamPost(p, id, distance(b->a, b->b) / 2);
        });
    });
    auto *clear = new QPushButton(tr("Remove the posts"), m_form);
    clear->setToolTip(tr("Take out every post; ends on walls still bear on them"));
    connect(clear, &QPushButton::clicked, this, [this, id] {
        edit(tr("Remove posts"), [&](Project &p) {
            if (FloorBeam *b = floorBeam(p, id))
                b->posts.clear();
        });
    });
    auto *row2 = new QHBoxLayout;
    row2->addWidget(mid);
    row2->addWidget(clear);
    m_layout->addRow(row2);
    auto *remove = new QPushButton(tr("Delete beam"), m_form);
    connect(remove, &QPushButton::clicked, this, [this, id] { edit(tr("Delete beam"), [&](Project &p) { removeFloorBeam(p, id); }); });
    m_layout->addRow(remove);
}

void PropertiesPanel::showFoundationPost(const FoundationPost &post)
{
    const Id id = post.id;
    m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Post or pier")), m_form));
    auto *kind = new QComboBox(m_form);
    for (int k = 0; k <= int(kLastSupportKind); ++k)
        kind->addItem(supportKindName(SupportKind(k)), k);
    kind->setCurrentIndex(int(post.kind));
    m_layout->addRow(tr("Kind"), kind);
    connect(kind, &QComboBox::activated, this, [this, id, kind] {
        const auto k = SupportKind(kind->currentData().toInt());
        edit(tr("Change post"), [&](Project &p) {
            if (FoundationPost *q = foundationPost(p, id))
                q->kind = k;
        });
    });
    lengthField(tr("Footing pad"), post.padSize, tr("Change pad size"), [id](Project &p, double v) {
        if (FoundationPost *q = foundationPost(p, id))
            q->padSize = std::clamp(v, units::inches(12), units::inches(72));
    }, units::inches(12));
    lengthField(tr("Pad thickness"), post.padDepth, tr("Change pad thickness"), [id](Project &p, double v) {
        if (FoundationPost *q = foundationPost(p, id))
            q->padDepth = std::clamp(v, units::inches(6), units::inches(36));
    }, units::inches(6));
    auto *all = new QPushButton(tr("Make every post like this"), m_form);
    connect(all, &QPushButton::clicked, this, [this, id] {
        edit(tr("Change posts"), [&](Project &p) {
            const FoundationPost *q = foundationPost(p, id);
            if (!q)
                return;
            const FoundationPost like = *q;
            for (FoundationPost &other : p.foundation.posts)
                other.kind = like.kind, other.padSize = like.padSize, other.padDepth = like.padDepth;
        });
    });
    m_layout->addRow(all);
    auto *remove = new QPushButton(tr("Delete post"), m_form);
    connect(remove, &QPushButton::clicked, this, [this, id] { edit(tr("Delete post"), [&](Project &p) { removeFoundationSupport(p, id); }); });
    m_layout->addRow(remove);
}

void PropertiesPanel::showDeck(const Deck &deck)
{
    const Id id = deck.id;
    const Project &proj = m_doc->project();
    const auto system = proj.unitSystem;
    m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(outdoorKindName(deck.kind)), m_form));

    auto *name = new QLineEdit(deck.name, m_form);
    m_layout->addRow(tr("Name"), name);
    connect(name, &QLineEdit::editingFinished, this, [this, id, name] {
        const QString text = name->text().trimmed();
        if (text.isEmpty() || text == m_doc->project().deck(id)->name)
            return;
        edit(tr("Rename deck"), [&](Project &p) {
            Deck d = *p.deck(id);
            d.name = text;
            p.replaceDeck(d);
        });
    });
    m_layout->addRow(tr("Area"), new QLabel(units::formatArea(deck.area(), system), m_form));
    // Rectangles: type a new size (it grows from its first corner). Any shape:
    // drag a side to slide it, a corner to move it, or the middle to move it all.
    if (deck.boundary.size() == 4) {
        const Vec2 o = deck.boundary[0], u = deck.boundary[1] - o, v = deck.boundary[3] - o;
        if (u.length() > 1 && v.length() > 1 && std::abs(dot(u.normalized(), v.normalized())) < 0.01) {
            for (int side = 0; side < 2; ++side) {
                auto *box = new QLineEdit(units::formatLength((side ? v : u).length(), system), m_form);
                box->setToolTip(tr("Type a size, like 12' or 3.6m. You can also drag the sides on the plan."));
                m_layout->addRow(side ? tr("Depth") : tr("Width"), box);
                connect(box, &QLineEdit::editingFinished, this, [this, id, box, side, system] {
                    const auto len = units::parseLength(box->text(), system);
                    const Deck *now = m_doc->project().deck(id);
                    if (!len || !now || now->boundary.size() != 4)
                        return;
                    const double w = distance(now->boundary[0], now->boundary[1]), d = distance(now->boundary[0], now->boundary[3]);
                    if (std::abs((side ? d : w) - *len) < 1.0)
                        return;
                    edit(tr("Resize %1").arg(outdoorKindName(now->kind).toLower()),
                         [&](Project &p) { resizeDeckRect(p, id, side ? w : *len, side ? *len : d); });
                });
            }
        }
    }
    auto *kind = new QComboBox(m_form);
    for (int i = 0; i <= int(kLastOutdoorKind); ++i)
        kind->addItem(outdoorKindName(OutdoorKind(i)), i);
    kind->setCurrentIndex(int(deck.kind));
    m_layout->addRow(tr("Kind"), kind);
    connect(kind, &QComboBox::activated, this, [this, id, kind](int index) {
        const auto k = OutdoorKind(kind->itemData(index).toInt());
        if (k == m_doc->project().deck(id)->kind)
            return;
        edit(tr("Change outdoor area"), [&](Project &p) {
            Deck d = *p.deck(id);
            d.kind = k;
            if (d.flatwork()) {
                d.railing = false;
                d.thickness = k == OutdoorKind::Outbuilding ? units::feet(8) : k == OutdoorKind::Driveway ? units::inches(5) : units::inches(4);
            }
            p.replaceDeck(d);
        });
    });
    if (deck.kind == OutdoorKind::Deck || deck.kind == OutdoorKind::ConcretePatio || deck.kind == OutdoorKind::PaverPatio) {
        // A covered porch: a roof on columns.
        auto *covered = new QCheckBox(tr("Covered: roof on columns"), m_form);
        covered->setChecked(deck.covered);
        covered->setToolTip(tr("A shed roof off the house over this porch, on a beam and columns along the open side"));
        m_layout->addRow(tr("Porch roof"), covered);
        connect(covered, &QCheckBox::toggled, this, [this, id](bool on) {
            edit(on ? tr("Cover porch") : tr("Uncover porch"), [&](Project &p) {
                Deck d = *p.deck(id);
                d.covered = on;
                p.replaceDeck(d);
            });
        });
        if (deck.covered) {
            auto *style = new QComboBox(m_form);
            for (int i = 0; i <= int(kLastColumnStyle); ++i)
                style->addItem(columnStyleName(ColumnStyle(i)), i);
            style->setCurrentIndex(int(deck.columns));
            m_layout->addRow(tr("Columns"), style);
            connect(style, &QComboBox::activated, this, [this, id, style](int index) {
                const auto cs = ColumnStyle(style->itemData(index).toInt());
                if (cs == m_doc->project().deck(id)->columns)
                    return;
                edit(tr("Change porch columns"), [&](Project &p) {
                    Deck d = *p.deck(id);
                    d.columns = cs;
                    d.columnSize = 0;
                    p.replaceDeck(d);
                });
            });
            const PorchCover pc = porchCover(proj, deck);
            lengthField(tr("Column size"), pc.valid ? pc.size : usualColumnSize(deck.columns), tr("Change column size"),
                        [id](Project &p, double v) {
                            Deck d = *p.deck(id);
                            d.columnSize = v;
                            p.replaceDeck(d);
                        }, units::inches(3.5));
            auto *pitch = new QComboBox(m_form);
            pitch->addItem(tr("Usual (house roof, 4/12 at most)"), 0.0);
            for (int r = 1; r <= 8; ++r) {
                pitch->addItem(QStringLiteral("%1/12").arg(r), double(r));
                if (std::abs(deck.roofPitch - r) < 0.01)
                    pitch->setCurrentIndex(pitch->count() - 1);
            }
            m_layout->addRow(tr("Roof slope"), pitch);
            connect(pitch, &QComboBox::activated, this, [this, id, pitch](int index) {
                const double v = pitch->itemData(index).toDouble();
                edit(tr("Change porch roof slope"), [&](Project &p) {
                    Deck d = *p.deck(id);
                    d.roofPitch = v;
                    p.replaceDeck(d);
                });
            });
            if (pc.valid)
                m_layout->addRow(QString(), new QLabel(tr("%n column(s), %1 under the beam, %2/12 roof", nullptr, int(pc.columns.size()))
                                                           .arg(units::formatLength(pc.beamBottom - pc.floor, system))
                                                           .arg(pc.pitch, 0, 'f', 1),
                                                       m_form));
        }
    }
    if (deck.kind == OutdoorKind::Outbuilding) {
        lengthField(tr("Wall height"), deck.thickness, tr("Change outbuilding height"), [id](Project &p, double v) {
            Deck d = *p.deck(id);
            d.thickness = std::clamp(v, units::feet(6), units::feet(20));
            p.replaceDeck(d);
        }, units::feet(6));
        return;
    }
    if (deck.flatwork()) {
        if (deck.kind != OutdoorKind::PaverPatio)
            lengthField(tr("Concrete thickness"), deck.thickness, tr("Change slab thickness"), [id](Project &p, double v) {
                Deck d = *p.deck(id);
                d.thickness = std::clamp(v, units::inches(2), units::inches(12));
                p.replaceDeck(d);
            }, units::inches(2));
        return;
    }
    if (!deckAgainstHouse(proj, deck))
        lengthField(tr("Above ground"), deck.height, tr("Change deck height"), [id](Project &p, double v) {
            Deck d = *p.deck(id);
            d.height = v;
            p.replaceDeck(d);
        }, 0.0);

    auto *railing = new QCheckBox(tr("Railing on the open sides"), m_form);
    railing->setChecked(deck.railing);
    m_layout->addRow(tr("Railing"), railing);
    connect(railing, &QCheckBox::toggled, this, [this, id](bool on) {
        edit(on ? tr("Add deck railing") : tr("Remove deck railing"), [&](Project &p) {
            Deck d = *p.deck(id);
            d.railing = on;
            p.replaceDeck(d);
        });
    });
    const DeckPlan plan = deckPlan(proj, deck);
    if (!deck.railing && plan.highest >= kGuardHeight) {
        auto *warn = new QLabel(tr("Decks 30\" or more above the ground need a railing at least 36\" high."), m_form);
        warn->setWordWrap(true);
        warn->setStyleSheet(QStringLiteral("color: #fcd34d;"));
        m_layout->addRow(QString(), warn);
    }

    if (plan.valid) {
        if (deckAgainstHouse(proj, deck))
            m_layout->addRow(tr("Above ground"), new QLabel(tr("%1 at most").arg(units::formatLength(plan.highest, system)), m_form));
        m_layout->addRow(tr("Joists"), new QLabel(tr("%1 at %2 on centre").arg(plan.joistSize, units::formatInches(plan.spacing, system)), m_form));
        m_layout->addRow(tr("Beam"), new QLabel(tr("%1 on %n %2 post(s)", nullptr, int(plan.posts.size())).arg(plan.beamName, plan.postSize), m_form));
        m_layout->addRow(tr("Ledger"), new QLabel(plan.ledgered ? tr("%1 with %n lag screw(s)", nullptr, plan.ledgerFasteners).arg(plan.joistSize)
                                                                : tr("Free-standing"), m_form));
        if (!plan.stairs.empty())
            m_layout->addRow(tr("Stairs"), new QLabel(tr("%n stair(s), %1 risers", nullptr, int(plan.stairs.size())).arg(plan.stairs.front().risers), m_form));
        if (!plan.problems.isEmpty()) {
            auto *warn = new QLabel(plan.problems.join(QStringLiteral("\n")), m_form);
            warn->setWordWrap(true);
            warn->setStyleSheet(QStringLiteral("color: #fcd34d;"));
            m_layout->addRow(QString(), warn);
        }
    }
    auto *builder = new QPushButton(tr("Deck builder…"), m_form);
    builder->setToolTip(tr("Joists, beams, posts, boards, railing and stairs, with the framing plan"));
    m_layout->addRow(QString(), builder);
    connect(builder, &QPushButton::clicked, this, [this, id] {
        DeckBuilderDialog dialog(m_doc, id, window());
        dialog.exec();
    });
}

void PropertiesPanel::showAnnotation(const Annotation &a)
{
    const Id id = a.id;
    const auto system = m_doc->project().unitSystem;
    if (a.kind == AnnotationKind::Revision) {
        m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Revision cloud")), m_form));
        auto *num = new QComboBox(m_form);
        num->setEditable(true);
        for (const Revision &r : m_doc->project().info.revisions)
            if (!r.number.isEmpty())
                num->addItem(r.number);
        num->setCurrentText(a.text);
        num->setToolTip(tr("The revision this change belongs to, shown in the delta"));
        m_layout->addRow(tr("Revision"), num);
        connect(num->lineEdit(), &QLineEdit::editingFinished, this, [this, id, num] {
            const QString v = num->currentText().trimmed();
            if (const Annotation *an = m_doc->project().annotation(id); an && an->text != v && !v.isEmpty())
                edit(tr("Change revision"), [&](Project &p) {
                    Annotation c = *p.annotation(id);
                    c.text = v;
                    p.replaceAnnotation(c);
                });
        });
        const Vec2 size{std::abs(a.end.x - a.start.x), std::abs(a.end.y - a.start.y)};
        lengthField(tr("Width"), size.x, tr("Resize cloud"), [id](Project &p, double v) {
            Annotation c = *p.annotation(id);
            const double lo = std::min(c.start.x, c.end.x);
            c.start.x = lo, c.end.x = lo + std::max(v, units::feet(1));
            p.replaceAnnotation(c);
        }, units::feet(1));
        lengthField(tr("Height"), size.y, tr("Resize cloud"), [id](Project &p, double v) {
            Annotation c = *p.annotation(id);
            const double lo = std::min(c.start.y, c.end.y);
            c.start.y = lo, c.end.y = lo + std::max(v, units::feet(1));
            p.replaceAnnotation(c);
        }, units::feet(1));
        return;
    }
    if (a.kind == AnnotationKind::Note) {
        m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Note")), m_form));
        auto *text = new QPlainTextEdit(a.text, m_form);
        text->setMaximumHeight(90);
        m_layout->addRow(tr("Words"), text);
        auto *apply = new QPushButton(tr("Update note"), m_form);
        m_layout->addRow(QString(), apply);
        connect(apply, &QPushButton::clicked, this, [this, id, text] {
            const QString words = text->toPlainText().trimmed();
            if (words.isEmpty() || words == m_doc->project().annotation(id)->text)
                return;
            edit(tr("Change note"), [&](Project &p) {
                Annotation n = *p.annotation(id);
                n.text = words;
                p.replaceAnnotation(n);
            });
        });
        auto *arrow = new QCheckBox(tr("Arrow to what it's about"), m_form);
        arrow->setChecked(a.leader);
        arrow->setToolTip(tr("A leader line with an arrowhead. Drag its tip onto a wall, cabinet or reference point and it "
                             "follows it when that moves"));
        m_layout->addRow(tr("Leader"), arrow);
        connect(arrow, &QCheckBox::toggled, this, [this, id](bool on) {
            edit(on ? tr("Add note arrow") : tr("Remove note arrow"), [&](Project &p) {
                Annotation n = *p.annotation(id);
                n.leader = on;
                if (on && distance(n.end, n.start) < 1.0)
                    n.end = n.start + Vec2{-units::feet(4), -units::feet(3)};
                if (on)
                    attachLeader(p, n);
                else
                    n.end = n.start, n.host = 0, n.endPoint = 0;
                p.replaceAnnotation(n);
            });
        });
        if (a.leader) {
            QString to = tr("Nothing: stays where it is");
            const Project &proj = m_doc->project();
            if (const Annotation *pt = proj.annotation(a.endPoint))
                to = tr("Point %1").arg(pt->text);
            else if (proj.wall(a.host))
                to = tr("A wall");
            else if (const Fixture *f = proj.fixture(a.host))
                to = fixtureSpec(f->kind).name;
            m_layout->addRow(tr("Points to"), new QLabel(to, m_form));
        }
        return;
    }
    if (a.kind == AnnotationKind::Point) {
        m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Reference point")), m_form));
        auto *name = new QLineEdit(a.text, m_form);
        name->setToolTip(tr("A short name, like A or CL sink"));
        m_layout->addRow(tr("Name"), name);
        connect(name, &QLineEdit::editingFinished, this, [this, id, name] {
            const QString words = name->text().trimmed();
            if (words == m_doc->project().annotation(id)->text)
                return;
            edit(tr("Rename point"), [&](Project &p) {
                Annotation n = *p.annotation(id);
                n.text = words;
                p.replaceAnnotation(n);
            });
        });
        const Project &proj = m_doc->project();
        QString on = tr("Nothing: stays where it is");
        if (const Wall *w = proj.wall(a.host))
            on = w->kind == WallKind::Exterior ? tr("An exterior wall, moves with it") : tr("An interior wall, moves with it");
        else if (const Fixture *f = proj.fixture(a.host))
            on = tr("%1, moves with it").arg(fixtureSpec(f->kind).name);
        auto *onLabel = new QLabel(on, m_form);
        onLabel->setWordWrap(true);
        m_layout->addRow(tr("Sits on"), onLabel);
        auto *height = new QLineEdit(a.height >= 0 ? units::formatLength(a.height, system) : QString(), m_form);
        height->setPlaceholderText(tr("not on the story pole"));
        height->setToolTip(tr("Height above this floor, such as 3' 6\" for an outlet or a mark. "
                              "With a height, the point shows on the story pole beside elevations and sections."));
        m_layout->addRow(tr("Height"), height);
        connect(height, &QLineEdit::editingFinished, this, [this, id, height, system] {
            const QString text = height->text().trimmed();
            double v = -1;
            if (!text.isEmpty()) {
                const auto parsed = units::parseLength(text, system);
                if (!parsed)
                    return;
                v = std::clamp(*parsed, 0.0, units::feet(60));
            }
            if (std::abs(v - m_doc->project().annotation(id)->height) < 0.5)
                return;
            edit(tr("Change point height"), [&](Project &p) {
                Annotation n = *p.annotation(id);
                n.height = v;
                p.replaceAnnotation(n);
            });
        });
        int tied = 0;
        for (const Annotation &d : proj.annotations())
            tied += d.kind == AnnotationKind::Dimension && (d.startPoint == id || d.endPoint == id);
        m_layout->addRow(tr("Dimensions"), new QLabel(tied ? tr("%n tied to it", nullptr, tied) : tr("None yet"), m_form));
        return;
    }
    m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Dimension")), m_form));
    m_layout->addRow(tr("Measures"), new QLabel(units::formatLength(distance(a.start, a.end), system), m_form));
    auto *label = new QLineEdit(a.text, m_form);
    label->setPlaceholderText(tr("Shows the length"));
    label->setToolTip(tr("Leave empty to show the measured length, or write your own, like \"Verify in field\""));
    m_layout->addRow(tr("Label"), label);
    connect(label, &QLineEdit::editingFinished, this, [this, id, label] {
        const QString words = label->text().trimmed();
        if (words == m_doc->project().annotation(id)->text)
            return;
        edit(tr("Change dimension label"), [&](Project &p) {
            Annotation d = *p.annotation(id);
            d.text = words;
            p.replaceAnnotation(d);
        });
    });
    auto *flip = new QPushButton(tr("Other side"), m_form);
    flip->setToolTip(tr("Put the dimension line on the other side of what it measures"));
    m_layout->addRow(tr("Side"), flip);
    connect(flip, &QPushButton::clicked, this, [this, id] {
        edit(tr("Flip dimension"), [&](Project &p) {
            Annotation d = *p.annotation(id);
            d.offset = -d.offset;
            p.replaceAnnotation(d);
        });
    });
}

void PropertiesPanel::showFixture(const Fixture &fixture)
{
    const Id id = fixture.id;
    const FixtureSpec &spec = fixtureSpec(fixture.kind);
    const auto system = m_doc->project().unitSystem;
    m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(spec.name), m_form));
    phaseField(fixture.phase, true, [id](Project &p, Phase ph) {
        Fixture f = *p.fixture(id);
        f.phase = ph;
        p.replaceFixture(f);
    });

    auto setWidth = [id](Project &p, double v) {
        Fixture f = *p.fixture(id);
        f.width = v;
        if (f.kind == FixtureKind::CeilingFan)
            f.depth = v;  // a fan's blade sweep is round
        p.replaceFixture(f);
    };
    if (isLightFixture(fixture.kind) || fixture.kind == FixtureKind::ThreeWaySwitch) {
        // Which switch turns it on (a 3-way: its partner at the other door).
        const Project &pr = m_doc->project();
        auto *pick = new QComboBox(m_form);
        const bool partner = fixture.kind == FixtureKind::ThreeWaySwitch;
        pick->addItem(partner ? tr("None (the first of a pair)") : tr("Nearest switch in the room"), QVariant::fromValue<qulonglong>(0));
        std::vector<std::pair<double, const Fixture *>> near;
        for (const Fixture &g : pr.fixtures())
            if (g.level == fixture.level && g.id != fixture.id && isSwitchFixture(g.kind) && (!partner || g.kind == FixtureKind::ThreeWaySwitch))
                near.push_back({distance(g.position, fixture.position), &g});
        std::sort(near.begin(), near.end(), [](auto a, auto b) { return a.first < b.first; });
        int current = 0;
        for (const auto &[d, g] : near) {
            const Room *r = roomAt(pr, g->level, g->position + g->facing.normalized() * units::inches(6));
            pick->addItem(tr("%1 in %2, %3 away")
                              .arg(g->kind == FixtureKind::ThreeWaySwitch ? tr("3-way switch") : tr("Switch"),
                                   r && !r->name.isEmpty() ? r->name : tr("this floor"), units::formatLength(d, system)),
                          QVariant::fromValue<qulonglong>(g->id));
            if (g->id == fixture.switchedBy)
                current = pick->count() - 1;
        }
        pick->setCurrentIndex(current);
        pick->setToolTip(partner ? tr("The other 3-way switch, drawn with a traveller between them") : tr("The switch leg on the electrical plan"));
        m_layout->addRow(partner ? tr("Partner switch") : tr("Switched from"), pick);
        connect(pick, &QComboBox::currentIndexChanged, this, [this, pick, id](int index) {
            const Id s = Id(pick->itemData(index).toULongLong());
            edit(tr("Change switch"), [&](Project &p) {
                Fixture f = *p.fixture(id);
                f.switchedBy = s;
                p.replaceFixture(f);
            });
        });
    }
    const bool electrical = isElectrical(fixture.kind);
    if (electrical && spec.widths.empty()) {
        // Outlets, switches and lights: only where they sit matters.
        if (spec.againstWall)
            lengthField(tr("Height above floor"), fixture.elevation, tr("Change height"), [id](Project &p, double v) {
                Fixture f = *p.fixture(id);
                f.elevation = v;
                p.replaceFixture(f);
            }, 0.0);
        return;
    }
    if (!spec.widths.empty()) {
        // Cabinets and appliances come in standard widths, so offer those.
        auto *width = new QComboBox(m_form);
        int current = -1;
        for (double w : spec.widths) {
            width->addItem(units::formatInches(w, system), w);
            if (std::abs(w - fixture.width) < 1)
                current = width->count() - 1;
        }
        if (current < 0) {
            width->addItem(units::formatLength(fixture.width, system), fixture.width);
            current = width->count() - 1;
        }
        width->setCurrentIndex(current);
        m_layout->addRow(tr("Width"), width);
        connect(width, &QComboBox::currentIndexChanged, this, [this, width, setWidth](int index) {
            const double v = width->itemData(index).toDouble();
            edit(tr("Change width"), [&](Project &p) { setWidth(p, v); });
        });
    } else {
        lengthField(tr("Width"), fixture.width, tr("Change width"), setWidth, units::inches(6));
    }
    if (electrical)
        return;
    lengthField(tr("Depth"), fixture.depth, tr("Change depth"), [id](Project &p, double v) {
        Fixture f = *p.fixture(id);
        // Keep the back where it is, so cabinets stay against the wall.
        f.position = f.position + f.facing * ((v - f.depth) / 2);
        f.depth = v;
        p.replaceFixture(f);
    }, units::inches(6));
    auto setHeight = [id](Project &p, double v) {
        Fixture f = *p.fixture(id);
        f.height = v;
        p.replaceFixture(f);
    };
    if (!spec.heights.empty()) {
        auto *height = new QComboBox(m_form);
        int current = -1;
        for (double h : spec.heights) {
            height->addItem(units::formatInches(h, system), h);
            if (std::abs(h - fixture.height) < 1)
                current = height->count() - 1;
        }
        if (current < 0) {
            height->addItem(units::formatLength(fixture.height, system), fixture.height);
            current = height->count() - 1;
        }
        height->setCurrentIndex(current);
        m_layout->addRow(tr("Height"), height);
        connect(height, &QComboBox::currentIndexChanged, this, [this, height, setHeight](int index) {
            const double v = height->itemData(index).toDouble();
            edit(tr("Change height"), [&](Project &p) { setHeight(p, v); });
        });
    } else {
        lengthField(tr("Height"), fixture.height, tr("Change height"), setHeight, units::inches(4));
    }
    if (isCabinet(fixture.kind)) {
        auto *style = new QComboBox(m_form);
        for (int i = 0; i <= int(kLastCabinetStyle); ++i)
            style->addItem(cabinetStyleName(CabinetStyle(i)));
        style->setCurrentIndex(int(fixture.cabinetStyle));
        style->setToolTip(tr("How the doors and drawer fronts look"));
        m_layout->addRow(tr("Doors"), style);
        connect(style, &QComboBox::activated, this, [this, id](int index) {
            edit(tr("Change cabinet doors"), [&](Project &p) {
                Fixture f = *p.fixture(id);
                f.cabinetStyle = CabinetStyle(index);
                p.replaceFixture(f);
                p.defaults.cabinetDoors = f.cabinetStyle;  // new cabinets follow
            });
        });
        // Trim and tops.
        auto combo = [&](const QString &label, const QStringList &items, int current, const QString &tip,
                         std::function<void(Fixture &, int)> apply) {
            auto *box = new QComboBox(m_form);
            box->addItems(items);
            box->setCurrentIndex(current);
            box->setToolTip(tip);
            m_layout->addRow(label, box);
            connect(box, &QComboBox::activated, this, [this, id, label, apply](int index) {
                edit(tr("Change %1").arg(label.toLower()), [&](Project &p) {
                    Fixture f = *p.fixture(id);
                    apply(f, index);
                    p.replaceFixture(f);
                });
            });
        };
        auto check = [&](const QString &label, bool on, const QString &tip, std::function<void(Fixture &, bool)> apply) {
            auto *box = new QCheckBox(label, m_form);
            box->setChecked(on);
            box->setToolTip(tip);
            m_layout->addRow(QString(), box);
            connect(box, &QCheckBox::toggled, this, [this, id, label, apply](bool v) {
                edit(tr("Change %1").arg(label.toLower()), [&](Project &p) {
                    Fixture f = *p.fixture(id);
                    apply(f, v);
                    p.replaceFixture(f);
                });
            });
        };
        if (hasCountertop(fixture.kind)) {
            QStringList counters;
            for (int i = 0; i <= int(kLastCounterKind); ++i)
                counters << counterName(CounterKind(i));
            combo(tr("Countertop"), counters, int(fixture.counter), tr("What the top is made of"),
                  [](Fixture &f, int i) { f.counter = CounterKind(i); });
            if (fixture.kind != FixtureKind::Island) {
                QStringList splashes;
                for (int i = 0; i <= int(kLastBacksplash); ++i)
                    splashes << backsplashName(Backsplash(i));
                combo(tr("Backsplash"), splashes, int(fixture.backsplash), tr("A 4\" splash of the counter material, or tile up to the wall cabinets"),
                      [](Fixture &f, int i) { f.backsplash = Backsplash(i); });
            }
            QStringList edges;
            for (int i = 0; i <= int(kLastCounterEdge); ++i)
                edges << counterEdgeName(CounterEdge(i));
            combo(tr("Counter edge"), edges, int(fixture.counterEdge), tr("The profile on the finished edges, for the fabricator"),
                  [](Fixture &f, int i) { f.counterEdge = CounterEdge(i); });
            if (takesSeatingOverhang(fixture.kind)) {
                const QStringList overhangs{tr("None"), tr("10\" (counter stools)"), tr("12\" (counter stools)"), tr("15\" (comfortable)")};
                const double values[] = {0, units::inches(10), units::inches(12), units::inches(15)};
                int current = 0;
                for (int i = 0; i < 4; ++i)
                    if (std::abs(fixture.seatingOverhang - values[i]) < 1)
                        current = i;
                combo(tr("Seating overhang"), overhangs, current,
                      tr("The top runs past the back for stools. Over 10\" needs corbels or brackets for stone; 15\" gives knee room"),
                      [values](Fixture &f, int i) { f.seatingOverhang = values[std::clamp(i, 0, 3)]; });
            }
        }
        if (fixture.kind != FixtureKind::BaseFiller && fixture.kind != FixtureKind::WallFiller && fixture.kind != FixtureKind::TallFiller) {
            QStringList ends;
            for (int i = 0; i <= int(kLastEndPanels); ++i)
                ends << endPanelsName(EndPanels(i));
            combo(tr("End panels"), ends, int(fixture.endPanels),
                  tr("Finished panels on the sides. On open ends: wherever the side isn't against a wall or another cabinet"),
                  [](Fixture &f, int i) { f.endPanels = EndPanels(i); });
        }
        if (takesCrown(fixture.kind))
            check(tr("Crown molding"), fixture.crown, tr("Crown along the top, returned around open ends"),
                  [](Fixture &f, bool v) { f.crown = v; });
        if (isWallHung(fixture.kind))
            check(tr("Light rail"), fixture.lightRail, tr("Light rail molding under the front, to hide under-cabinet lights"),
                  [](Fixture &f, bool v) { f.lightRail = v; });

        auto *all = new QPushButton(tr("Match all cabinets to this one"), m_form);
        all->setToolTip(tr("Give every cabinet these doors, countertop, backsplash and moldings (where they fit)"));
        m_layout->addRow(QString(), all);
        connect(all, &QPushButton::clicked, this, [this, id] {
            edit(tr("Match all cabinets"), [&](Project &p) {
                const Fixture model = *p.fixture(id);
                std::vector<Fixture> change;
                for (const Fixture &f : p.fixtures())
                    if (isCabinet(f.kind) && f.id != id)
                        change.push_back(f);
                for (Fixture f : change) {
                    f.cabinetStyle = model.cabinetStyle;
                    if (hasCountertop(model.kind)) {
                        f.counter = model.counter;
                        f.backsplash = model.backsplash;
                        f.counterEdge = model.counterEdge;
                    }
                    if (takesCrown(model.kind) && takesCrown(f.kind))
                        f.crown = model.crown;
                    if (isWallHung(model.kind) && isWallHung(f.kind))
                        f.lightRail = model.lightRail;
                    p.replaceFixture(f);
                }
                p.defaults.cabinetDoors = model.cabinetStyle;
            });
        });
    }
    if (isCornerCabinet(fixture.kind) || fixture.kind == FixtureKind::NeoAngleShower) {
        auto *corner = new QComboBox(m_form);
        corner->addItems({tr("On the left"), tr("On the right")});
        corner->setCurrentIndex(fixture.mirrored ? 1 : 0);
        corner->setToolTip(tr("Which side the corner (or the blind part) is on, as you face the cabinet"));
        m_layout->addRow(tr("Corner"), corner);
        connect(corner, &QComboBox::activated, this, [this, id](int index) {
            edit(tr("Change corner side"), [&](Project &p) {
                Fixture f = *p.fixture(id);
                f.mirrored = index == 1;
                p.replaceFixture(f);
            });
        });
    }
    if (fixture.elevation > units::inches(12) || fixture.kind == FixtureKind::WallCabinet)
        lengthField(tr("Bottom above floor"), fixture.elevation, tr("Change cabinet height"), [id](Project &p, double v) {
            Fixture f = *p.fixture(id);
            f.elevation = v;
            p.replaceFixture(f);
        }, 0.0);

    if (wallBehind(m_doc->project(), fixture)) {
        auto *centre = new QPushButton(tr("Center between walls"), m_form);
        centre->setToolTip(tr("Slide it along the wall to the middle, between the walls on either side (Ctrl+Shift+C)"));
        m_layout->addRow(tr("Position"), centre);
        connect(centre, &QPushButton::clicked, this, [this, id] {
            edit(tr("Center between walls"), [&](Project &p) { centreBetweenWalls(p, id); });
        });
    }

    auto *turn = new QPushButton(tr("Turn 90°"), m_form);
    turn->setToolTip(tr("Turn a quarter turn about its centre"));
    m_layout->addRow(tr("Direction"), turn);
    connect(turn, &QPushButton::clicked, this, [this, id] {
        edit(tr("Turn %1").arg(fixtureSpec(m_doc->project().fixture(id)->kind).name.toLower()), [&](Project &p) {
            Fixture f = *p.fixture(id);
            f.facing = f.facing.perpendicular() * -1.0;  // clockwise
            p.replaceFixture(f);
        });
    });
}

void PropertiesPanel::showMessage(const QString &text)
{
    auto *label = new QLabel(text, m_form);
    label->setWordWrap(true);
    label->setStyleSheet(QStringLiteral("color: palette(mid);"));
    m_layout->addRow(label);
}

void PropertiesPanel::edit(const QString &undoText, const std::function<void(Project &)> &change)
{
    Project before = m_doc->project();
    change(m_doc->project());
    clampOpenings(m_doc->project());
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, undoText, std::move(before), m_doc->project()));
}

QLineEdit *PropertiesPanel::lengthField(const QString &label, double mm, const QString &undoText,
                                        std::function<void(Project &, double)> apply, double minimum)
{
    const auto system = m_doc->project().unitSystem;
    auto *field = new QLineEdit(units::formatLength(mm, system), m_form);
    field->setToolTip(tr("Type a length such as 12' 6\", 36\" or 3.5m, a sum such as 12' + 6\" or 10'/2, or +6\" to add to it"));
    m_layout->addRow(label, field);
    connect(field, &QLineEdit::editingFinished, this, [=, this] {
        const auto value = units::parseLengthChange(field->text(), mm, system);
        if (!value || *value < minimum) {
            field->setText(units::formatLength(mm, system));  // put back the old value
            return;
        }
        if (std::abs(*value - mm) < 0.01)
            return;
        edit(undoText, [&](Project &p) { apply(p, *value); });
    });
    return field;
}

void PropertiesPanel::phaseField(Phase current, bool canRemove, const std::function<void(Project &, Phase)> &apply)
{
    auto *phase = new QComboBox(m_form);
    phase->addItem(tr("New"));
    phase->addItem(tr("Existing, stays"));
    if (canRemove)
        phase->addItem(tr("Existing, remove"));
    phase->setCurrentIndex(std::min(int(current), phase->count() - 1));
    phase->setToolTip(tr("For remodels: what is built new, what is already there, and what comes out"));
    m_layout->addRow(tr("Work"), phase);
    connect(phase, &QComboBox::activated, this, [this, apply](int index) {
        edit(tr("Change remodel work"), [&](Project &p) { apply(p, Phase(index)); });
    });
}

// A curved wall: its radius, turn and length along the curve, how many flat
// sections a bay has, and a way back to a straight wall.
void PropertiesPanel::showCurve(const Wall &wall)
{
    const Id curve = wall.curve;
    const auto arc = curveArc(m_doc->project(), curve);
    if (!arc)
        return;
    const auto system = m_doc->project().unitSystem;
    const double turn = arc->sweep * 180 / M_PI;
    lengthField(tr("Radius"), arc->radius, tr("Change curve radius"), [curve](Project &p, double r) {
        // Same ends, a new radius: the turn changes to fit (a radius under half the
        // span can't reach both ends, so it stays a half circle).
        const auto a = curveArc(p, curve);
        const double chord = distance(a->start(), a->end());
        const double rr = std::max(r, chord / 2 + 0.5);
        double sweep = 2 * std::asin(std::min(1.0, chord / (2 * rr)));
        if (std::abs(a->sweep) > M_PI)
            sweep = 2 * M_PI - sweep;  // stays the long way round
        if (const auto next = arcWithSweep(a->start(), a->end(), a->sweep < 0 ? -sweep : sweep))
            rebuildCurve(p, curve, *next);
    });
    auto *sweep = new QDoubleSpinBox(m_form);
    sweep->setRange(-359, 359);
    sweep->setDecimals(1);
    sweep->setSuffix(QStringLiteral("°"));
    sweep->setValue(turn);
    sweep->setToolTip(tr("How far the curve turns, from its start (negative: clockwise). It keeps its centre and start."));
    m_layout->addRow(tr("Turn"), sweep);
    connect(sweep, &QDoubleSpinBox::editingFinished, this, [this, curve, sweep] {
        const auto a = curveArc(m_doc->project(), curve);
        if (!a || std::abs(sweep->value() - a->sweep * 180 / M_PI) < 0.05)
            return;
        edit(tr("Change curve turn"), [&](Project &p) {
            if (const auto next = arcAround(a->centre, a->start(), sweep->value()))
                rebuildCurve(p, curve, *next);
        });
    });
    lengthField(tr("Bulge"), std::abs(arc->bulge()), tr("Change curve bulge"), [curve](Project &p, double b) {
        const auto a = curveArc(p, curve);
        if (const auto next = arcWithBulge(a->start(), a->end(), a->bulge() < 0 ? -b : b))
            rebuildCurve(p, curve, *next);
    });
    m_layout->addRow(tr("Along the curve"), new QLabel(units::formatLength(arc->length(), system), m_form));
    m_layout->addRow(tr("End to end"), new QLabel(units::formatLength(distance(arc->start(), arc->end()), system), m_form));
    auto *sections = new QSpinBox(m_form);
    sections->setRange(0, 24);
    sections->setSpecialValueText(tr("Smooth"));
    sections->setValue(wall.curveSegments);
    sections->setToolTip(tr("Smooth: a true curve (doors and windows each get a flat section). "
                            "2 or more: a bay of that many equal flat sections, like a bow window."));
    m_layout->addRow(tr("Flat sections"), sections);
    connect(sections, &QSpinBox::editingFinished, this, [this, curve, sections] {
        const auto a = curveArc(m_doc->project(), curve);
        const auto facets = curveFacets(m_doc->project(), curve);
        if (!a || facets.empty() || facets.front()->curveSegments == sections->value())
            return;
        const int n = sections->value() == 1 ? 2 : sections->value();
        edit(n ? tr("Curved bay of %1 sections").arg(n) : tr("Smooth curve"), [&](Project &p) { rebuildCurve(p, curve, *a, n); });
    });
    auto *straighten = new QPushButton(tr("Make it straight"), m_form);
    straighten->setToolTip(tr("One straight wall from the curve's start to its end; doors and windows stay on it"));
    connect(straighten, &QPushButton::clicked, this, [this, curve] {
        edit(tr("Straighten curved wall"), [&](Project &p) { straightenCurve(p, curve); });
    });
    m_layout->addRow(straighten);
}

void PropertiesPanel::showWall(const Wall &wall)
{
    const Id id = wall.id;
    const bool curved = wall.curve != 0;
    QString what = wall.divider ? tr("Room divider") : wall.kind == WallKind::Exterior ? tr("Exterior wall") : tr("Interior wall");
    if (curved)
        what = wall.curveSegments > 0 ? tr("%1, curved bay").arg(what) : tr("%1, curved").arg(what);
    auto *title = new QLabel(QStringLiteral("<b>%1</b>").arg(what), m_form);
    m_layout->addRow(title);

    // A change to a curved wall goes to every flat section of it.
    auto each = [id](Project &p, const std::function<void(Wall &)> &change) {
        for (Id f : wallAndCurve(p, id)) {
            Wall w = *p.wall(f);
            change(w);
            p.replaceWall(w);
        }
    };

    auto *kind = new QComboBox(m_form);
    kind->addItems({tr("Exterior wall"), tr("Interior wall")});
    if (!curved)
        kind->addItem(tr("Room divider (invisible)"));
    kind->setCurrentIndex(wall.divider ? 2 : wall.kind == WallKind::Exterior ? 0 : 1);
    kind->setToolTip(tr("A room divider is an invisible wall: it splits an open space into rooms for their names, areas and "
                        "finishes, and is never framed, priced or shown in 3D or elevations."));
    m_layout->addRow(tr("Type"), kind);
    connect(kind, &QComboBox::currentIndexChanged, this, [this, each, id](int index) {
        edit(index == 2 ? tr("Make room divider") : tr("Change wall type"), [&](Project &p) {
            if (index == 2) {
                // A divider holds no doors or windows.
                for (const Opening &o : p.openingsOnWall(id))
                    p.removeOpening(o.id);
                Wall w = *p.wall(id);
                w.divider = true;
                w.kind = WallKind::Interior;
                w.thickness = 0;
                w.layer = p.dividerLayer();
                p.replaceWall(w);
                return;
            }
            const double t = index == 0 ? p.defaults.exteriorWallThickness : p.defaults.interiorWallThickness;
            const bool wasDivider = p.wall(id)->divider;
            each(p, [&](Wall &w) {
                if (w.divider) {
                    w.divider = false;
                    w.layer = p.wallLayer();
                    w.height = p.defaults.wallHeight;
                }
                w.kind = index == 0 ? WallKind::Exterior : WallKind::Interior;
            });
            // The new thickness grows or shrinks away from the face held in place (straight walls).
            if (p.wall(id)->curve || wasDivider)
                each(p, [&](Wall &w) { w.thickness = t; });
            else
                setWallThickness(p, id, t);
        });
    });
    if (wall.divider) {
        lengthField(tr("Length"), wall.length(), tr("Change divider length"), [id](Project &p, double len) {
            setWallLength(p, id, len);
        });
        auto *note = new QLabel(tr("An invisible wall: it splits the rooms on either side for their names, areas and finishes. "
                                   "It is dashed on the plan and is not framed, priced, or shown in 3D, elevations or sections. "
                                   "Hide the Room dividers layer to leave it off prints."),
                                m_form);
        note->setWordWrap(true);
        m_layout->addRow(note);
        return;
    }
    phaseField(wall.phase, true, [each](Project &p, Phase ph) { each(p, [&](Wall &w) { w.phase = ph; }); });

    if (curved) {
        showCurve(wall);
    } else {
        lengthField(tr("Length"), wall.length(), tr("Change wall length"), [id](Project &p, double len) {
            setWallLength(p, id, len);
        });
        // Its direction: type an angle to turn it about its start.
        auto *angle = new QDoubleSpinBox(m_form);
        angle->setRange(-360, 360);
        angle->setDecimals(1);
        angle->setSuffix(QStringLiteral("°"));
        angle->setValue(wallAngle(wall));
        angle->setToolTip(tr("The wall's direction, counter-clockwise from the right (0° runs right, 90° up). "
                             "Type an angle such as 45 to turn it about its start; walls joined at its end follow."));
        m_layout->addRow(tr("Angle"), angle);
        connect(angle, &QDoubleSpinBox::editingFinished, this, [this, id, angle] {
            const Wall *w = m_doc->project().wall(id);
            if (!w || std::abs(angle->value() - wallAngle(*w)) < 0.05)
                return;
            edit(tr("Turn wall to %1°").arg(angle->value()), [&](Project &p) { setWallAngle(p, id, angle->value()); });
        });
    }
    lengthField(tr("Thickness"), wall.thickness, tr("Change wall thickness"), [each, id](Project &p, double t) {
        if (p.wall(id)->curve)
            each(p, [&](Wall &w) { w.thickness = t; });
        else
            setWallThickness(p, id, t);
    });
    {
        // Which face stays put when the thickness or type changes, named by
        // what is on that side: a room, or inside and outside.
        const Project &proj = m_doc->project();
        QString names[2];
        const double len = wall.length();
        for (int k = 0; k < 2 && len >= 1; ++k) {
            const Vec2 n = ((wall.end - wall.start) * (1.0 / len)).perpendicular() * (k == 0 ? 1.0 : -1.0);
            const Vec2 at = (wall.start + wall.end) * 0.5 + n * (wall.thickness / 2 + 100);
            const Room *room = nullptr;
            for (const Room &r : proj.rooms())
                if (r.level == wall.level && containsPoint(r.boundary, at)) {
                    room = &r;
                    break;
                }
            if (wall.kind == WallKind::Exterior)
                names[k] = room ? tr("Inside face") : tr("Outside face");
            else if (room)
                names[k] = tr("%1 side face").arg(room->name.isEmpty() ? tr("Room") : room->name);
            else
                names[k] = std::abs(n.x) > std::abs(n.y) ? (n.x > 0 ? tr("Right face") : tr("Left face"))
                                                          : (n.y > 0 ? tr("Top face") : tr("Bottom face"));
        }
        if (names[0] == names[1] && !names[0].isEmpty()) {
            names[0] += tr(" (left)");
            names[1] += tr(" (right)");
        }
        auto *hold = new QComboBox(m_form);
        hold->addItem(tr("Centre line"), int(WallFace::Centre));
        hold->addItem(names[0], int(WallFace::Left));
        hold->addItem(names[1], int(WallFace::Right));
        hold->setCurrentIndex(hold->findData(int(wall.hold)));
        hold->setToolTip(tr("The line that stays where it is when the thickness or wall type changes: the centre, or one face. "
                            "Hold the inside face of an exterior wall to keep room sizes when going from 2x4 to 2x6."));
        m_layout->addRow(tr("Keep in place"), hold);
        connect(hold, &QComboBox::activated, this, [this, id, hold](int index) {
            const WallFace f = WallFace(hold->itemData(index).toInt());
            edit(tr("Keep wall face in place"), [&](Project &p) {
                Wall w = *p.wall(id);
                w.hold = f;
                p.replaceWall(w);
            });
        });
    }
    lengthField(tr("Height"), wall.height, tr("Change wall height"), [each](Project &p, double h) {
        each(p, [&](Wall &w) { w.height = h; });
    });

    const auto openings = m_doc->project().openingsOnWall(id);
    m_layout->addRow(tr("Openings"), new QLabel(openings.empty() ? tr("None") : QString::number(openings.size()), m_form));

    if (wall.kind == WallKind::Exterior) {
        auto *role = new QComboBox(m_form);
        role->addItem(tr("Automatic (the roof's style)"), int(RoofRole::Auto));
        role->addItem(tr("Gable end"), int(RoofRole::Gable));
        role->addItem(tr("Hip: roof slopes up from this wall"), int(RoofRole::Hip));
        role->addItem(tr("High side of a shed roof"), int(RoofRole::HighShed));
        role->addItem(tr("Low side (eave) of a shed roof"), int(RoofRole::LowShed));
        role->setCurrentIndex(role->findData(int(wall.roofRole)));
        role->setToolTip(tr("What the roof does at this wall. Gable: the ridge runs toward it and the wall goes up to the roof. "
                            "Hip: the roof slopes up from it, even on a gable roof. High or low shed: the whole roof becomes "
                            "one slope, high over this wall or with its eave here."));
        m_layout->addRow(tr("Roof here"), role);
        connect(role, &QComboBox::activated, this, [this, id, role](int index) {
            const RoofRole next = RoofRole(role->itemData(index).toInt());
            edit(tr("Roof at this wall: %1").arg(role->itemText(index).toLower()), [&](Project &p) {
                Wall w = *p.wall(id);
                w.roofRole = next;
                p.replaceWall(w);
                // One shed direction at a time: a new shed wall replaces any other.
                if (next == RoofRole::HighShed || next == RoofRole::LowShed)
                    for (Wall o : std::vector<Wall>(p.walls().begin(), p.walls().end()))
                        if (o.id != id && o.level == w.level && (o.roofRole == RoofRole::HighShed || o.roofRole == RoofRole::LowShed)) {
                            o.roofRole = RoofRole::Auto;
                            p.replaceWall(o);
                        }
            });
        });
        // Its own pitch, for a roof with mixed pitches (hip and sloped sides).
        auto *pitch = new QDoubleSpinBox(m_form);
        pitch->setRange(0, 24);
        pitch->setDecimals(1);
        pitch->setSingleStep(0.5);
        pitch->setSpecialValueText(tr("Roof's pitch"));
        pitch->setSuffix(tr(" in 12"));
        pitch->setValue(wall.roofPitch);
        pitch->setToolTip(tr("The pitch of the roof plane that rises from this wall. Leave it at the roof's pitch "
                             "unless this side should be steeper or shallower (a porch side, a steep front)."));
        m_layout->addRow(tr("Roof pitch here"), pitch);
        connect(pitch, &QDoubleSpinBox::editingFinished, this, [this, id, pitch] {
            const double v = pitch->value();
            if (std::abs(v - m_doc->project().wall(id)->roofPitch) < 1e-9)
                return;
            edit(tr("Roof pitch at this wall"), [&](Project &p) {
                Wall w = *p.wall(id);
                w.roofPitch = v;
                p.replaceWall(w);
            });
        });
    }

    // Each inside face: its own paint (an accent wall), or boards or tile.
    const Project &proj = m_doc->project();
    const auto system = proj.unitSystem;
    const double len = wall.length();
    if (len < 1)
        return;
    const Vec2 dir = (wall.end - wall.start) * (1.0 / len);
    for (int k = 0; k < 2; ++k) {
        const Vec2 n = dir.perpendicular() * (k == 0 ? 1.0 : -1.0);
        const Vec2 at = (wall.start + wall.end) * 0.5 + n * (wall.thickness / 2 + 100);
        const Room *room = nullptr;
        for (const Room &r : proj.rooms())
            if (r.level == wall.level && containsPoint(r.boundary, at)) {
                room = &r;
                break;
            }
        if (!room && wall.kind == WallKind::Exterior)
            continue;  // the outside face takes the siding
        const QString sideName = room ? tr("%1 side").arg(room->name.isEmpty() ? tr("Room") : room->name)
                                      : (k == 0 ? tr("Left side") : tr("Right side"));
        const WallSide sd = wall.sides[k];
        const unsigned roomPaint = room ? room->wallColor : Room{}.wallColor;
        m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(sideName.toHtmlEscaped()), m_form));
        auto setSide = [this, id, k](const QString &what, std::function<void(WallSide &)> change) {
            edit(what, [&](Project &p) {
                for (Id f : wallAndCurve(p, id)) {  // a curved wall: all of it
                    Wall w = *p.wall(f);
                    change(w.sides[k]);
                    p.replaceWall(w);
                }
            });
        };

        std::vector<ColorChoice> paints{{tr("Same as the room"), 0}};
        for (const ColorChoice &c : wallPaintColors())
            paints.push_back(c);
        QComboBox *paint = colourChooser(m_form, paints, sd.color, roomPaint);
        paint->setToolTip(tr("Paint just this side of this wall, such as an accent wall. You can also right-click it in 3D."));
        m_layout->addRow(tr("Paint"), paint);
        connect(paint, &QComboBox::currentIndexChanged, this, [this, id, k, paint, setSide](int index) {
            const QVariant v = paint->itemData(index);
            if (!v.isValid() || v.toUInt() == m_doc->project().wall(id)->sides[k].color)
                return;
            const unsigned rgb = v.toUInt();
            setSide(tr("Paint wall"), [rgb](WallSide &s) { s.color = rgb; });
        });

        auto *finish = new QComboBox(m_form);
        for (WallFinish f : {WallFinish::Paint, WallFinish::Shiplap, WallFinish::Beadboard, WallFinish::BoardAndBatten, WallFinish::Tile}) {
            finish->addItem(f == WallFinish::Paint ? tr("Paint only") : wallFinishName(f), int(f));
            if (f == sd.finish)
                finish->setCurrentIndex(finish->count() - 1);
        }
        m_layout->addRow(tr("Finish"), finish);
        connect(finish, &QComboBox::activated, this, [this, id, k, finish, setSide](int index) {
            const auto f = WallFinish(finish->itemData(index).toInt());
            if (f == m_doc->project().wall(id)->sides[k].finish)
                return;
            setSide(tr("Change wall finish"), [f](WallSide &s) {
                // Boards usually go up as a wainscot; tile and shiplap often go full height.
                if (s.finish == WallFinish::Paint)
                    s.finishHeight = (f == WallFinish::Beadboard || f == WallFinish::BoardAndBatten) ? units::inches(36) : 0;
                s.finish = f;
            });
        });
        if (sd.finish != WallFinish::Paint) {
            auto *height = new QLineEdit(sd.finishHeight > 0 ? units::formatLength(sd.finishHeight, system) : QString(), m_form);
            height->setPlaceholderText(tr("full height"));
            height->setToolTip(tr("How high the %1 goes, such as 36\" or 4' for a wainscot with paint above. Clear it for the full height.")
                                   .arg(wallFinishName(sd.finish).toLower()));
            m_layout->addRow(tr("Up to"), height);
            connect(height, &QLineEdit::editingFinished, this, [this, id, k, height, system, setSide] {
                const QString text = height->text().trimmed();
                double v = 0;
                if (!text.isEmpty()) {
                    const auto parsed = units::parseLength(text, system);
                    if (!parsed)
                        return;
                    v = std::clamp(*parsed, units::inches(6), units::feet(20));
                }
                if (std::abs(v - m_doc->project().wall(id)->sides[k].finishHeight) < 0.5)
                    return;
                setSide(tr("Change wainscot height"), [v](WallSide &s) { s.finishHeight = v; });
            });
            std::vector<ColorChoice> boards{{sd.finish == WallFinish::Tile ? tr("White tile") : tr("White"), 0}};
            for (const ColorChoice &c : wallPaintColors())
                boards.push_back(c);
            QComboBox *boardColour = colourChooser(m_form, boards, sd.finishColor, wallFinishColor(WallSide{0, sd.finish, 0, 0}));
            m_layout->addRow(sd.finish == WallFinish::Tile ? tr("Tile colour") : tr("Board colour"), boardColour);
            connect(boardColour, &QComboBox::currentIndexChanged, this, [this, id, k, boardColour, setSide](int index) {
                const QVariant v = boardColour->itemData(index);
                if (!v.isValid() || v.toUInt() == m_doc->project().wall(id)->sides[k].finishColor)
                    return;
                const unsigned rgb = v.toUInt();
                setSide(tr("Change finish colour"), [rgb](WallSide &s) { s.finishColor = rgb; });
            });
        }
    }
}

void PropertiesPanel::showRoom(const Room &room)
{
    const Id id = room.id;
    const auto system = m_doc->project().unitSystem;
    m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Room")), m_form));
    phaseField(room.phase, false, [id = room.id](Project &p, Phase ph) {
        Room r = *p.room(id);
        r.phase = ph;
        p.replaceRoom(r);
    });

    auto *name = new QLineEdit(room.name, m_form);
    m_layout->addRow(tr("Name"), name);
    connect(name, &QLineEdit::editingFinished, this, [this, id, name] {
        const QString text = name->text().trimmed();
        if (text.isEmpty() || text == m_doc->project().room(id)->name)
            return;
        edit(tr("Rename room"), [&](Project &p) {
            Room r = *p.room(id);
            r.name = text;
            // A room still on the starting floor gets the usual one for its name: tile in a bath, carpet in a bedroom.
            if (r.floor == FloorFinish::VinylPlank)
                if (const auto usual = usualFloorFor(text))
                    r.floor = *usual;
            p.replaceRoom(r);
        });
    });

    // Room type: drives the usual floor and, for garages and porches, a slab below the house floor.
    auto *type = new QComboBox(m_form);
    const RoomType current = roomTypeOf(room);
    for (int i = 1; i <= int(kLastRoomType); ++i) {
        type->addItem(roomTypeName(RoomType(i)), i);
        if (RoomType(i) == current)
            type->setCurrentIndex(type->count() - 1);
    }
    type->setToolTip(tr("Sets the usual floor for the room. Garages and porches sit on a concrete slab below the house floor."));
    m_layout->addRow(tr("Type"), type);
    connect(type, &QComboBox::activated, this, [this, id, type](int index) {
        const auto t = RoomType(type->itemData(index).toInt());
        if (t == roomTypeOf(*m_doc->project().room(id)) && m_doc->project().room(id)->type != RoomType::Unset)
            return;
        edit(tr("Change room type"), [&](Project &p) {
            Room r = *p.room(id);
            r.type = t;
            r.floor = usualFloorForType(t);
            if (r.name.trimmed().isEmpty())
                r.name = roomTypeName(t).section(QLatin1Char(' '), 0, 0);
            p.replaceRoom(r);
        });
    });

    auto *label = new QCheckBox(tr("Show label on plan"), m_form);
    label->setChecked(room.showLabel);
    m_layout->addRow(QString(), label);
    connect(label, &QCheckBox::toggled, this, [this, id](bool on) {
        edit(on ? tr("Show room label") : tr("Hide room label"), [&](Project &p) {
            Room r = *p.room(id);
            r.showLabel = on;
            p.replaceRoom(r);
        });
    });

    if (room.level == foundationLevel(m_doc->project())) {
        auto *base = new QComboBox(m_form);
        base->addItem(tr("Automatic (slab for garages and porches)"), int(RoomFloor::Auto));
        base->addItem(tr("House floor"), int(RoomFloor::House));
        base->addItem(tr("Concrete slab, stepped down"), int(RoomFloor::Slab));
        base->setCurrentIndex(base->findData(int(room.floorKind)));
        base->setToolTip(tr("A garage usually has a concrete slab below the house floor. Choose House floor for hung joists or "
                            "a framed floor level with the rest of the house."));
        m_layout->addRow(tr("Built on"), base);
        connect(base, &QComboBox::activated, this, [this, id, base](int index) {
            const auto k = RoomFloor(base->itemData(index).toInt());
            if (k == m_doc->project().room(id)->floorKind)
                return;
            edit(tr("Change room floor"), [&](Project &p) {
                Room r = *p.room(id);
                r.floorKind = k;
                p.replaceRoom(r);
            });
        });
        if (roomOnSlab(m_doc->project(), room)) {
            const double drop = roomStepDown(m_doc->project(), room);
            auto *step = new QLineEdit(units::formatLength(drop, system), m_form);
            step->setToolTip(tr("How far the slab is below the house floor, such as 6\" or 2' 4\". Clear it for the usual step."));
            m_layout->addRow(tr("Step down"), step);
            connect(step, &QLineEdit::editingFinished, this, [this, id, step, system] {
                const QString text = step->text().trimmed();
                double value = -1;
                if (!text.isEmpty()) {
                    const auto parsed = units::parseLength(text, system);
                    if (!parsed)
                        return;
                    value = std::clamp(*parsed, 0.0, units::feet(6));
                }
                if (std::abs(value - m_doc->project().room(id)->stepDown) < 0.5)
                    return;
                edit(tr("Change step down"), [&](Project &p) {
                    Room r = *p.room(id);
                    r.stepDown = value;
                    p.replaceRoom(r);
                });
            });
        }
    }

    auto *floor = new QComboBox(m_form);
    for (FloorFinish k : {FloorFinish::VinylPlank, FloorFinish::Hardwood, FloorFinish::Laminate, FloorFinish::Carpet,
                          FloorFinish::Tile, FloorFinish::Concrete}) {
        floor->addItem(floorFinishName(k), int(k));
        if (k == room.floor)
            floor->setCurrentIndex(floor->count() - 1);
    }
    m_layout->addRow(tr("Floor"), floor);
    connect(floor, &QComboBox::activated, this, [this, id, floor](int index) {
        const auto kind = FloorFinish(floor->itemData(index).toInt());
        if (kind == m_doc->project().room(id)->floor)
            return;
        edit(tr("Change floor"), [&](Project &p) {
            Room r = *p.room(id);
            r.floor = kind;
            p.replaceRoom(r);
        });
    });
    QComboBox *paint = colourChooser(m_form, wallPaintColors(), room.wallColor);
    m_layout->addRow(tr("Wall paint"), paint);
    connect(paint, &QComboBox::currentIndexChanged, this, [this, id, paint](int index) {
        const QVariant v = paint->itemData(index);
        if (!v.isValid() || v.toUInt() == m_doc->project().room(id)->wallColor)
            return;
        const unsigned rgb = v.toUInt();
        edit(tr("Change wall paint"), [&](Project &p) {
            Room r = *p.room(id);
            r.wallColor = rgb;
            p.replaceRoom(r);
        });
    });

    // Floor colour: the finish's own, or any colour (also set by right-clicking the floor in 3D).
    const std::vector<ColorChoice> floorChoices = {{tr("Usual for this floor"), 0}};
    QComboBox *floorColour = colourChooser(m_form, floorChoices, room.floorColor, floorFinishColor(room.floor));
    m_layout->addRow(tr("Floor colour"), floorColour);
    connect(floorColour, &QComboBox::currentIndexChanged, this, [this, id, floorColour](int index) {
        const QVariant v = floorColour->itemData(index);
        if (!v.isValid() || v.toUInt() == m_doc->project().room(id)->floorColor)
            return;
        const unsigned rgb = v.toUInt();
        edit(tr("Change floor colour"), [&](Project &p) {
            Room r = *p.room(id);
            r.floorColor = rgb;
            p.replaceRoom(r);
        });
    });

    // Ceiling: flat, vaulted or tray, with its heights.
    auto *ceiling = new QComboBox(m_form);
    for (CeilingKind k : {CeilingKind::Flat, CeilingKind::Vaulted, CeilingKind::Tray, CeilingKind::Coffered}) {
        ceiling->addItem(ceilingKindName(k), int(k));
        if (k == room.ceiling)
            ceiling->setCurrentIndex(ceiling->count() - 1);
    }
    ceiling->setToolTip(tr("Vaulted ceilings slope up from two sides to a ridge down the room; a tray ceiling has a raised centre with a step around it; "
                           "a coffered ceiling has a grid of beams dropped below it."));
    m_layout->addRow(tr("Ceiling"), ceiling);
    connect(ceiling, &QComboBox::activated, this, [this, id, ceiling](int index) {
        const auto kind = CeilingKind(ceiling->itemData(index).toInt());
        if (kind == m_doc->project().room(id)->ceiling)
            return;
        edit(tr("Change ceiling"), [&](Project &p) {
            Room r = *p.room(id);
            r.ceiling = kind;
            p.replaceRoom(r);
        });
    });
    // A length box; empty means `emptyValue`.
    auto lengthRow = [&](const QString &label, double value, double emptyValue, const QString &placeholder,
                         const QString &tip, double lo, double hi, double Room::*field) {
        auto *e = new QLineEdit(value == emptyValue ? QString() : units::formatLength(value, system), m_form);
        e->setPlaceholderText(placeholder);
        e->setToolTip(tip);
        m_layout->addRow(label, e);
        connect(e, &QLineEdit::editingFinished, this, [this, id, e, system, emptyValue, lo, hi, field, label] {
            const QString text = e->text().trimmed();
            double v = emptyValue;
            if (!text.isEmpty()) {
                const auto parsed = units::parseLength(text, system);
                if (!parsed)
                    return;
                v = std::clamp(*parsed, lo, hi);
            }
            if (std::abs(v - m_doc->project().room(id)->*field) < 0.5)
                return;
            edit(tr("Change %1").arg(label.toLower()), [&](Project &p) {
                Room r = *p.room(id);
                r.*field = v;
                p.replaceRoom(r);
            });
        });
    };
    lengthRow(room.ceiling == CeilingKind::Flat ? tr("Ceiling height") : tr("Ceiling low edge"), room.ceilingHeight, 0,
              tr("wall top"), tr("Height above the floor, such as 9'. Clear it to follow the top of the walls."),
              units::feet(6), units::feet(40), &Room::ceilingHeight);
    if (room.ceiling == CeilingKind::Vaulted) {
        auto *pitch = new QComboBox(m_form);
        pitch->addItem(tr("Same as the roof"), 0.0);
        for (int r = 2; r <= 12; ++r) {
            pitch->addItem(QStringLiteral("%1/12").arg(r), double(r));
            if (std::abs(room.vaultPitch - r) < 0.01)
                pitch->setCurrentIndex(pitch->count() - 1);
        }
        pitch->setToolTip(tr("A scissor-truss vault is often 2 less than the roof, such as 4/12 under a 6/12 roof."));
        m_layout->addRow(tr("Vault pitch"), pitch);
        connect(pitch, &QComboBox::activated, this, [this, id, pitch](int index) {
            const double v = pitch->itemData(index).toDouble();
            if (std::abs(v - m_doc->project().room(id)->vaultPitch) < 0.01)
                return;
            edit(tr("Change vault pitch"), [&](Project &p) {
                Room r = *p.room(id);
                r.vaultPitch = v;
                p.replaceRoom(r);
            });
        });
    }
    if (room.ceiling == CeilingKind::Tray) {
        lengthRow(tr("Tray depth"), room.trayDepth, -1, QString(), tr("How far the centre rises above the edge, often 8\" to 12\"."),
                  units::inches(2), units::feet(4), &Room::trayDepth);
        lengthRow(tr("Tray inset"), room.trayInset, -1, QString(), tr("How wide the lower ring is, from the walls in to the step."),
                  units::inches(4), units::feet(6), &Room::trayInset);
    }
    {
        // Exposed beams under any ceiling but a coffered one, which is all beams.
        if (room.ceiling != CeilingKind::Coffered) {
            auto *beams = new QComboBox(m_form);
            beams->setObjectName(QStringLiteral("ceilingBeams"));
            for (CeilingBeams b : {CeilingBeams::None, CeilingBeams::Across, CeilingBeams::Along}) {
                beams->addItem(ceilingBeamsName(b), int(b));
                if (b == room.beams)
                    beams->setCurrentIndex(beams->count() - 1);
            }
            beams->setToolTip(tr("Wood box beams under the ceiling. On a vault: a ridge beam with beams down both slopes (across) or purlins (along)."));
            m_layout->addRow(tr("Beams"), beams);
            connect(beams, &QComboBox::activated, this, [this, id, beams](int index) {
                const auto b = CeilingBeams(beams->itemData(index).toInt());
                if (b == m_doc->project().room(id)->beams)
                    return;
                edit(tr("Change ceiling beams"), [&](Project &p) {
                    Room r = *p.room(id);
                    r.beams = b;
                    p.replaceRoom(r);
                });
            });
        }
        if (room.ceiling == CeilingKind::Coffered || room.beams != CeilingBeams::None) {
            lengthRow(tr("Beam spacing"), room.beamSpacing, -1, QString(), tr("Centre to centre; the beams are spread evenly at about this spacing."),
                      units::inches(12), units::feet(12), &Room::beamSpacing);
            lengthRow(tr("Beam depth"), room.beamDepth, -1, QString(), tr("How far the beams hang below the ceiling."), units::inches(2),
                      units::inches(24), &Room::beamDepth);
            lengthRow(tr("Beam width"), room.beamWidth, -1, QString(), QString(), units::inches(2), units::inches(16), &Room::beamWidth);
        }
    }
    if (const QString note = ceilingNote(m_doc->project(), room); !note.isEmpty())
        m_layout->addRow(QString(), new QLabel(note, m_form));

    if (roomTypeOf(room) == RoomType::Closet) {
        // Shelving and rods fitted to the closet's inside walls (see builtins.h).
        auto *row = new QWidget(m_form);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        auto *style = new QComboBox(row);
        style->setObjectName(QStringLiteral("closetStyle"));
        for (ClosetStyle st : {ClosetStyle::Auto, ClosetStyle::ReachIn, ClosetStyle::WalkIn})
            style->addItem(closetStyleName(st), int(st));
        auto *fit = new QPushButton(tr("Fit shelving"), row);
        fit->setObjectName(QStringLiteral("fitClosetShelving"));
        fit->setToolTip(tr("Puts a shelf and rod on the walls, sized to the closet: one run across the back of a reach-in, "
                           "or every wall but the door's in a walk-in, with a double-hang side. Replaces the shelving there."));
        h->addWidget(style, 1);
        h->addWidget(fit);
        m_layout->addRow(tr("Closet"), row);
        connect(fit, &QPushButton::clicked, this, [this, id, style] {
            const auto st = ClosetStyle(style->currentData().toInt());
            edit(tr("Fit closet shelving"), [&](Project &p) { refitClosetShelving(p, id, st); });
        });
    }

    {
        // Wall height for this room alone: a tall great room with 9' elsewhere, the plates step.
        auto *plate = new QLineEdit(room.plateHeight > 0 ? units::formatLength(room.plateHeight, system) : QString(), m_form);
        plate->setPlaceholderText(tr("usual, %1").arg(units::formatLength(usualWallHeight(m_doc->project(), room.level), system)));
        plate->setToolTip(tr("Walls around this room are raised (or lowered) to this height; a wall shared with a taller room "
                             "stays tall, and long walls are split where the room ends so the top plates step. Clear it for the usual height."));
        m_layout->addRow(tr("Wall height"), plate);
        connect(plate, &QLineEdit::editingFinished, this, [this, id, plate, system] {
            const QString text = plate->text().trimmed();
            double v = 0;
            if (!text.isEmpty()) {
                const auto parsed = units::parseLength(text, system);
                if (!parsed)
                    return;
                v = std::clamp(*parsed, units::feet(6), units::feet(30));
            }
            if (std::abs(v - m_doc->project().room(id)->plateHeight) < 0.5)
                return;
            edit(tr("Change room wall height"), [&](Project &p) { setRoomPlateHeight(p, id, v); });
        });
    }
    m_layout->addRow(tr("Floor area"), new QLabel(units::formatArea(room.area(), system), m_form));
    double perimeter = 0.0;
    for (size_t i = 0; i < room.boundary.size(); ++i)
        perimeter += distance(room.boundary[i], room.boundary[(i + 1) % room.boundary.size()]);
    m_layout->addRow(tr("Perimeter"), new QLabel(units::formatLength(perimeter, system), m_form));
    m_layout->addRow(tr("Corners"), new QLabel(QString::number(room.boundary.size()), m_form));
}

void PropertiesPanel::showStair(const Stair &stair)
{
    const Id id = stair.id;
    const auto system = m_doc->project().unitSystem;
    m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Stairs")), m_form));

    auto *shape = new QComboBox(m_form);
    for (int i = 0; i <= int(kLastStairShape); ++i)
        shape->addItem(shapeName(StairShape(i)));
    shape->setCurrentIndex(int(stair.shape));
    m_layout->addRow(tr("Shape"), shape);
    connect(shape, &QComboBox::currentIndexChanged, this, [this, id](int index) {
        edit(tr("Change stair shape"), [&](Project &p) {
            Stair s = *p.stair(id);
            s.shape = StairShape(index);
            p.replaceStair(s);
        });
    });

    lengthField(tr("Width"), stair.width, tr("Change stair width"), [id](Project &p, double v) {
        Stair s = *p.stair(id);
        s.width = v;
        p.replaceStair(s);
    }, units::inches(24));

    auto *turn = new QPushButton(tr("Turn 90°"), m_form);
    turn->setToolTip(tr("Turn the stairs a quarter turn about the bottom step"));
    m_layout->addRow(tr("Direction"), turn);
    connect(turn, &QPushButton::clicked, this, [this, id] {
        edit(tr("Turn stairs"), [&](Project &p) {
            Stair s = *p.stair(id);
            s.direction = s.direction.perpendicular() * -1.0;  // clockwise
            p.replaceStair(s);
        });
    });

    const StairLayout layout = layoutStair(m_doc->project(), stair);
    m_layout->addRow(tr("Floor to floor"), new QLabel(units::formatLength(layout.rise, system), m_form));
    m_layout->addRow(tr("Risers"), new QLabel(tr("%1 of %2").arg(layout.risers).arg(units::formatLength(layout.riser, system, 8)), m_form));
    m_layout->addRow(tr("Treads"), new QLabel(tr("%1 of %2").arg(layout.risers - 1).arg(units::formatLength(layout.tread, system)), m_form));
    auto *note = new QLabel(tr("Risers stay at or under 7 3/4\" and treads at 10 1/2\", inside the usual residential code limits. Check your local code."), m_form);
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral("color: palette(mid);"));
    m_layout->addRow(note);
}

void PropertiesPanel::showOpening(const Opening &opening)
{
    const Id id = opening.id;
    const bool door = opening.kind == OpeningKind::Door;
    m_layout->addRow(new QLabel(QStringLiteral("<b>%1</b>").arg(door ? tr("Door") : tr("Window")), m_form));
    {
        auto *centre = new QPushButton(tr("Center between walls"), m_form);
        centre->setToolTip(tr("Slide it to the middle of its wall, between the walls on either side (Ctrl+Shift+C)"));
        m_layout->addRow(tr("Position"), centre);
        connect(centre, &QPushButton::clicked, this, [this, id] {
            edit(tr("Center between walls"), [&](Project &p) { centreBetweenWalls(p, id); });
        });
    }
    phaseField(opening.phase, true, [id](Project &p, Phase ph) {
        Opening o = *p.opening(id);
        o.phase = ph;
        p.replaceOpening(o);
    });

    auto *style = new QComboBox(m_form);
    if (door) {
        for (DoorStyle st : doorStyleOrder())
            style->addItem(doorStyleName(st), int(st));
        style->setCurrentIndex(style->findData(int(opening.doorStyle)));
    } else {
        for (WindowStyle st : windowStyleOrder())
            style->addItem(windowStyleName(st), int(st));
        style->setCurrentIndex(style->findData(int(opening.windowStyle)));
    }
    m_layout->addRow(tr("Style"), style);
    connect(style, &QComboBox::currentIndexChanged, this, [this, id, door, style](int index) {
        const int value = style->itemData(index).toInt();
        edit(door ? tr("Change door style") : tr("Change window style"), [&](Project &p) {
            Opening o = *p.opening(id);
            // If the width was the usual one for the old style, switch to the usual one for the new style.
            if (door) {
                hewn::setDoorStyle(o, DoorStyle(value), p.defaults);
            } else {
                if (std::abs(o.width - typicalWidth(o.windowStyle)) < 1.0)
                    o.width = typicalWidth(WindowStyle(value));
                o.windowStyle = WindowStyle(value);
                // A round window starts out round.
                if (o.windowStyle == WindowStyle::Round && std::abs(o.height - o.width) > 1.0) {
                    const double head = o.sill + o.height;
                    o.height = o.width;
                    o.sill = std::max(0.0, head - o.height);
                }
            }
            p.replaceOpening(o);
        });
    });

    // How it looks: the leaf's design, or the garage door's.
    auto enumCombo = [this, id](const QString &label, int count, int current, auto nameOf, const QString &undo, auto apply,
                                const QString &tip = {}) {
        auto *box = new QComboBox(m_form);
        for (int i = 0; i < count; ++i)
            box->addItem(nameOf(i));
        box->setCurrentIndex(current);
        if (!tip.isEmpty())
            box->setToolTip(tip);
        m_layout->addRow(label, box);
        connect(box, &QComboBox::currentIndexChanged, this, [this, id, undo, apply](int index) {
            edit(undo, [&](Project &p) {
                Opening o = *p.opening(id);
                apply(o, index);
                p.replaceOpening(o);
            });
        });
        return box;
    };
    if (door && opening.doorStyle == DoorStyle::Garage) {
        enumCombo(tr("Look"), int(kLastGarageDesign) + 1, int(opening.garageDesign),
                  [](int i) { return garageDesignName(GarageDesign(i)); }, tr("Change garage door look"),
                  [](Opening &o, int i) { o.garageDesign = GarageDesign(i); }, tr("Panels, glass and trim on the outside of the door"));
    } else if (door && !isDoorless(opening.doorStyle) && !isPatioDoor(opening.doorStyle)) {
        enumCombo(tr("Design"), int(kLastDoorDesign) + 1, int(opening.doorDesign),
                  [](int i) { return doorDesignName(DoorDesign(i)); }, tr("Change door design"),
                  [](Opening &o, int i) { o.doorDesign = DoorDesign(i); }, tr("Panels, glass, louvers or planks on the door leaf"));
    }

    if (door && opening.doorStyle == DoorStyle::Niche) {
        auto *flip = new QPushButton(tr("Open to the other side"), m_form);
        flip->setToolTip(tr("Which face of the wall the niche is recessed into"));
        m_layout->addRow(tr("Recessed"), flip);
        connect(flip, &QPushButton::clicked, this, [this, id] {
            edit(tr("Flip niche"), [&](Project &p) {
                Opening o = *p.opening(id);
                o.swingFlipped = !o.swingFlipped;
                p.replaceOpening(o);
            });
        });
    }
    const bool handed = door && (opening.doorStyle == DoorStyle::Hinged || opening.doorStyle == DoorStyle::Dutch ||
                                 opening.doorStyle == DoorStyle::EntrySidelights || opening.doorStyle == DoorStyle::Barn ||
                                 opening.doorStyle == DoorStyle::FoldingPatio);
    if (door && (isSwingDoor(opening.doorStyle) || opening.doorStyle == DoorStyle::Bifold || isBarnDoor(opening.doorStyle) ||
                 opening.doorStyle == DoorStyle::FoldingPatio)) {
        auto *flips = new QWidget(m_form);
        auto *row = new QHBoxLayout(flips);
        row->setContentsMargins(0, 0, 0, 0);
        const bool slides = isBarnDoor(opening.doorStyle);
        auto *swingButton = new QPushButton(slides ? tr("Other face") : tr("Flip swing"), flips);
        swingButton->setToolTip(slides ? tr("Hang it on the other face of the wall") : tr("Open into the other room"));
        row->addWidget(swingButton);
        connect(swingButton, &QPushButton::clicked, this, [this, id] {
            edit(tr("Flip door swing"), [&](Project &p) {
                Opening o = *p.opening(id);
                o.swingFlipped = !o.swingFlipped;
                p.replaceOpening(o);
            });
        });
        if (handed) {
            auto *hingeButton = new QPushButton(slides ? tr("Slide other way") : tr("Flip hinge"), flips);
            hingeButton->setToolTip(slides ? tr("Roll the door open toward the other end of the wall")
                                           : tr("Put the hinges on the other side of the door"));
            row->addWidget(hingeButton);
            connect(hingeButton, &QPushButton::clicked, this, [this, id] {
                edit(tr("Flip door hinge"), [&](Project &p) {
                    Opening o = *p.opening(id);
                    o.hingeAtEnd = !o.hingeAtEnd;
                    p.replaceOpening(o);
                });
            });
        }
        m_layout->addRow(tr("Opens"), flips);
    }

    {
        // Standard sizes for this style, or a typed one (3050, 3068, 16x7, 36 x 80).
        auto *size = new QComboBox(m_form);
        size->setObjectName(QStringLiteral("openingSize"));
        size->setToolTip(tr("Pick a standard size or type one (3050, 3068, 16x7, 36 x 80) and press Return. "
                            "The centre stays put; a window keeps its head height."));
        size->setEditable(true);
        size->setInsertPolicy(QComboBox::NoInsert);
        const auto sizes = standardSizes(sizeFamily(opening));
        int at = -1;
        for (size_t k = 0; k < sizes.size(); ++k) {
            size->addItem(sizes[k].label);
            if (std::abs(sizes[k].width - opening.width) < 1 && std::abs(sizes[k].height - opening.height) < 1)
                at = int(k);
        }
        size->setCurrentIndex(at);
        if (at < 0)
            size->setEditText(sizeName(opening.width, opening.height, usesSizeCode(sizeFamily(opening))));
        m_layout->addRow(tr("Size"), size);
        auto apply = [this, id, door](double w, double h) {
            // Later: the change rebuilds this panel, and with it this box.
            QMetaObject::invokeMethod(this, [this, id, door, w, h] {
                edit(door ? tr("Change door size") : tr("Change window size"), [&](Project &p) {
                    Opening o = *p.opening(id);
                    setOpeningSize(o, w, h);
                    p.replaceOpening(o);
                });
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
    }
    lengthField(tr("Width"), opening.width, door ? tr("Change door width") : tr("Change window width"),
                [id](Project &p, double v) {
                    Opening o = *p.opening(id);
                    o.width = v;
                    p.replaceOpening(o);
                });
    lengthField(tr("Height"), opening.height, door ? tr("Change door height") : tr("Change window height"),
                [id](Project &p, double v) {
                    Opening o = *p.opening(id);
                    o.height = v;
                    p.replaceOpening(o);
                });
    if (!door || opening.doorStyle == DoorStyle::PassThrough || opening.doorStyle == DoorStyle::Niche)
        lengthField(tr("Sill height"), opening.sill, tr("Change sill height"),
                    [id](Project &p, double v) {
                        Opening o = *p.opening(id);
                        o.sill = v;
                        p.replaceOpening(o);
                    },
                    0.0);
    if (!door || (doorHasGlass(opening) && opening.doorStyle != DoorStyle::Garage)) {
        auto *grids = new QCheckBox(tr("Grilles dividing the glass"), m_form);
        grids->setChecked(opening.grids);
        m_layout->addRow(tr("Grids"), grids);
        connect(grids, &QCheckBox::toggled, this, [this, id, door](bool on) {
            edit(on ? (door ? tr("Add door grids") : tr("Add window grids")) : (door ? tr("Remove door grids") : tr("Remove window grids")),
                 [&](Project &p) {
                     Opening o = *p.opening(id);
                     o.grids = on;
                     p.replaceOpening(o);
                 });
        });
        if (opening.grids)
            enumCombo(tr("Grid pattern"), int(kLastGridPattern) + 1, int(opening.gridPattern),
                      [](int i) { return gridPatternName(GridPattern(i)); }, tr("Change grid pattern"),
                      [](Opening &o, int i) { o.gridPattern = GridPattern(i); });
    }
    if (!(door && opening.doorStyle == DoorStyle::Niche))
        enumCombo(tr("Outside trim"), int(kLastCasingStyle) + 1, int(opening.casing),
                  [](int i) { return casingStyleName(CasingStyle(i)); }, tr("Change outside trim"),
                  [](Opening &o, int i) { o.casing = CasingStyle(i); }, tr("The casing around it on the outside of an exterior wall"));
    if (!door && opening.windowStyle != WindowStyle::ArchTop && opening.windowStyle != WindowStyle::Round)
        enumCombo(tr("Shutters"), int(kLastShutterStyle) + 1, int(opening.shutters),
                  [](int i) { return shutterStyleName(ShutterStyle(i)); }, tr("Change shutters"),
                  [](Opening &o, int i) { o.shutters = ShutterStyle(i); }, tr("Shutters each side, on the outside of an exterior wall"));
    if (!door) {
        // The same style and size on every window on this side of the house.
        for (HouseSide side : {HouseSide::Front, HouseSide::Back, HouseSide::Left, HouseSide::Right}) {
            const auto ids = windowsOnSide(m_doc->project(), side);
            if (ids.size() < 2 || std::find(ids.begin(), ids.end(), id) == ids.end())
                continue;
            auto *all = new QPushButton(tr("Use on all %n %1 window(s)", nullptr, int(ids.size())).arg(houseSideName(side).toLower()), m_form);
            all->setToolTip(tr("Gives every window on the %1 this style, grids and size, keeping each one's head height and centre.")
                                .arg(houseSideName(side).toLower()));
            m_layout->addRow(QString(), all);
            connect(all, &QPushButton::clicked, this, [this, id, side] {
                const Opening like = *m_doc->project().opening(id);
                edit(tr("Windows on the %1").arg(houseSideName(side).toLower()),
                     [&](Project &p) { applyWindowsToSide(p, side, like, true); });
            });
            break;
        }
    }
    {
        // Ordering: who supplies it and which product line, for the order list.
        const Project &pr = m_doc->project();
        const units::System system = pr.unitSystem;
        QStringList known;
        for (const Opening &o : pr.openings())
            if (!o.supplier.isEmpty() && !known.contains(o.supplier))
                known << o.supplier;
        for (const QString &s : {pr.info.windowSupplier, pr.info.doorSupplier})
            if (!s.isEmpty() && !known.contains(s))
                known << s;
        auto *supplier = new QComboBox(m_form);
        supplier->setEditable(true);
        supplier->addItems(known);
        supplier->setCurrentText(opening.supplier);
        supplier->lineEdit()->setPlaceholderText(door ? (pr.info.doorSupplier.isEmpty() ? tr("Project's door supplier") : pr.info.doorSupplier)
                                                      : (pr.info.windowSupplier.isEmpty() ? tr("Project's window supplier") : pr.info.windowSupplier));
        supplier->setToolTip(tr("Groups the window and door order by supplier. Empty: the supplier set in Project information"));
        m_layout->addRow(tr("Supplier"), supplier);
        connect(supplier->lineEdit(), &QLineEdit::editingFinished, this, [this, id, supplier] {
            const QString v = supplier->currentText().trimmed();
            if (const Opening *o = m_doc->project().opening(id); o && o->supplier != v)
                edit(tr("Change supplier"), [&](Project &p) {
                    Opening op = *p.opening(id);
                    op.supplier = v;
                    p.replaceOpening(op);
                });
        });
        auto *model = new QLineEdit(opening.model, m_form);
        model->setPlaceholderText(tr("Series or product, e.g. 400 Series"));
        m_layout->addRow(tr("Product"), model);
        connect(model, &QLineEdit::editingFinished, this, [this, id, model] {
            const QString v = model->text().trimmed();
            if (const Opening *o = m_doc->project().opening(id); o && o->model != v)
                edit(tr("Change product"), [&](Project &p) {
                    Opening op = *p.opening(id);
                    op.model = v;
                    p.replaceOpening(op);
                });
        });
        if (const QString hand = doorHanding(pr, opening); !hand.isEmpty()) {
            const Wall *w = pr.wall(opening.wallId);
            const auto ro = roughOpening(opening, w && w->kind == WallKind::Exterior);
            m_layout->addRow(tr("Order as"), new QLabel(tr("%1, rough opening %2 x %3").arg(hand, units::formatLength(ro.first, system), units::formatLength(ro.second, system)), m_form));
        } else {
            const Wall *w = pr.wall(opening.wallId);
            const auto ro = roughOpening(opening, w && w->kind == WallKind::Exterior);
            m_layout->addRow(tr("Rough opening"), new QLabel(QStringLiteral("%1 x %2").arg(units::formatLength(ro.first, system), units::formatLength(ro.second, system)), m_form));
        }
    }
    lengthField(tr("From corner"), opening.offset - opening.width / 2, door ? tr("Move door") : tr("Move window"),
                [id](Project &p, double v) {
                    Opening o = *p.opening(id);
                    o.offset = v + o.width / 2;
                    p.replaceOpening(o);
                },
                0.0);

    // Header: from the span table, or the user's choice of lumber, engineered lumber or steel.
    auto *header = new QComboBox(m_form);
    Opening autoCopy = opening;
    autoCopy.header.clear();
    header->addItem(tr("Automatic: %1").arg(headerFor(m_doc->project(), autoCopy)), QString());
    for (const HeaderOption &o : headerOptions())
        header->addItem(QString::fromLatin1(o.name), QString::fromLatin1(o.name));
    header->setCurrentIndex(std::max(0, header->findData(opening.header)));
    header->setToolTip(tr("The beam over the opening. Automatic sizes it for what it carries (roof, floors and walls above, "
                          "the snow load and lumber in Project Info); pick a bigger one, an LVL, glulam or steel beam when your engineer calls for it."));
    m_layout->addRow(tr("Header"), header);
    for (const SpanCheck &c : spanChecks(m_doc->project()))
        if (c.kind == SpanKind::Header && c.id == id) {
            auto *check = new QLabel(c.ok() ? tr("OK: spans %1 of %2").arg(units::formatLength(c.span, m_doc->project().unitSystem, 1), units::formatLength(c.allowed, m_doc->project().unitSystem, 1))
                                            : tr("Too small: spans %1, good for %2").arg(units::formatLength(c.span, m_doc->project().unitSystem, 1), units::formatLength(c.allowed, m_doc->project().unitSystem, 1)),
                                     m_form);
            check->setWordWrap(true);
            check->setToolTip(c.summary(m_doc->project().unitSystem) + (c.note.isEmpty() ? QString() : QStringLiteral(". ") + c.note));
            if (!c.ok())
                check->setStyleSheet(QStringLiteral("color: #dc2626; font-weight: 600;"));
            m_layout->addRow(tr("Span check"), check);
        }
    connect(header, &QComboBox::activated, this, [this, id, header](int index) {
        const QString choice = header->itemData(index).toString();
        if (choice == m_doc->project().opening(id)->header)
            return;
        edit(tr("Change header"), [&](Project &p) {
            Opening o = *p.opening(id);
            o.header = choice;
            p.replaceOpening(o);
        });
    });
}
