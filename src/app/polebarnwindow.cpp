#include "polebarnwindow.h"
#include "pdfexport.h"
#include "theme.h"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDate>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabBar>
#include <QTableWidget>
#include <QToolBar>
#include <QUndoCommand>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <cmath>

using namespace hewn;
using namespace hewn::barn;
using units::feet;
using units::inches;

// ---------------------------------------------------------------- LengthEdit

LengthEdit::LengthEdit(QWidget *parent) : QLineEdit(parent)
{
    setMaximumWidth(110);
    connect(this, &QLineEdit::editingFinished, this, [this] {
        const auto v = units::parseLength(text());
        if (!v || *v < 0) {
            setValue(m_value);
            return;
        }
        if (std::abs(*v - m_value) < 0.01) {
            setValue(m_value);
            return;
        }
        m_value = *v;
        setText(units::formatLength(m_value));
        emit committed(m_value);
    });
}

void LengthEdit::setValue(double mm)
{
    m_value = mm;
    setText(units::formatLength(mm));
}

// ---------------------------------------------------------------- BarnCanvas

BarnCanvas::BarnCanvas(QWidget *parent) : QWidget(parent)
{
    setMinimumSize(400, 300);
    setMouseTracking(false);
    setToolTip(tr("Scroll to zoom, drag to move, double-click to fit"));
}

void BarnCanvas::setBarn(const PoleBarn &barn)
{
    m_barn = barn;
    update();
}

void BarnCanvas::setDrawing(barnview::Drawing d)
{
    m_drawing = d;
    resetView();
}

void BarnCanvas::resetView()
{
    m_zoom = 1;
    m_pan = {};
    update();
}

void BarnCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const barnview::Style st = barnview::Style::screen();
    p.fillRect(rect(), st.paper);
    p.translate(rect().center() + m_pan);
    p.scale(m_zoom, m_zoom);
    p.translate(-rect().center());
    barnview::paintDrawing(p, QRectF(rect()).adjusted(16, 16, -16, -16), m_drawing, m_barn, st);
}

void BarnCanvas::wheelEvent(QWheelEvent *e)
{
    const double f = std::pow(1.0015, e->angleDelta().y());
    const QPointF c = rect().center();
    const QPointF at = e->position();
    // Keep the point under the mouse still.
    const QPointF model = (at - c - m_pan) / m_zoom;
    m_zoom = std::clamp(m_zoom * f, 0.2, 40.0);
    m_pan = at - c - model * m_zoom;
    update();
}

void BarnCanvas::mousePressEvent(QMouseEvent *e) { m_last = e->position(); }
void BarnCanvas::mouseMoveEvent(QMouseEvent *e)
{
    if (e->buttons()) {
        m_pan += e->position() - m_last;
        m_last = e->position();
        update();
    }
}
void BarnCanvas::mouseDoubleClickEvent(QMouseEvent *) { resetView(); }

// ---------------------------------------------------------------- Undo

namespace {
class BarnEdit : public QUndoCommand {
public:
    BarnEdit(PoleBarnWindow *w, PoleBarn before, PoleBarn after, const QString &text)
        : QUndoCommand(text), m_w(w), m_before(std::move(before)), m_after(std::move(after))
    {
    }
    void undo() override { m_w->setBarn(m_before); }
    void redo() override { m_w->setBarn(m_after); }

private:
    PoleBarnWindow *m_w;
    PoleBarn m_before, m_after;
};

const barnview::Drawing kDrawings[] = {barnview::Drawing::Plan, barnview::Drawing::Elevations, barnview::Drawing::WallFraming,
                                       barnview::Drawing::RoofFraming, barnview::Drawing::Section};
} // namespace

// ---------------------------------------------------------------- Window

PoleBarnWindow::PoleBarnWindow(QWidget *parent) : QMainWindow(parent), m_barn(defaultBarn())
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Pole Barn"));

    auto *split = new QSplitter(this);
    auto *scroll = new QScrollArea;
    scroll->setWidget(buildSettings());
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumWidth(340);
    split->addWidget(scroll);

    auto *right = new QWidget;
    auto *rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->setSpacing(0);
    m_tabs = new QTabBar;
    for (barnview::Drawing d : kDrawings)
        m_tabs->addTab(barnview::drawingTitle(d));
    m_tabs->addTab(tr("Materials"));
    rv->addWidget(m_tabs);
    m_stack = new QStackedWidget;
    m_canvas = new BarnCanvas;
    m_stack->addWidget(m_canvas);
    m_materials = new QTableWidget(0, 5);
    m_materials->setHorizontalHeaderLabels({tr("Section"), tr("Item"), tr("Qty"), tr("Unit"), tr("Note")});
    m_materials->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_materials->verticalHeader()->hide();
    m_materials->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_materials->setAlternatingRowColors(true);
    m_stack->addWidget(m_materials);
    rv->addWidget(m_stack, 1);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setSizes({360, 1000});
    setCentralWidget(split);

    connect(m_tabs, &QTabBar::currentChanged, this, [this](int i) {
        if (i < int(std::size(kDrawings))) {
            m_stack->setCurrentIndex(0);
            m_canvas->setDrawing(kDrawings[i]);
        } else {
            m_stack->setCurrentIndex(1);
        }
    });
    connect(&m_undo, &QUndoStack::cleanChanged, this, [this] { setWindowModified(!m_undo.isClean()); });

    buildMenus();
    setBarn(m_barn);
    resize(1360, 860);
}

QString PoleBarnWindow::displayName() const
{
    return m_path.isEmpty() ? m_barn.name : QFileInfo(m_path).completeBaseName();
}

void PoleBarnWindow::buildMenus()
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New pole barn"), QKeySequence::New, this, [] { (new PoleBarnWindow)->show(); });
    file->addAction(tr("&Open pole barn…"), QKeySequence::Open, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Open pole barn"),
                                                          QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
                                                          tr("HewnHome pole barn (*.hewnbarn)"));
        if (path.isEmpty())
            return;
        if (m_path.isEmpty() && m_undo.count() == 0) {
            openFile(path);
        } else {
            auto *w = new PoleBarnWindow;
            if (w->openFile(path))
                w->show();
            else
                w->deleteLater();
        }
    });
    file->addAction(tr("&Save"), QKeySequence::Save, this, [this] { save(); });
    file->addAction(tr("Save &as…"), QKeySequence::SaveAs, this, [this] { saveAs(); });
    file->addSeparator();
    QAction *pdf = file->addAction(tr("Export plan &set (PDF)…"), this, &PoleBarnWindow::exportPdfDialog);
    pdf->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_P));
    file->addAction(tr("Export &materials (CSV)…"), this, &PoleBarnWindow::exportCsv);
    file->addSeparator();
    file->addAction(tr("&Close"), QKeySequence::Close, this, &QWidget::close);

    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    QAction *undo = m_undo.createUndoAction(this, tr("&Undo"));
    undo->setShortcut(QKeySequence::Undo);
    QAction *redo = m_undo.createRedoAction(this, tr("&Redo"));
    redo->setShortcut(QKeySequence::Redo);
    edit->addAction(undo);
    edit->addAction(redo);

    QToolBar *bar = addToolBar(tr("Pole barn"));
    bar->setMovable(false);
    bar->addAction(undo);
    bar->addAction(redo);
    bar->addSeparator();
    bar->addAction(tr("Save"), this, [this] { save(); });
    bar->addAction(tr("Plan set PDF"), this, &PoleBarnWindow::exportPdfDialog);
    bar->addAction(tr("Materials CSV"), this, &PoleBarnWindow::exportCsv);
}

QWidget *PoleBarnWindow::buildSettings()
{
    auto *panel = new QWidget;
    auto *v = new QVBoxLayout(panel);
    v->setContentsMargins(10, 10, 10, 10);
    v->setSpacing(10);

    m_summary = new QLabel;
    m_summary->setWordWrap(true);
    QFont sf = m_summary->font();
    sf.setBold(true);
    m_summary->setFont(sf);
    v->addWidget(m_summary);

    auto group = [&](const QString &title) {
        auto *g = new QGroupBox(title);
        auto *f = new QFormLayout(g);
        f->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        v->addWidget(g);
        return f;
    };
    // Field helpers: each registers a refresher that shows the current value.
    auto length = [&](QFormLayout *f, const QString &label, double PoleBarn::*field, const QString &tip = {}) {
        auto *e = new LengthEdit;
        e->setToolTip(tip);
        f->addRow(label, e);
        m_refreshers.push_back([this, e, field] { e->setValue(m_barn.*field); });
        connect(e, &LengthEdit::committed, this, [this, field, label](double mm) {
            change(tr("Change %1").arg(label.toLower()), [&](PoleBarn &b) { b.*field = mm; });
        });
        return e;
    };
    auto combo = [&](QFormLayout *f, const QString &label, const QStringList &items, std::function<int(const PoleBarn &)> get,
                     std::function<void(PoleBarn &, int)> set) {
        auto *c = new QComboBox;
        c->addItems(items);
        f->addRow(label, c);
        m_refreshers.push_back([this, c, get] { c->setCurrentIndex(get(m_barn)); });
        connect(c, &QComboBox::activated, this, [this, set, label](int i) {
            change(tr("Change %1").arg(label.toLower()), [&](PoleBarn &b) { set(b, i); });
        });
        return c;
    };
    auto check = [&](QFormLayout *f, const QString &label, bool PoleBarn::*field) {
        auto *c = new QCheckBox(label);
        f->addRow(QString(), c);
        m_refreshers.push_back([this, c, field] { c->setChecked(m_barn.*field); });
        connect(c, &QCheckBox::clicked, this, [this, field, label](bool on) {
            change(label, [&](PoleBarn &b) { b.*field = on; });
        });
        return c;
    };
    auto text = [&](QFormLayout *f, const QString &label, QString PoleBarn::*field) {
        auto *e = new QLineEdit;
        e->setMaximumWidth(160);
        f->addRow(label, e);
        m_refreshers.push_back([this, e, field] { e->setText(m_barn.*field); });
        connect(e, &QLineEdit::editingFinished, this, [this, e, field, label] {
            if (e->text() != m_barn.*field)
                change(tr("Change %1").arg(label.toLower()), [&](PoleBarn &b) { b.*field = e->text(); });
        });
        return e;
    };

    // ---- Building
    QFormLayout *f = group(tr("Building"));
    text(f, tr("Name"), &PoleBarn::name);
    length(f, tr("Width (truss span)"), &PoleBarn::width, tr("Outside of post to outside of post, across the trusses"));
    length(f, tr("Length"), &PoleBarn::length, tr("Along the eaves, outside of posts"));
    length(f, tr("Eave height"), &PoleBarn::eaveHeight, tr("Top of slab to the bottom of the truss heel"));
    {
        auto *pitch = new QDoubleSpinBox;
        pitch->setRange(1, 12);
        pitch->setSingleStep(0.5);
        pitch->setSuffix(tr(" in 12"));
        pitch->setKeyboardTracking(false);
        f->addRow(tr("Roof pitch"), pitch);
        m_refreshers.push_back([this, pitch] { pitch->setValue(m_barn.pitch); });
        connect(pitch, &QDoubleSpinBox::valueChanged, this, [this](double p) {
            if (!m_refreshing && std::abs(p - m_barn.pitch) > 1e-6)
                change(tr("Change roof pitch"), [&](PoleBarn &b) { b.pitch = p; });
        });
    }
    length(f, tr("Eave overhang"), &PoleBarn::eaveOverhang);
    length(f, tr("Gable overhang"), &PoleBarn::gableOverhang);

    // ---- Posts
    f = group(tr("Posts and footings"));
    length(f, tr("Sidewall post spacing"), &PoleBarn::baySpacing, tr("Bay width, on centre"));
    length(f, tr("Endwall post spacing"), &PoleBarn::endwallPostSpacing, tr("At most; posts are spread evenly"));
    QStringList sizes;
    for (int i = 0; i <= int(kLastPostSize); ++i)
        sizes << postSizeName(PostSize(i));
    combo(f, tr("Post"), sizes, [](const PoleBarn &b) { return int(b.postSize); }, [](PoleBarn &b, int i) { b.postSize = PostSize(i); });
    combo(f, tr("Set on"), {tr("Embedded in the ground"), tr("Brackets on concrete piers")},
          [](const PoleBarn &b) { return int(b.mount); }, [](PoleBarn &b, int i) { b.mount = PostMount(i); });
    length(f, tr("Hole depth"), &PoleBarn::holeDepth, tr("Grade to the bottom of the hole; below frost"));
    length(f, tr("Hole diameter"), &PoleBarn::holeDiameter);
    combo(f, tr("Footing"), {tr("Precast pad"), tr("Poured concrete")}, [](const PoleBarn &b) { return int(b.footing); },
          [](PoleBarn &b, int i) { b.footing = Footing(i); });
    length(f, tr("Footing thickness"), &PoleBarn::footingThickness);
    length(f, tr("Concrete collar"), &PoleBarn::collarHeight, tr("Uplift collar around the bottom of the post; 0 for none"));
    length(f, tr("Pier diameter"), &PoleBarn::pierDiameter, tr("For posts on brackets"));

    // ---- Walls
    f = group(tr("Walls"));
    combo(f, tr("Girts"), {QStringLiteral("2x4"), QStringLiteral("2x6")}, [](const PoleBarn &b) { return int(b.girtSize); },
          [](PoleBarn &b, int i) { b.girtSize = GirtSize(i); });
    combo(f, tr("Girts set"), {tr("Flat, outside the posts"), tr("Bookshelf, on edge between")},
          [](const PoleBarn &b) { return int(b.girtMount); }, [](PoleBarn &b, int i) { b.girtMount = GirtMount(i); });
    length(f, tr("Girt spacing"), &PoleBarn::girtSpacing);
    check(f, tr("Two rows of splash board"), &PoleBarn::doubleSplash);
    length(f, tr("Wainscot height"), &PoleBarn::wainscotHeight, tr("0 for no wainscot"));
    check(f, tr("Knee braces"), &PoleBarn::kneeBraces);

    // ---- Roof
    f = group(tr("Roof framing"));
    {
        auto *row = new QWidget;
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        auto *a = new QPushButton(tr("System A"));
        a->setToolTip(tr("Trusses 4' apart on doubled carriers, 8' bays, 2x4 purlins flat at 24\""));
        auto *bb = new QPushButton(tr("System B"));
        bb->setToolTip(tr("A truss at every post, 2x6 purlins on edge in hangers at 24\""));
        h->addWidget(a);
        h->addWidget(bb);
        f->addRow(tr("Start from"), row);
        connect(a, &QPushButton::clicked, this, [this] { change(tr("Roof system A"), [](PoleBarn &b) { applyRoofSystemA(b); }); });
        connect(bb, &QPushButton::clicked, this, [this] { change(tr("Roof system B"), [](PoleBarn &b) { applyRoofSystemB(b); }); });
    }
    combo(f, tr("Trusses"), {tr("At every post"), tr("On truss carriers")}, [](const PoleBarn &b) { return int(b.bearing); },
          [](PoleBarn &b, int i) { b.bearing = TrussBearing(i); });
    length(f, tr("Truss spacing"), &PoleBarn::trussSpacing, tr("On carriers"));
    combo(f, tr("Purlins"), {tr("On edge"), tr("Flat")}, [](const PoleBarn &b) { return int(b.purlinMount); },
          [](PoleBarn &b, int i) { b.purlinMount = PurlinMount(i); });
    combo(f, tr("Purlin size"), {tr("Suggest"), QStringLiteral("2x4"), QStringLiteral("2x6"), QStringLiteral("2x8")},
          [](const PoleBarn &b) { return int(b.purlinSize); }, [](PoleBarn &b, int i) { b.purlinSize = PurlinSize(i); });
    length(f, tr("Purlin spacing"), &PoleBarn::purlinSpacing);
    combo(f, tr("Under the steel"), {tr("Nothing"), tr("Drip stop"), tr("Faced blanket")},
          [](const PoleBarn &b) { return int(b.condensation); }, [](PoleBarn &b, int i) { b.condensation = Condensation(i); });

    // ---- Floor
    f = group(tr("Floor"));
    check(f, tr("Concrete slab"), &PoleBarn::slab);
    length(f, tr("Slab thickness"), &PoleBarn::slabThickness);

    // ---- Colours
    f = group(tr("Steel colours"));
    auto colour = [&](const QString &label, unsigned Colors::*field) {
        auto *b = new QPushButton;
        b->setFixedSize(64, 22);
        f->addRow(label, b);
        m_refreshers.push_back([this, b, field] {
            b->setStyleSheet(QStringLiteral("background:#%1;border:1px solid #555;").arg(m_barn.colors.*field, 6, 16, QLatin1Char('0')));
        });
        connect(b, &QPushButton::clicked, this, [this, field, label] {
            const QColor c = QColorDialog::getColor(QColor(QRgb(m_barn.colors.*field)), this, label);
            if (c.isValid())
                change(tr("Change %1 colour").arg(label.toLower()), [&](PoleBarn &b) { b.colors.*field = c.rgb() & 0xffffff; });
        });
    };
    colour(tr("Roof"), &Colors::roof);
    colour(tr("Walls"), &Colors::walls);
    colour(tr("Trim"), &Colors::trim);
    colour(tr("Wainscot"), &Colors::wainscot);

    // ---- Openings
    {
        auto *g = new QGroupBox(tr("Doors and windows"));
        auto *gv = new QVBoxLayout(g);
        auto *addRow = new QHBoxLayout;
        const std::pair<OpeningKind, QString> kinds[] = {{OpeningKind::Overhead, tr("+ Overhead")},
                                                         {OpeningKind::Sliding, tr("+ Slider")},
                                                         {OpeningKind::WalkDoor, tr("+ Walk door")},
                                                         {OpeningKind::Window, tr("+ Window")}};
        for (const auto &[k, label] : kinds) {
            auto *b = new QPushButton(label);
            addRow->addWidget(b);
            connect(b, &QPushButton::clicked, this, [this, k = k] { addOpening(k); });
        }
        gv->addLayout(addRow);
        m_openings = new QTableWidget(0, 7);
        m_openings->setHorizontalHeaderLabels({tr("Kind"), tr("Wall"), tr("From left"), tr("Width"), tr("Height"), tr("Sill"), QString()});
        m_openings->verticalHeader()->hide();
        m_openings->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        m_openings->setMinimumHeight(170);
        m_openings->setSelectionMode(QAbstractItemView::NoSelection);
        gv->addWidget(m_openings);
        auto *hint = new QLabel(tr("\"From left\" is from the left corner as you stand outside facing that wall."));
        hint->setWordWrap(true);
        hint->setStyleSheet(QStringLiteral("color:%1;").arg(theme().mutedText.name()));
        gv->addWidget(hint);
        v->addWidget(g);
    }

    // ---- Design loads
    f = group(tr("Design loads (for the notes)"));
    text(f, tr("Ground snow"), &PoleBarn::groundSnow);
    text(f, tr("Wind speed"), &PoleBarn::windSpeed);
    text(f, tr("Exposure"), &PoleBarn::exposure);
    text(f, tr("Soil bearing"), &PoleBarn::soilBearing);
    length(f, tr("Frost depth"), &PoleBarn::frostDepth);

    m_warnings = new QLabel;
    m_warnings->setWordWrap(true);
    m_warnings->setStyleSheet(QStringLiteral("color:%1;").arg(theme().selection.name()));
    v->addWidget(m_warnings);
    v->addStretch(1);
    return panel;
}

void PoleBarnWindow::addOpening(OpeningKind kind)
{
    change(tr("Add %1").arg(openingKindName(kind).toLower()), [kind](PoleBarn &b) {
        Opening o;
        o.kind = kind;
        switch (kind) {
        case OpeningKind::Overhead: o.wall = Wall::Front; o.width = feet(10); o.height = std::min(feet(10), b.eaveHeight - feet(1)); break;
        case OpeningKind::Sliding: o.wall = Wall::Left; o.width = feet(12); o.height = std::min(feet(10), b.eaveHeight - feet(1)); break;
        case OpeningKind::WalkDoor: o.wall = Wall::Front; o.width = inches(36); o.height = inches(80); break;
        case OpeningKind::Window: o.wall = Wall::Back; o.width = inches(36); o.height = inches(36); o.sill = inches(48); break;
        }
        const double wl = wallLength(b, o.wall);
        // Centre it in the first bay that has room, else the middle of the wall.
        const BarnLayout l = hewn::barn::layout(b);
        o.offset = std::max(0.0, (wl - o.width) / 2);
        if (!isEndwall(o.wall) && o.width < l.sidewallPostSpacing - inches(12)) {
            const int bays = int(std::round(b.length / l.sidewallPostSpacing));
            for (int i = bays / 2; i < bays + bays / 2; ++i) {
                const int bay = i % bays;
                const double a = bay * l.sidewallPostSpacing + (l.sidewallPostSpacing - o.width) / 2;
                bool clear = true;
                for (const Opening &x : b.openings)
                    if (x.wall == o.wall && a < x.offset + x.width + inches(6) && a + o.width > x.offset - inches(6))
                        clear = false;
                if (clear) {
                    o.offset = a;
                    break;
                }
            }
        }
        b.openings.push_back(o);
    });
}

void PoleBarnWindow::refreshOpenings()
{
    m_openings->setRowCount(int(m_barn.openings.size()));
    QStringList kinds, walls;
    for (int i = 0; i <= int(kLastOpeningKind); ++i)
        kinds << openingKindName(OpeningKind(i));
    for (Wall w : {Wall::Front, Wall::Back, Wall::Left, Wall::Right})
        walls << wallName(w);
    for (int r = 0; r < int(m_barn.openings.size()); ++r) {
        const Opening &o = m_barn.openings[size_t(r)];
        auto *kind = new QComboBox;
        kind->addItems(kinds);
        kind->setCurrentIndex(int(o.kind));
        connect(kind, &QComboBox::activated, this, [this, r](int i) {
            change(tr("Change opening"), [&](PoleBarn &b) { b.openings[size_t(r)].kind = OpeningKind(i); });
        });
        m_openings->setCellWidget(r, 0, kind);
        auto *wall = new QComboBox;
        wall->addItems(walls);
        wall->setCurrentIndex(int(o.wall));
        connect(wall, &QComboBox::activated, this, [this, r](int i) {
            change(tr("Move opening"), [&](PoleBarn &b) {
                Opening &x = b.openings[size_t(r)];
                x.wall = Wall(i);
                x.offset = std::clamp(x.offset, 0.0, std::max(0.0, wallLength(b, x.wall) - x.width));
            });
        });
        m_openings->setCellWidget(r, 1, wall);
        double Opening::*fields[] = {&Opening::offset, &Opening::width, &Opening::height, &Opening::sill};
        for (int c = 0; c < 4; ++c) {
            auto *e = new LengthEdit;
            e->setMaximumWidth(76);
            e->setValue(o.*fields[c]);
            e->setEnabled(c != 3 || o.kind == OpeningKind::Window);
            connect(e, &LengthEdit::committed, this, [this, r, field = fields[c]](double mm) {
                change(tr("Change opening"), [&](PoleBarn &b) { b.openings[size_t(r)].*field = mm; });
            });
            m_openings->setCellWidget(r, 2 + c, e);
        }
        auto *del = new QPushButton(QStringLiteral("✕"));
        del->setToolTip(tr("Remove"));
        del->setFixedWidth(28);
        connect(del, &QPushButton::clicked, this, [this, r] {
            change(tr("Remove opening"), [&](PoleBarn &b) { b.openings.erase(b.openings.begin() + r); });
        });
        m_openings->setCellWidget(r, 6, del);
    }
}

void PoleBarnWindow::refreshMaterials()
{
    const auto lines = materials(m_barn);
    m_materials->setRowCount(int(lines.size()));
    QString last;
    for (int r = 0; r < int(lines.size()); ++r) {
        const MaterialLine &m = lines[size_t(r)];
        auto *sec = new QTableWidgetItem(m.section == last ? QString() : m.section);
        if (m.section != last) {
            QFont f = sec->font();
            f.setBold(true);
            sec->setFont(f);
        }
        last = m.section;
        m_materials->setItem(r, 0, sec);
        m_materials->setItem(r, 1, new QTableWidgetItem(m.item));
        const bool whole = std::abs(m.quantity - std::round(m.quantity)) < 1e-6;
        auto *q = new QTableWidgetItem(whole ? QString::number(qint64(std::round(m.quantity))) : QString::number(m.quantity, 'f', 1));
        q->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_materials->setItem(r, 2, q);
        m_materials->setItem(r, 3, new QTableWidgetItem(m.unit));
        m_materials->setItem(r, 4, new QTableWidgetItem(m.note));
    }
    m_materials->resizeColumnToContents(0);
    m_materials->resizeColumnToContents(2);
    m_materials->resizeColumnToContents(3);
}

void PoleBarnWindow::refresh()
{
    m_refreshing = true;
    for (auto &r : m_refreshers)
        r();
    m_refreshing = false;
    refreshOpenings();
    refreshMaterials();
    m_canvas->setBarn(m_barn);
    const BarnLayout l = hewn::barn::layout(m_barn);
    m_summary->setText(tr("%1 x %2 x %3 eave · %4 sq ft · %5 posts · %6 trusses")
                           .arg(units::formatLength(m_barn.width), units::formatLength(m_barn.length), units::formatLength(m_barn.eaveHeight))
                           .arg(int(std::round(m_barn.width * m_barn.length / std::pow(units::kMmPerFoot, 2))))
                           .arg(l.posts.size())
                           .arg(l.trussCount));
    m_warnings->setText(l.warnings.isEmpty() ? QString() : QStringLiteral("⚠ ") + l.warnings.join(QStringLiteral("\n⚠ ")));
    setWindowTitle(tr("%1[*] — Pole Barn").arg(displayName()));
}

void PoleBarnWindow::setBarn(const PoleBarn &barn)
{
    m_barn = barn;
    refresh();
}

void PoleBarnWindow::change(const QString &what, const std::function<void(PoleBarn &)> &edit)
{
    if (m_refreshing)
        return;
    PoleBarn next = m_barn;
    edit(next);
    // Keep values sane: sizes positive, spacings not tiny.
    next.width = std::max(next.width, feet(4));
    next.length = std::max(next.length, feet(4));
    next.eaveHeight = std::max(next.eaveHeight, feet(4));
    next.baySpacing = std::max(next.baySpacing, feet(2));
    next.endwallPostSpacing = std::max(next.endwallPostSpacing, feet(2));
    next.trussSpacing = std::max(next.trussSpacing, feet(1));
    next.girtSpacing = std::max(next.girtSpacing, inches(12));
    next.purlinSpacing = std::max(next.purlinSpacing, inches(12));
    m_undo.push(new BarnEdit(this, m_barn, next, what));
}

bool PoleBarnWindow::openFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Open pole barn"), tr("Could not open %1.").arg(QFileInfo(path).fileName()));
        return false;
    }
    PoleBarn b;
    QString error;
    if (!fromJson(f.readAll(), &b, &error)) {
        QMessageBox::warning(this, tr("Open pole barn"), error);
        return false;
    }
    m_path = path;
    m_undo.clear();
    setBarn(b);
    return true;
}

bool PoleBarnWindow::save()
{
    if (m_path.isEmpty())
        return saveAs();
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly) || f.write(toJson(m_barn)) < 0 || !f.commit()) {
        QMessageBox::warning(this, tr("Save"), tr("Could not save %1.").arg(QFileInfo(m_path).fileName()));
        return false;
    }
    m_undo.setClean();
    statusBar()->showMessage(tr("Saved %1").arg(QFileInfo(m_path).fileName()), 4000);
    refresh();
    return true;
}

bool PoleBarnWindow::saveAs()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Save pole barn"),
                                                QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') +
                                                    m_barn.name + QStringLiteral(".hewnbarn"),
                                                tr("HewnHome pole barn (*.hewnbarn)"));
    if (path.isEmpty())
        return false;
    if (!path.endsWith(QLatin1String(".hewnbarn"), Qt::CaseInsensitive))
        path += QStringLiteral(".hewnbarn");
    m_path = path;
    return save();
}

bool PoleBarnWindow::maybeSave()
{
    if (m_undo.isClean())
        return true;
    const auto r = QMessageBox::question(this, tr("Pole Barn"), tr("Save changes to %1?").arg(displayName()),
                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (r == QMessageBox::Cancel)
        return false;
    if (r == QMessageBox::Save)
        return save();
    return true;
}

void PoleBarnWindow::closeEvent(QCloseEvent *e)
{
    if (maybeSave())
        e->accept();
    else
        e->ignore();
}

void PoleBarnWindow::exportCsv()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Export materials"),
                                                QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') +
                                                    displayName() + tr(" materials.csv"),
                                                tr("Spreadsheet (*.csv)"));
    if (path.isEmpty())
        return;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("Export materials"), tr("Could not write %1.").arg(path));
        return;
    }
    auto q = [](QString s) { return QLatin1Char('"') + s.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"'); };
    QByteArray out = "Section,Item,Quantity,Unit,Note\n";
    for (const MaterialLine &m : materials(m_barn))
        out += QStringLiteral("%1,%2,%3,%4,%5\n").arg(q(m.section), q(m.item), QString::number(m.quantity, 'g', 6), q(m.unit), q(m.note)).toUtf8();
    f.write(out);
    if (f.commit())
        statusBar()->showMessage(tr("Saved %1").arg(QFileInfo(path).fileName()), 4000);
}

void PoleBarnWindow::exportPdfDialog()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Export plan set"),
                                                QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') +
                                                    displayName() + tr(" plans.pdf"),
                                                tr("PDF (*.pdf)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
        path += QStringLiteral(".pdf");
    QString error;
    if (!exportPdf(m_barn, path, &error))
        QMessageBox::warning(this, tr("Export plan set"), error);
    else
        statusBar()->showMessage(tr("Saved %1").arg(QFileInfo(path).fileName()), 5000);
}

bool PoleBarnWindow::exportPdf(const PoleBarn &barn, const QString &path, QString *error)
{
    QPdfWriter pdf(path);
    pdf.setResolution(72);
    pdf.setPageLayout(QPageLayout(QPageSize(QPageSize::Tabloid), QPageLayout::Landscape, QMarginsF(36, 36, 36, 36)));
    pdf.setTitle(barn.name);
    pdf.setCreator(QStringLiteral("HewnHome"));
    QPainter p;
    if (!p.begin(&pdf)) {
        if (error)
            *error = QObject::tr("Could not write %1.").arg(path);
        return false;
    }
    const QRectF page = pdf.pageLayout().paintRectPoints();
    const QRectF printable(0, 0, page.width(), page.height());
    const barnview::Style st = barnview::Style::print();
    const auto scales = drawingScales(units::System::Imperial);
    const QString date = QDate::currentDate().toString(Qt::ISODate);
    const QString size = QStringLiteral("%1 x %2").arg(units::formatLength(barn.width), units::formatLength(barn.length));
    bool first = true;
    auto newPage = [&] {
        if (!first)
            pdf.newPage();
        first = false;
    };
    auto block = [&](const QString &sheet, const QString &name, const QString &scale) {
        paintTitleBlock(p, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Scale"), QObject::tr("Building / date")},
                        {barn.name, QStringLiteral("%1  %2").arg(sheet, name), scale, QStringLiteral("%1  ·  %2").arg(size, date)});
    };
    struct Sheet { barnview::Drawing d; QString number; };
    const Sheet sheets[] = {{barnview::Drawing::Plan, QStringLiteral("A-1")}, {barnview::Drawing::Elevations, QStringLiteral("A-2")},
                            {barnview::Drawing::WallFraming, QStringLiteral("S-1")}, {barnview::Drawing::RoofFraming, QStringLiteral("S-2")},
                            {barnview::Drawing::Section, QStringLiteral("S-3")}};
    for (const Sheet &s : sheets) {
        newPage();
        QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 8);
        if (s.d == barnview::Drawing::Plan) {
            // General notes down the right side.
            const double notesW = 220;
            const QRectF notes(area.right() - notesW, area.top(), notesW, area.height());
            area.setRight(notes.left() - 12);
            QFont f = p.font();
            f.setPointSizeF(9);
            f.setBold(true);
            p.setFont(f);
            p.setPen(st.ink);
            p.drawText(notes.topLeft() + QPointF(0, 12), QObject::tr("GENERAL NOTES"));
            f.setPointSizeF(7.5);
            f.setBold(false);
            p.setFont(f);
            double y = notes.top() + 22;
            int n = 1;
            for (const QString &line : barnview::generalNotes(barn)) {
                const QRectF r(notes.left(), y, notes.width(), 400);
                const QRectF used = p.boundingRect(r, Qt::TextWordWrap, QStringLiteral("%1. %2").arg(n).arg(line));
                p.drawText(r, Qt::TextWordWrap, QStringLiteral("%1. %2").arg(n++).arg(line));
                y += used.height() + 6;
            }
            for (const QString &w : hewn::barn::layout(barn).warnings) {
                const QRectF r(notes.left(), y, notes.width(), 400);
                p.setPen(st.accent);
                const QRectF used = p.boundingRect(r, Qt::TextWordWrap, QStringLiteral("! ") + w);
                p.drawText(r, Qt::TextWordWrap, QStringLiteral("! ") + w);
                y += used.height() + 4;
            }
        }
        const QSizeF ext = barnview::drawingExtent(s.d, barn);
        const DrawingScale *chosen = &scales.back();
        for (const DrawingScale &sc : scales)
            if (ext.width() * sc.ptPerMm <= area.width() && ext.height() * sc.ptPerMm <= area.height()) {
                chosen = &sc;
                break;
            }
        barnview::paintDrawing(p, area, s.d, barn, st, chosen->ptPerMm);
        block(s.number, barnview::drawingTitle(s.d), chosen->label);
    }

    // Materials, as many sheets as it takes.
    const auto lines = materials(barn);
    const double rowH = 13;
    const QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 8);
    const double cols[] = {0, 150, 560, 620, 690};  // section, item, qty, unit, note
    size_t i = 0;
    int sheetNo = 1;
    while (i < lines.size()) {
        newPage();
        QFont f = p.font();
        f.setPointSizeF(11);
        f.setBold(true);
        p.setFont(f);
        p.setPen(st.ink);
        p.drawText(QPointF(area.left(), area.top() + 14), QObject::tr("MATERIALS LIST"));
        f.setPointSizeF(7.5);
        p.setFont(f);
        double y = area.top() + 36;
        const QStringList heads{QObject::tr("SECTION"), QObject::tr("ITEM"), QObject::tr("QTY"), QObject::tr("UNIT"), QObject::tr("NOTE")};
        for (int c = 0; c < 5; ++c)
            p.drawText(QPointF(area.left() + cols[c], y), heads[c]);
        p.drawLine(QPointF(area.left(), y + 4), QPointF(area.right(), y + 4));
        y += rowH + 4;
        f.setBold(false);
        p.setFont(f);
        QString last = i > 0 ? lines[i - 1].section : QString();
        while (i < lines.size() && y < area.bottom() - rowH) {
            const MaterialLine &m = lines[i];
            if (m.section != last) {
                QFont b = f;
                b.setBold(true);
                p.setFont(b);
                p.drawText(QPointF(area.left(), y), m.section);
                p.setFont(f);
                last = m.section;
            }
            const bool whole = std::abs(m.quantity - std::round(m.quantity)) < 1e-6;
            p.drawText(QPointF(area.left() + cols[1], y), m.item);
            p.drawText(QRectF(area.left() + cols[2], y - 10, 50, 12), Qt::AlignRight,
                       whole ? QString::number(qint64(std::round(m.quantity))) : QString::number(m.quantity, 'f', 1));
            p.drawText(QPointF(area.left() + cols[3], y), m.unit);
            p.drawText(QPointF(area.left() + cols[4], y), m.note);
            p.setPen(QPen(QColor(0, 0, 0, 30), 0.5));
            p.drawLine(QPointF(area.left() + cols[1], y + 3), QPointF(area.right(), y + 3));
            p.setPen(st.ink);
            y += rowH;
            ++i;
        }
        block(QStringLiteral("M-%1").arg(sheetNo++), QObject::tr("Materials"), QObject::tr("None"));
    }
    p.end();
    return true;
}
