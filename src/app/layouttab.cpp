#include "layouttab.h"
#include "layersets.h"
#include "layersetui.h"
#include "schedule.h"

#include "commands.h"
#include "details.h"
#include "document.h"
#include "layout.h"
#include "layoutpaint.h"
#include "planscene.h"
#include "projectinfodialog.h"
#include "plansetdialog.h"
#include "plansetlayout.h"
#include "planset.h"
#include "layoutmerge.h"

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QSpinBox>
#include <QPlainTextEdit>
#include <QColorDialog>
#include <QFontComboBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScreen>
#include <QShortcut>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QContextMenuEvent>

using namespace hewn;

namespace {
constexpr double kSnap = 0.125;  // inches
double snap(double v) { return std::round(v / kSnap) * kSnap; }

bool isPlanKind(LayoutViewKind k)
{
    return k == LayoutViewKind::Plan || k == LayoutViewKind::Site || k == LayoutViewKind::Foundation || k == LayoutViewKind::Framing ||
           k == LayoutViewKind::Plumbing || k == LayoutViewKind::Hvac || k == LayoutViewKind::Electrical;
}
// A drawing's name in the panel's lists: its title, or what it is when it has none of its own.
QString onSheetName(const Project &p, const LayoutView &v)
{
    const QString t = layoutViewTitle(p, v);
    if (!t.isEmpty())
        return t;
    switch (v.kind) {
    case LayoutViewKind::Materials: return QObject::tr("Materials list");
    case LayoutViewKind::PlumbingRiser:
        return v.arg == QLatin1String("water") ? QObject::tr("Water supply riser diagram") : QObject::tr("Drain and vent riser diagram");
    case LayoutViewKind::JobTitle: return QObject::tr("Job title");
    case LayoutViewKind::ProjectData: return QObject::tr("Project data");
    case LayoutViewKind::Image: return QObject::tr("Picture");
    case LayoutViewKind::Text: {
        const QString words = v.arg.simplified();
        return QObject::tr("Text: %1").arg(words.size() > 28 ? words.left(26) + QStringLiteral("…") : words);
    }
    default: return layoutViewKindName(v.kind);
    }
}
bool hasScale(LayoutViewKind k)
{
    return isPlanKind(k) || k == LayoutViewKind::Elevation || k == LayoutViewKind::Section || k == LayoutViewKind::WallSection ||
           k == LayoutViewKind::Detail || k == LayoutViewKind::Image;
}
} // namespace

// ---- Template

LayoutTemplate LayoutTab::defaultTemplate(QString *paper, bool *landscape)
{
    const QByteArray json = QSettings().value(QStringLiteral("layout/template")).toByteArray();
    if (json.isEmpty()) {
        if (paper)
            *paper = QStringLiteral("archD");
        if (landscape)
            *landscape = true;
        return {};
    }
    return layoutTemplateFromJson(QJsonDocument::fromJson(json).object(), paper, landscape);
}

void LayoutTab::saveDefaultTemplate(const LayoutTemplate &t, const QString &paper, bool landscape)
{
    QSettings().setValue(QStringLiteral("layout/template"),
                         QJsonDocument(layoutTemplateToJson(t, paper, landscape)).toJson(QJsonDocument::Compact));
}

// ---- The tab

LayoutTab::LayoutTab(Document *doc, std::function<std::vector<QImage>()> pictures, QWidget *parent)
    : QWidget(parent), m_doc(doc), m_picturesFn(std::move(pictures)), m_scene(std::make_unique<PlanScene>())
{
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);

    auto *panelScroll = new QScrollArea(this);
    panelScroll->setWidgetResizable(true);
    panelScroll->setFixedWidth(280);
    panelScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);  // everything wraps or elides to the panel's width
    panelScroll->setFrameShape(QFrame::NoFrame);
    auto *panel = new QWidget(panelScroll);
    panelScroll->setWidget(panel);
    auto *col = new QVBoxLayout(panel);
    col->setContentsMargins(8, 8, 8, 8);
    col->setSpacing(6);

    // Setting the whole set up (paper, template, laying it out) goes at the bottom of the panel,
    // under the sheets and what is on them, which are what you work with most.
    auto *setup = new QVBoxLayout;
    setup->setContentsMargins(0, 0, 0, 0);
    setup->setSpacing(6);
    // The plan set: its settings, and laying the sheets out from them.
    auto *setRow = new QHBoxLayout;
    auto *settings = new QPushButton(tr("Settings…"), panel);
    settings->setToolTip(tr("Paper, title block, general notes, and which sheets go in the set, in what order and at what scale"));
    connect(settings, &QPushButton::clicked, this, &LayoutTab::editPlanSetSettings);
    auto *restart = new QPushButton(tr("Lay out again"), panel);
    restart->setToolTip(tr("Lay the sheets out again from the plan set settings and the plan as it is now, keeping what you changed "
                           "on them. Shows what would change first."));
    connect(restart, &QPushButton::clicked, this, &LayoutTab::layOutAgain);
    setRow->addWidget(settings);
    setRow->addWidget(restart);
    setup->addLayout(setRow);

    // Paper.
    auto *paperForm = new QFormLayout;
    paperForm->setContentsMargins(0, 0, 0, 0);
    m_paper = new QComboBox(panel);
    for (const LayoutPaper &p : layoutPapers())
        m_paper->addItem(p.name, p.key);
    m_paper->setToolTip(tr("The paper the sheets print on"));
    paperForm->addRow(tr("Paper"), m_paper);
    m_landscape = new QCheckBox(tr("Landscape"), panel);
    paperForm->addRow(QString(), m_landscape);
    setup->addLayout(paperForm);
    connect(m_paper, &QComboBox::activated, this, [this] {
        const QString key = m_paper->currentData().toString();
        edit(tr("Change paper size"), [key](LayoutSettings &s) {
            const LayoutSettings before = s;
            s.paper = key;
            refitLayoutViews(s, before);
        });
    });
    connect(m_landscape, &QCheckBox::toggled, this, [this](bool on) {
        if (!m_updating)
            edit(tr("Change paper orientation"), [on](LayoutSettings &s) {
                const LayoutSettings before = s;
                s.landscape = on;
                refitLayoutViews(s, before);
            });
    });
    auto *tmplRow = new QHBoxLayout;
    auto *tmpl = new QPushButton(tr("Template…"), panel);
    tmpl->setToolTip(tr("Pick a border and title block from pictures of each, or customise your own and save it to reuse on every plan"));
    connect(tmpl, &QPushButton::clicked, this, &LayoutTab::showTemplateGallery);
    auto *pdf = new QPushButton(tr("Export PDF…"), panel);
    pdf->setToolTip(tr("Every sheet, one sheet or a range, at the paper size, as a PDF with a bookmark for each sheet"));
    connect(pdf, &QPushButton::clicked, this, &LayoutTab::exportPdfInteractive);
    tmplRow->addWidget(tmpl);
    tmplRow->addWidget(pdf);
    setup->addLayout(tmplRow);

    col->addWidget(buildSheetsExtras(panel));  // which set: the plan set or a client presentation
    // Sheets.
    auto *sheetsLabel = new QLabel(tr("<b>Sheets in the plan set</b>"), panel);
    col->addWidget(sheetsLabel);
    auto *sheetsHint = new QLabel(tr("Click a sheet to see it, drag to reorder. To add a drawing from any view, use "
                                     "<b>Send to plan set</b> by the view tabs."),
                                  panel);
    sheetsHint->setWordWrap(true);
    sheetsHint->setStyleSheet(QStringLiteral("color: #8a847c; font-size: 11px;"));
    col->addWidget(sheetsHint);
    m_sheets = new QListWidget(panel);
    m_sheets->setMinimumHeight(180);
    m_sheets->setDragDropMode(QAbstractItemView::InternalMove);
    m_sheets->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_sheets->setTextElideMode(Qt::ElideRight);
    m_sheets->setToolTip(tr("Click a sheet to show it; drag to put it in another place in the set"));
    col->addWidget(m_sheets, 1);
    connect(m_sheets->model(), &QAbstractItemModel::rowsMoved, this, [this](const QModelIndex &, int from, int, const QModelIndex &, int to) {
        if (m_updating)
            return;
        const int at = to > from ? to - 1 : to;
        // After the list has finished its own move: the model change rebuilds it.
        QMetaObject::invokeMethod(this, [this, from, at] {
            edit(tr("Move sheet"), [from, at](LayoutSettings &s) {
                if (from < 0 || from >= int(s.sheets.size()))
                    return;
                LayoutSheet sh = s.sheets[size_t(from)];
                s.sheets.erase(s.sheets.begin() + from);
                s.sheets.insert(s.sheets.begin() + std::clamp(at, 0, int(s.sheets.size())), sh);
            });
            setCurrentSheet(at);
        }, Qt::QueuedConnection);
    });
    connect(m_sheets, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!m_updating && row >= 0)
            setCurrentSheet(row);
    });
    auto *sheetButtons = new QHBoxLayout;
    sheetButtons->setSpacing(2);
    auto button = [&](const QString &text, const QString &tip, auto fn) {
        auto *b = new QToolButton(panel);
        b->setText(text);
        b->setToolTip(tip);
        connect(b, &QToolButton::clicked, this, fn);
        sheetButtons->addWidget(b);
        return b;
    };
    button(tr("Add"), tr("Add an empty sheet after this one"), [this] {
        const int at = m_sheet + 1;
        edit(tr("Add sheet"), [at](LayoutSettings &s) {
            LayoutSheet sh;
            sh.number = QStringLiteral("A%1").arg(s.sheets.size() + 1);
            sh.title = QObject::tr("New sheet");
            s.sheets.insert(s.sheets.begin() + std::min<size_t>(size_t(at), s.sheets.size()), sh);
        });
        setCurrentSheet(at);
    });
    button(tr("Copy"), tr("Duplicate this sheet"), [this] {
        if (m_sheet >= int(m_doc->project().layout.sheets.size()))
            return;
        const int at = m_sheet;
        edit(tr("Duplicate sheet"), [at](LayoutSettings &s) {
            LayoutSheet sh = s.sheets[size_t(at)];
            sh.number += QStringLiteral("a");
            s.sheets.insert(s.sheets.begin() + at + 1, sh);
        });
        setCurrentSheet(at + 1);
    });
    button(tr("Delete"), tr("Delete this sheet"), [this] {
        if (m_sheet >= int(m_doc->project().layout.sheets.size()))
            return;
        const int at = m_sheet;
        edit(tr("Delete sheet"), [at](LayoutSettings &s) { s.sheets.erase(s.sheets.begin() + at); });
        setCurrentSheet(std::max(0, at - 1));
    });
    button(QStringLiteral("▲"), tr("Move the sheet up"), [this] {
        const int at = m_sheet;
        if (at <= 0)
            return;
        edit(tr("Move sheet"), [at](LayoutSettings &s) { std::swap(s.sheets[size_t(at)], s.sheets[size_t(at - 1)]); });
        setCurrentSheet(at - 1);
    });
    button(QStringLiteral("▼"), tr("Move the sheet down"), [this] {
        const int at = m_sheet;
        if (at + 1 >= int(m_doc->project().layout.sheets.size()))
            return;
        edit(tr("Move sheet"), [at](LayoutSettings &s) { std::swap(s.sheets[size_t(at)], s.sheets[size_t(at + 1)]); });
        setCurrentSheet(at + 1);
    });
    {
        // Favourite sheets: save this one, or add one saved before.
        auto *fav = new QToolButton(panel);
        fav->setText(QStringLiteral("★"));
        fav->setToolTip(tr("Favourite sheets: save this sheet (your cover or notes sheet) to add to the next job"));
        fav->setPopupMode(QToolButton::InstantPopup);
        auto *menu = new QMenu(fav);
        connect(menu, &QMenu::aboutToShow, this, [this, menu] {
            menu->clear();
            menu->addAction(tr("Save this sheet as a favourite…"), this, [this] {
                const auto &sheets = m_doc->project().layout.sheets;
                if (m_sheet >= int(sheets.size()))
                    return;
                bool ok = false;
                const QString name = QInputDialog::getText(this, tr("Save as a favourite"), tr("Name"), QLineEdit::Normal,
                                                           tr("My %1").arg(sheets[size_t(m_sheet)].title.toLower()), &ok);
                if (ok && !name.trimmed().isEmpty())
                    saveFavouriteSheet(name.trimmed());
            })->setEnabled(!m_doc->project().layout.sheets.empty());
            const QStringList names = favouriteSheetNames();
            if (!names.isEmpty())
                menu->addSection(tr("Add a favourite after this sheet"));
            for (const QString &n : names)
                menu->addAction(n, this, [this, n] { addFavouriteSheet(n); });
            if (!names.isEmpty()) {
                QMenu *remove = menu->addMenu(tr("Remove a favourite"));
                for (const QString &n : names)
                    remove->addAction(n, this, [n] { removeFavouriteSheet(n); });
            }
        });
        fav->setMenu(menu);
        sheetButtons->addWidget(fav);
    }
    col->addLayout(sheetButtons);
    auto *usual = new QPushButton(tr("Lay out the usual set (with electrical)"), panel);
    usual->setToolTip(tr("Cover, site, floor plans, elevations, sections, schedules, foundation, framing, details, plumbing and HVAC, each filling its sheet"));
    connect(usual, &QPushButton::clicked, this, [this] { startUsualSet(true); });
    setup->addWidget(usual);
    setup->addWidget(presetSetButton(panel));  // layouttab_presets.cpp

    auto *sheetForm = new QFormLayout;
    sheetForm->setContentsMargins(0, 0, 0, 0);
    m_number = new QLineEdit(panel);
    m_title = new QLineEdit(panel);
    sheetForm->addRow(tr("Number"), m_number);
    sheetForm->addRow(tr("Title"), m_title);
    col->addLayout(sheetForm);
    connect(m_number, &QLineEdit::editingFinished, this, [this] {
        const QString t = m_number->text().trimmed();
        const int at = m_sheet;
        if (at < int(m_doc->project().layout.sheets.size()) && m_doc->project().layout.sheets[size_t(at)].number != t)
            edit(tr("Renumber sheet"), [at, t](LayoutSettings &s) { s.sheets[size_t(at)].number = t; });
    });
    connect(m_title, &QLineEdit::editingFinished, this, [this] {
        const QString t = m_title->text().trimmed();
        const int at = m_sheet;
        if (at < int(m_doc->project().layout.sheets.size()) && m_doc->project().layout.sheets[size_t(at)].title != t)
            edit(tr("Rename sheet"), [at, t](LayoutSettings &s) { s.sheets[size_t(at)].title = t; });
    });

    // What is on this sheet, by name: click one to select it on the sheet.
    m_onSheetLabel = new QLabel(panel);
    col->addWidget(m_onSheetLabel);
    m_onSheet = new QListWidget(panel);
    m_onSheet->setToolTip(tr("The drawings on this sheet. Click one to select it; Delete removes it from the sheet."));
    m_onSheet->setMaximumHeight(150);
    m_onSheet->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_onSheet->setTextElideMode(Qt::ElideRight);
    col->addWidget(m_onSheet);
    connect(m_onSheet, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!m_updating && row >= 0 && m_onSheet->item(row)->data(Qt::UserRole).isValid())
            selectView(m_onSheet->item(row)->data(Qt::UserRole).toInt());
    });
    auto *removeShortcut = new QShortcut(QKeySequence::Delete, m_onSheet);
    removeShortcut->setContext(Qt::WidgetShortcut);
    connect(removeShortcut, &QShortcut::activated, this, [this] {
        const int sheet = m_sheet, view = m_view;
        if (view < 0)
            return;
        edit(tr("Remove view"), [sheet, view](LayoutSettings &s) {
            if (sheet < int(s.sheets.size()) && view < int(s.sheets[size_t(sheet)].views.size()))
                s.sheets[size_t(sheet)].views.erase(s.sheets[size_t(sheet)].views.begin() + view);
        });
        selectView(-1);
    });

    // Views.
    auto *add = new QToolButton(panel);
    add->setText(tr("+ Add a drawing to this sheet"));
    add->setToolButtonStyle(Qt::ToolButtonTextOnly);
    add->setPopupMode(QToolButton::InstantPopup);
    add->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    add->setMenu(buildAddMenu(add));
    col->addWidget(add);

    m_viewBox = new QWidget(panel);
    auto *viewForm = new QFormLayout(m_viewBox);
    viewForm->setContentsMargins(0, 4, 0, 0);
    m_viewTitle = new QLineEdit(m_viewBox);
    m_viewTitle->setPlaceholderText(tr("The usual name"));
    viewForm->addRow(tr("View title"), m_viewTitle);
    m_showTitle = new QCheckBox(tr("Show title and scale"), m_viewBox);
    viewForm->addRow(QString(), m_showTitle);
    m_scale = new QComboBox(m_viewBox);
    m_scale->setToolTip(tr("The drawing's scale. \"Largest that fits\" picks the biggest standard scale that fits the frame."));
    viewForm->addRow(tr("Scale"), m_scale);
    m_level = new QComboBox(m_viewBox);
    viewForm->addRow(tr("Floor"), m_level);
    m_layerSet = new QComboBox(m_viewBox);
    m_layerSet->setToolTip(tr("Which layers this drawing shows: a layer set (Permit, Client copy, Electrical...) or the layers showing on screen"));
    viewForm->addRow(tr("Layers"), m_layerSet);
    m_clientColour = new QCheckBox(tr("Colour for the owner"), m_viewBox);
    m_clientColour->setToolTip(tr("Draw this plan in colour for a client: soft room colours, furniture and shadows"));
    viewForm->addRow(QString(), m_clientColour);
    auto *cropRow = new QHBoxLayout;
    auto *resetCrop = new QPushButton(tr("Centre"), m_viewBox);
    resetCrop->setToolTip(tr("Undo the cropping: centre the drawing in its frame again (Shift-drag inside a view to crop)"));
    auto *fill = new QPushButton(tr("Fill sheet"), m_viewBox);
    fill->setToolTip(tr("Make this view fill the drawing area of the sheet"));
    cropRow->addWidget(resetCrop);
    cropRow->addWidget(fill);
    viewForm->addRow(cropRow);
    auto *hint = new QLabel(tr("Drag a view to move it, its corner to resize it. Shift-drag inside it to crop. Wheel zooms the sheet; middle-drag pans."),
                            m_viewBox);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #8a847c; font-size: 11px;"));
    viewForm->addRow(hint);
    col->addWidget(m_viewBox);

    auto viewEdit = [this](const QString &text, std::function<void(LayoutView &)> fn) {
        const int sheet = m_sheet, view = m_view;
        if (view < 0)
            return;
        edit(text, [=](LayoutSettings &s) {
            if (sheet < int(s.sheets.size()) && view < int(s.sheets[size_t(sheet)].views.size()))
                fn(s.sheets[size_t(sheet)].views[size_t(view)]);
        });
    };
    connect(m_viewTitle, &QLineEdit::editingFinished, this, [this, viewEdit] {
        const QString t = m_viewTitle->text().trimmed();
        viewEdit(tr("Rename view"), [t](LayoutView &v) { v.title = t; });
    });
    connect(m_showTitle, &QCheckBox::toggled, this, [this, viewEdit](bool on) {
        if (!m_updating)
            viewEdit(tr("Show view title"), [on](LayoutView &v) { v.showTitle = on; });
    });
    connect(m_scale, &QComboBox::activated, this, [this] { chooseScale(m_sheet, m_view, m_scale->currentData().toInt()); });
    connect(m_clientColour, &QCheckBox::toggled, this, [this, viewEdit](bool on) {
        if (!m_updating)
            viewEdit(on ? tr("Colour the plan") : tr("Plan in black and white"), [on](LayoutView &v) { v.clientColour = on; });
    });
    connect(m_layerSet, &QComboBox::activated, this, [this, viewEdit] {
        const QString set = m_layerSet->currentData().toString();
        viewEdit(tr("Change view layers"), [set](LayoutView &v) { v.layerSet = set; });
    });
    connect(m_level, &QComboBox::activated, this, [this, viewEdit] {
        const Id level = m_level->currentData().toULongLong();
        viewEdit(tr("Change view floor"), [level](LayoutView &v) { v.level = level; });
    });
    connect(resetCrop, &QPushButton::clicked, this, [viewEdit, this] {
        viewEdit(tr("Centre view"), [](LayoutView &v) { v.panX = v.panY = 0; });
    });
    connect(fill, &QPushButton::clicked, this, [viewEdit, this] {
        const LayoutRect a = layoutDrawingArea(m_doc->project().layout);
        viewEdit(tr("Fill sheet"), [a](LayoutView &v) { v.x = a.x, v.y = a.y, v.w = a.w, v.h = a.h - 0.6; });
    });

    // Setting up the whole set, last.
    auto *setupLabel = new QLabel(tr("<b>Set up the plan set</b>"), panel);
    setupLabel->setContentsMargins(0, 10, 0, 0);
    col->addWidget(setupLabel);
    col->addLayout(setup);

    row->addWidget(panelScroll);
    // The sheet, with a bar to page through the set and see it at paper size.
    auto *right = new QWidget(this);
    auto *rightCol = new QVBoxLayout(right);
    rightCol->setContentsMargins(0, 0, 0, 0);
    rightCol->setSpacing(0);
    auto *pager = new QWidget(right);
    auto *pagerRow = new QHBoxLayout(pager);
    pagerRow->setContentsMargins(8, 3, 8, 3);
    auto tool = [&](const QString &text, const QString &tip) {
        auto *b = new QToolButton(pager);
        b->setText(text);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        pagerRow->addWidget(b);
        return b;
    };
    m_prev = tool(QStringLiteral("◀"), tr("The sheet before (Page Up)"));
    m_pageLabel = new QLabel(pager);
    m_pageLabel->setMinimumWidth(260);
    m_pageLabel->setAlignment(Qt::AlignCenter);
    pagerRow->addWidget(m_pageLabel);
    m_next = tool(QStringLiteral("▶"), tr("The next sheet (Page Down)"));
    pagerRow->addStretch(1);
    QToolButton *fit = tool(tr("Fit"), tr("The whole sheet in the window (0)"));
    QToolButton *actual = tool(tr("Paper size"), tr("The sheet at its real size: an inch on paper is an inch on the screen (1)"));
    // The scale, in plain sight: the selected view's, or the sheet's drawing's.
    auto *scaleLabel = new QLabel(tr("Scale"), pager);
    pagerRow->addWidget(scaleLabel);
    m_barScale = new QComboBox(pager);
    m_barScale->setMinimumWidth(170);
    m_barScale->setToolTip(tr("The drawing's scale on this sheet (the selected view's when one is selected). "
                              "Pick a standard scale or type your own; + and - step it; right-click a view for more."));
    pagerRow->addWidget(m_barScale);
    connect(m_barScale, &QComboBox::activated, this, [this] { chooseScale(m_sheet, scaleTarget(), m_barScale->currentData().toInt()); });
    pagerRow->addSpacing(12);
    m_zoomLabel = new QLabel(pager);
    m_zoomLabel->setMinimumWidth(110);
    pagerRow->addWidget(m_zoomLabel);
    QToolButton *pdfButton = tool(tr("Export PDF…"), tr("Print every sheet, this sheet or a range, exactly as shown, to a PDF"));
    rightCol->addWidget(pager);
    m_canvas = new LayoutCanvas(this);
    rightCol->addWidget(m_canvas, 1);
    row->addWidget(right, 1);
    connect(m_prev, &QToolButton::clicked, this, [this] { setCurrentSheet(m_sheet - 1); });
    connect(m_next, &QToolButton::clicked, this, [this] { setCurrentSheet(m_sheet + 1); });
    connect(fit, &QToolButton::clicked, m_canvas, &LayoutCanvas::zoomToFit);
    connect(actual, &QToolButton::clicked, m_canvas, &LayoutCanvas::zoomActualSize);
    connect(pdfButton, &QToolButton::clicked, this, &LayoutTab::exportPdfInteractive);
    connect(m_canvas, &LayoutCanvas::zoomChanged, this, [this](double ppi) {
        const double dpi = screen() ? screen()->physicalDotsPerInch() : 96.0;
        m_zoomLabel->setText(tr("%1% of paper size").arg(int(std::round(ppi / std::max(1.0, dpi) * 100))));
    });
    for (auto [key, step] : {std::pair{QKeySequence(Qt::Key_PageUp), -1}, std::pair{QKeySequence(Qt::Key_PageDown), 1}}) {
        auto *sc = new QShortcut(key, this);
        sc->setContext(Qt::WidgetWithChildrenShortcut);
        connect(sc, &QShortcut::activated, this, [this, step = step] { setCurrentSheet(m_sheet + step); });
    }

    connect(m_doc, &Document::changed, this, [this] {
        refresh();
        m_canvas->refit();
    });
    refresh();
}

LayoutTab::~LayoutTab() = default;

QMenu *LayoutTab::buildAddMenu(QWidget *parent)
{
    auto *menu = new QMenu(parent);
    auto add = [this](LayoutViewKind kind, const QString &arg = {}) {
        LayoutView v;
        v.kind = kind;
        v.arg = arg;
        addView(v);
    };
    // Rebuilt each time so the floors and details are current.
    connect(menu, &QMenu::aboutToShow, this, [this, menu, add] {
        menu->clear();
        const Project &p = m_doc->project();
        // Drawings already in the set say which sheet they are on, on the right of the menu.
        auto on = [&p](const QString &name, LayoutViewKind kind, const QString &arg = {}, Id level = 0) {
            LayoutView v;
            v.kind = kind, v.arg = arg, v.level = level;
            const QString where = layoutDrawingSheets(p, v);
            return where.isEmpty() ? name : QStringLiteral("%1\t✓ %2").arg(name, where);
        };
        auto planItem = [&](const QString &name, LayoutViewKind kind) {
            if (p.levels().size() <= 1) {
                menu->addAction(on(name, kind), this, [add, kind] { add(kind); });
                return;
            }
            QMenu *sub = menu->addMenu(name);
            for (const Level &l : p.levels()) {
                const Id id = l.id;
                sub->addAction(on(l.name, kind, {}, id), this, [this, kind, id] {
                    LayoutView v;
                    v.kind = kind;
                    v.level = id;
                    addView(v);
                });
            }
        };
        planItem(tr("Floor plan"), LayoutViewKind::Plan);
        menu->addAction(on(tr("Site plan"), LayoutViewKind::Site), this, [add] { add(LayoutViewKind::Site); });
        menu->addAction(on(tr("Foundation plan"), LayoutViewKind::Foundation), this, [add] { add(LayoutViewKind::Foundation); });
        planItem(tr("Framing plan"), LayoutViewKind::Framing);
        planItem(tr("Plumbing plan"), LayoutViewKind::Plumbing);
        planItem(tr("Heating and cooling plan"), LayoutViewKind::Hvac);
        planItem(tr("Electrical plan"), LayoutViewKind::Electrical);
        planItem(tr("Room sizes"), LayoutViewKind::RoomSizes);
        QMenu *elev = menu->addMenu(tr("Elevation"));
        for (const auto &[f, name] : {std::pair{"S", tr("Front")}, std::pair{"N", tr("Back")}, std::pair{"W", tr("Left")}, std::pair{"E", tr("Right")}}) {
            const QString facing = QString::fromLatin1(f);
            elev->addAction(on(name, LayoutViewKind::Elevation, facing), this, [add, facing] { add(LayoutViewKind::Elevation, facing); });
        }
        menu->addAction(on(tr("Building section"), LayoutViewKind::Section), this, [add] { add(LayoutViewKind::Section); });
        menu->addAction(on(tr("Wall section"), LayoutViewKind::WallSection), this, [add] { add(LayoutViewKind::WallSection); });
        QMenu *details = menu->addMenu(tr("Construction detail"));
        const QStringList suggested = suggestedDetails(p);
        if (!suggested.isEmpty()) {
            QMenu *sub = details->addMenu(tr("Suggested for this plan"));
            for (const QString &id : suggested)
                if (const DetailInfo *d = detailInfo(id))
                    sub->addAction(on(QStringLiteral("%1  %2").arg(d->id, d->title), LayoutViewKind::Detail, id), this, [add, id] { add(LayoutViewKind::Detail, id); });
            details->addSeparator();
        }
        std::map<QString, QMenu *> byCategory;
        for (const DetailInfo &d : detailCatalog()) {
            if (!detailIsDrawn(d.id))
                continue;
            QMenu *&sub = byCategory[d.category];
            if (!sub)
                sub = details->addMenu(d.category);
            const QString id = d.id;
            sub->addAction(on(QStringLiteral("%1  %2").arg(d.id, d.title), LayoutViewKind::Detail, id), this, [add, id] { add(LayoutViewKind::Detail, id); });
        }
        menu->addSeparator();
        menu->addAction(on(tr("3D view"), LayoutViewKind::Picture3D), this, [add] { add(LayoutViewKind::Picture3D); });
        QMenu *schedules = menu->addMenu(tr("Schedules"));
        for (const auto &[key, name] : schedulePartNames()) {
            const QString k = key;
            schedules->addAction(on(name, LayoutViewKind::Schedules, k), this, [add, k] { add(LayoutViewKind::Schedules, k); });
        }
        schedules->addSeparator();
        schedules->addAction(on(tr("All schedules together"), LayoutViewKind::Schedules), this, [add] { add(LayoutViewKind::Schedules); });
        menu->addAction(on(tr("General notes"), LayoutViewKind::Notes), this, [add] { add(LayoutViewKind::Notes); });
        menu->addAction(on(tr("Electrical notes"), LayoutViewKind::Notes, QStringLiteral("electrical")), this, [add] { add(LayoutViewKind::Notes, QStringLiteral("electrical")); });
        menu->addAction(on(tr("Sheet index"), LayoutViewKind::SheetList), this, [add] { add(LayoutViewKind::SheetList); });
        menu->addSeparator();
        menu->addAction(tr("Text…"), this, [this] {
            bool ok = false;
            const QString t = QInputDialog::getMultiLineText(this, tr("Add text"), tr("Text"), QString(), &ok);
            if (!ok || t.trimmed().isEmpty())
                return;
            LayoutView v;
            v.kind = LayoutViewKind::Text;
            v.arg = t;
            v.w = 4, v.h = 2;
            addView(v);
        });
        menu->addAction(tr("Picture or scanned drawing…"), this, [this] {
            const QString path = QFileDialog::getOpenFileName(this, tr("Insert a picture or drawing"), QString(),
                                                              tr("Images (*.png *.jpg *.jpeg *.bmp *.gif *.tif *.tiff)"));
            if (path.isEmpty())
                return;
            QImage img(path);
            if (img.isNull()) {
                QMessageBox::warning(this, tr("Could not open picture"), tr("%1 is not a picture HewnHome can read.").arg(path));
                return;
            }
            if (img.width() > 3000 || img.height() > 3000)
                img = img.scaled(3000, 3000, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            QByteArray bytes;
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::WriteOnly);
            img.save(&buffer, "PNG");
            LayoutView v;
            v.kind = LayoutViewKind::Image;
            v.arg = QString::fromLatin1(bytes.toBase64());
            v.title = QFileInfo(path).completeBaseName();
            v.showTitle = false;
            addView(v);
        });
    });
    return menu;
}

void LayoutTab::addView(LayoutView v)
{
    if (m_doc->project().layout.sheets.empty())
        edit(tr("Add sheet"), [](LayoutSettings &s) {
            s.sheets.push_back({QStringLiteral("A1"), QObject::tr("New sheet"), {}});
        });
    const LayoutRect a = layoutDrawingArea(m_doc->project().layout);
    if (v.kind != LayoutViewKind::Text) {
        v.w = snap(a.w / 2 - 0.3), v.h = snap(a.h / 2 - 0.75);
        if (isPlanKind(v.kind) || v.kind == LayoutViewKind::Section)
            v.w = snap(a.w * 0.65), v.h = snap(a.h * 0.75);
    }
    v.x = snap(a.x + (a.w - v.w) / 2), v.y = snap(a.y + (a.h - v.h) / 2);
    const int at = std::min(m_sheet, int(m_doc->project().layout.sheets.size()) - 1);
    edit(tr("Add view"), [at, v](LayoutSettings &s) { s.sheets[size_t(at)].views.push_back(v); });
    m_sheet = at;
    selectView(int(m_doc->project().layout.sheets[size_t(at)].views.size()) - 1);
}

void LayoutTab::edit(const QString &text, const std::function<void(LayoutSettings &)> &change)
{
    const Project before = m_doc->project();
    change(m_doc->project().layout);
    if (m_doc->project().layout == before.layout)
        return;
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, text, before, m_doc->project()));
    m_doc->notifyChanged();
}

void LayoutTab::startUsualSet(bool ask)
{
    const Project &p = m_doc->project();
    if (ask && !p.layout.sheets.empty() &&
        QMessageBox::question(this, tr("Lay out the usual set"),
                              tr("Replace the %n sheet(s) laid out now with the usual set?", nullptr, int(p.layout.sheets.size()))) !=
            QMessageBox::Yes)
        return;
    LayoutSettings s = p.layout;
    if (s.sheets.empty() && s.tmpl == LayoutTemplate()) {
        // A new layout starts from the saved template, unless one was set up already.
        s.tmpl = defaultTemplate(&s.paper, &s.landscape);
    }
    s.sheets = defaultLayoutSheets(p, s);
    s.autoBase = {};  // not the plan set's own layout: "Lay out again" matches sheets by number
    edit(tr("Lay out the usual set"), [s](LayoutSettings &l) { l = s; });
    setCurrentSheet(0);
    m_canvas->zoomToFit();
}

LayoutPaintContext LayoutTab::paintContext()
{
    LayoutPaintContext ctx;
    ctx.project = &m_doc->project();
    ctx.scene = m_scene.get();
    ctx.title = jobTitle();
    ctx.pictures = m_pictures;
    return ctx;
}

bool LayoutTab::exportPdf(const QString &path, QString *error, const std::vector<int> &sheets)
{
    if (m_printPicturesFn) {
        std::vector<QImage> pics = m_printPicturesFn();
        if (!pics.empty())
            m_pictures = std::move(pics);
    }
    if (m_pictures.empty() && m_picturesFn)
        m_pictures = m_picturesFn();
    // Pictures for the PDF are drawn larger than the screen's.
    return exportLayoutPdf(paintContext(), path, error, sheets);
}

void LayoutTab::setExportHooks(std::function<bool()> before, std::function<void(const QString &)> after)
{
    m_beforeExport = std::move(before);
    m_afterExport = std::move(after);
}

QString LayoutTab::jobTitle() const
{
    const QString file = QFileInfo(m_doc->filePath()).completeBaseName();
    return file.isEmpty() ? tr("Untitled") : file;
}

void LayoutTab::editProject(const QString &text, const std::function<void(Project &)> &change)
{
    const Project before = m_doc->project();
    change(m_doc->project());
    if (m_doc->project().planSet == before.planSet && m_doc->project().layout == before.layout && m_doc->project().info == before.info &&
        m_doc->project().otherLayouts == before.otherLayouts)
        return;  // nothing the sheets show changed
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, text, before, m_doc->project()));
    m_doc->notifyChanged();
}

void LayoutTab::startPlanSet(bool ask)
{
    const Project &p = m_doc->project();
    if (ask && !p.layout.sheets.empty() &&
        QMessageBox::question(this, tr("Lay out the plan set again"),
                              tr("Lay out all %n sheet(s) again from the plan set settings? Views you moved, resized or added go back to where the plan set puts them.",
                                 nullptr, int(p.layout.sheets.size()))) != QMessageBox::Yes)
        return;
    LayoutSettings s = planSetLayout(p, jobTitle(), true);
    s.name = p.layout.name;
    stampLayoutBase(s);  // what "Lay out again" compares your changes with
    edit(tr("Lay out the plan set"), [s](LayoutSettings &l) { l = s; });
    setCurrentSheet(0);
    m_canvas->zoomToFit();
}

void LayoutTab::showPlanSet()
{
    if (m_doc->project().layout.sheets.empty())
        startPlanSet(false);
    m_canvas->setFocus();
}

void LayoutTab::editPlanSetSettings()
{
    PlanSetDialog dialog(m_doc->project(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const PlanSetSettings next = dialog.settings();
    const Project &p = m_doc->project();
    // The sheets only need laying out again when the paper or the list changes;
    // title block words and notes show on the sheets as they are.
    const bool relayout = p.layout.sheets.empty() || next.paper != p.planSet.paper || next.sheets != p.planSet.sheets;
    Project after = p;
    after.planSet = next;
    if (relayout) {
        // Laid out again from the new list, keeping what was changed on the sheets.
        LayoutSettings fresh = planSetLayout(after, jobTitle(), true);
        if (p.layout.sheets.empty()) {
            fresh.name = p.layout.name;
            stampLayoutBase(fresh);
            after.layout = fresh;
        } else {
            after.layout = mergeLayout(p.layout, fresh);
        }
    }
    editProject(tr("Change plan set"), [after](Project &pr) {
        pr.planSet = after.planSet;
        pr.layout = after.layout;
    });
    setCurrentSheet(std::min(m_sheet, int(m_doc->project().layout.sheets.size()) - 1));
    m_canvas->refit();
}

void LayoutTab::editTitleBlock()
{
    const PlanSetSettings &ps = m_doc->project().planSet;
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Title block"));
    auto *form = new QFormLayout(&dlg);
    auto *intro = new QLabel(tr("These words go in the title block on every sheet."), &dlg);
    intro->setWordWrap(true);
    form->addRow(intro);
    auto line = [&](const QString &label, const QString &value, const QString &placeholder) {
        auto *e = new QLineEdit(value, &dlg);
        e->setPlaceholderText(placeholder);
        e->setMinimumWidth(320);
        form->addRow(label, e);
        return e;
    };
    QLineEdit *company = line(tr("Company"), ps.company, tr("Your company or name"));
    QLineEdit *designer = line(tr("Drawn by"), ps.designer, tr("Designer"));
    QLineEdit *contact = line(tr("Phone / licence"), ps.contact, tr("Phone, email or licence number"));
    QLineEdit *project = line(tr("Project"), ps.projectName, jobTitle());
    QLineEdit *client = line(tr("Client"), ps.client, tr("Owner's name"));
    QLineEdit *address = line(tr("Site address"), ps.address, tr("Street, city, state"));
    QLineEdit *revision = line(tr("Revision"), ps.revision, tr("Issued"));
    QLineEdit *date = line(tr("Date"), ps.date, tr("Today"));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const QStringList v = {company->text().trimmed(), designer->text().trimmed(), contact->text().trimmed(), project->text().trimmed(),
                           client->text().trimmed(), address->text().trimmed(), revision->text().trimmed(), date->text().trimmed()};
    editProject(tr("Edit title block"), [v](Project &pr) {
        PlanSetSettings &s = pr.planSet;
        s.company = v[0], s.designer = v[1], s.contact = v[2], s.projectName = v[3];
        s.client = v[4], s.address = v[5], s.revision = v[6], s.date = v[7];
    });
}

void LayoutTab::sendView(LayoutView v, int sheet, const QString &newTitle)
{
    const LayoutSettings &l = m_doc->project().layout;
    const LayoutRect a = layoutDrawingArea(l);
    const double titleRoom = v.showTitle ? 0.55 : 0.0;
    if (sheet < 0 || sheet >= int(l.sheets.size())) {
        // A new sheet at the end, numbered after the last of its series; the view fills it.
        const QString prefix = isPlanKind(v.kind) && v.kind != LayoutViewKind::Plan && v.kind != LayoutViewKind::Site
                                   ? (v.kind == LayoutViewKind::Plumbing ? QStringLiteral("P") : v.kind == LayoutViewKind::Hvac ? QStringLiteral("M")
                                      : v.kind == LayoutViewKind::Electrical ? QStringLiteral("E") : QStringLiteral("S"))
                                   : QStringLiteral("A");
        bool dashed = l.tmpl.style == TitleBlockStyle::PlanSet;
        int last = 0;
        for (const LayoutSheet &sh : l.sheets) {
            if (!sh.number.startsWith(prefix))
                continue;
            QString rest = sh.number.mid(prefix.size());
            if (rest.startsWith(QLatin1Char('-'))) {
                dashed = true;
                rest = rest.mid(1);
            }
            bool ok = false;
            const int n = rest.section(QLatin1Char(' '), 0, 0).toInt(&ok);
            if (ok)
                last = std::max(last, n);
        }
        LayoutSheet sh;
        sh.number = prefix + (dashed ? QStringLiteral("-") : QString()) + QStringLiteral("%1").arg(last + 1, dashed ? 1 : l.tmpl.numberDigits, 10, QLatin1Char('0'));
        sh.title = newTitle.trimmed().isEmpty() ? layoutViewTitle(m_doc->project(), v) : newTitle.trimmed();
        if (sh.title.isEmpty())
            sh.title = tr("New sheet");
        v.x = a.x, v.y = a.y, v.w = a.w, v.h = a.h - titleRoom;
        sh.views.push_back(v);
        edit(tr("Send %1 to the plan set").arg(sh.title), [sh](LayoutSettings &s) { s.sheets.push_back(sh); });
        setCurrentSheet(int(m_doc->project().layout.sheets.size()) - 1);
        selectView(0);
        return;
    }
    // On a sheet with drawings: the first quarter of the sheet nothing covers, else the middle.
    const auto &views = l.sheets[size_t(sheet)].views;
    v.w = snap(a.w / 2 - 0.3), v.h = snap(a.h / 2 - 0.3 - titleRoom);
    if (views.empty()) {
        v.x = a.x, v.y = a.y, v.w = a.w, v.h = a.h - titleRoom;
    } else {
        v.x = snap(a.x + (a.w - v.w) / 2), v.y = snap(a.y + (a.h - v.h) / 2);
        for (int cell = 0; cell < 4; ++cell) {
            const QRectF r(a.x + (cell % 2) * a.w / 2 + 0.15, a.y + (cell / 2) * a.h / 2 + 0.15, v.w, v.h + titleRoom);
            const bool free = std::none_of(views.begin(), views.end(), [&](const LayoutView &o) {
                return r.intersects(QRectF(o.x, o.y, o.w, o.h + (o.showTitle ? 0.5 : 0)));
            });
            if (free) {
                v.x = r.x(), v.y = r.y();
                break;
            }
        }
    }
    edit(tr("Send %1 to the plan set").arg(layoutViewTitle(m_doc->project(), v)),
         [sheet, v](LayoutSettings &s) { s.sheets[size_t(sheet)].views.push_back(v); });
    setCurrentSheet(sheet);
    selectView(int(m_doc->project().layout.sheets[size_t(sheet)].views.size()) - 1);
}

void LayoutTab::editGeneralNotes()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("General notes"));
    auto *col = new QVBoxLayout(&dlg);
    auto *intro = new QLabel(tr("One note a line. Leave it empty for the standard notes."), &dlg);
    col->addWidget(intro);
    auto *text = new QPlainTextEdit(&dlg);
    const QString notes = m_doc->project().planSet.generalNotes;
    text->setPlainText(notes.trimmed().isEmpty() ? generalNotes(m_doc->project()).join(QLatin1Char('\n')) : notes);
    text->setMinimumSize(560, 260);
    col->addWidget(text, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QPushButton *standard = buttons->addButton(tr("Standard notes"), QDialogButtonBox::ResetRole);
    connect(standard, &QPushButton::clicked, &dlg, [text] { text->setPlainText(standardGeneralNotes().join(QLatin1Char('\n'))); });
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    col->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return;
    QString t = text->toPlainText().trimmed();
    if (t == standardGeneralNotes().join(QLatin1Char('\n')))
        t.clear();  // the standard notes, kept up to date
    editProject(tr("Edit general notes"), [t](Project &pr) { pr.planSet.generalNotes = t; });
}

void LayoutTab::editTemplate()
{
    Project &p = m_doc->project();
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Sheet template"));
    auto *form = new QFormLayout(&dlg);
    LayoutSettings s = p.layout;
    const PlanSetSettings &ps = p.planSet;
    auto *name = new QLineEdit(s.tmpl.name, &dlg);
    auto *where = new QComboBox(&dlg);
    where->addItem(tr("Strip down the right side"), int(TitleBlockStyle::Right));
    where->addItem(tr("Strip across the bottom"), int(TitleBlockStyle::Bottom));
    where->addItem(tr("Header across the top, number bottom right"), int(TitleBlockStyle::Header));
    where->addItem(tr("Plan set strip across the bottom"), int(TitleBlockStyle::PlanSet));
    auto *size = new QDoubleSpinBox(&dlg);
    size->setRange(0.75, 6);
    size->setSingleStep(0.25);
    size->setSuffix(QStringLiteral("\""));
    auto *border = new QComboBox(&dlg);
    border->addItem(tr("None"), int(BorderStyle::None));
    border->addItem(tr("Single line"), int(BorderStyle::Single));
    border->addItem(tr("Double line"), int(BorderStyle::Double));
    border->addItem(tr("Double lines past the corners"), int(BorderStyle::Crossed));
    auto *margin = new QDoubleSpinBox(&dlg);
    margin->setRange(0.125, 2);
    margin->setSingleStep(0.125);
    margin->setSuffix(QStringLiteral("\""));
    auto *firm = new QLineEdit(&dlg);
    firm->setPlaceholderText(ps.company.isEmpty() ? tr("Your company") : ps.company);
    auto *firm2 = new QPlainTextEdit(&dlg);
    firm2->setPlaceholderText(tr("Address, phone, website"));
    firm2->setFixedHeight(52);
    auto *index = new QCheckBox(tr("List the sheets in the title block"), &dlg);
    auto *bubbles = new QCheckBox(tr("View titles with a numbered bubble (plain underlined titles when off)"), &dlg);
    // Logo.
    QByteArray logo = s.tmpl.logo;
    auto *logoPreview = new QLabel(&dlg);
    logoPreview->setFixedSize(160, 56);
    logoPreview->setAlignment(Qt::AlignCenter);
    logoPreview->setStyleSheet(QStringLiteral("background: white; border: 1px solid #888;"));
    auto showLogo = [&] {
        QImage img;
        img.loadFromData(logo);
        logoPreview->setPixmap(img.isNull() ? QPixmap() : QPixmap::fromImage(img.scaled(156, 52, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        logoPreview->setText(img.isNull() ? tr("No logo") : QString());
    };
    auto *pickLogo = new QPushButton(tr("Choose…"), &dlg);
    auto *clearLogo = new QPushButton(tr("Remove"), &dlg);
    auto *logoRow = new QHBoxLayout;
    logoRow->addWidget(logoPreview);
    logoRow->addWidget(pickLogo);
    logoRow->addWidget(clearLogo);
    connect(pickLogo, &QPushButton::clicked, &dlg, [&] {
        const QString path = QFileDialog::getOpenFileName(&dlg, tr("Company logo"), QString(), tr("Images (*.png *.jpg *.jpeg *.bmp *.svg)"));
        if (path.isEmpty())
            return;
        QImage img(path);
        if (img.isNull()) {
            QMessageBox::warning(&dlg, tr("Could not open logo"), tr("%1 is not a picture HewnHome can read.").arg(path));
            return;
        }
        if (img.width() > 1600 || img.height() > 1600)
            img = img.scaled(1600, 1600, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QBuffer buffer(&logo);
        logo.clear();
        buffer.open(QIODevice::WriteOnly);
        img.save(&buffer, "PNG");
        showLogo();
    });
    connect(clearLogo, &QPushButton::clicked, &dlg, [&] {
        logo.clear();
        showLogo();
    });
    auto *watermark = new QCheckBox(tr("Repeat the logo faintly across each sheet"), &dlg);
    auto *opacity = new QSpinBox(&dlg);
    opacity->setRange(2, 30);
    opacity->setSuffix(QStringLiteral("%"));
    auto *wmRow = new QHBoxLayout;
    wmRow->addWidget(watermark);
    wmRow->addWidget(opacity);
    // Fonts and colours.
    auto *titleFont = new QFontComboBox(&dlg);
    auto *bodyFont = new QFontComboBox(&dlg);
    auto *titleUsual = new QCheckBox(tr("Usual"), &dlg);
    auto *bodyUsual = new QCheckBox(tr("Usual"), &dlg);
    auto fontRow = [&](QFontComboBox *box, QCheckBox *usual) {
        auto *row = new QHBoxLayout;
        row->addWidget(box, 1);
        row->addWidget(usual);
        connect(usual, &QCheckBox::toggled, box, [box](bool on) { box->setEnabled(!on); });
        return row;
    };
    auto *textScale = new QSpinBox(&dlg);
    textScale->setRange(50, 300);
    textScale->setSuffix(QStringLiteral("%"));
    QString lineColor = s.tmpl.lineColor, accentColor = s.tmpl.accentColor;
    QString dimColor = s.tmpl.dimensionColor.isEmpty() ? QStringLiteral("#57534e") : s.tmpl.dimensionColor;
    auto colorButton = [&](QString *value) {
        auto *b = new QPushButton(&dlg);
        auto paint = [b, value] { b->setStyleSheet(QStringLiteral("background: %1; min-width: 60px; min-height: 18px;").arg(*value)); };
        paint();
        connect(b, &QPushButton::clicked, &dlg, [&dlg, value, paint] {
            const QColor c = QColorDialog::getColor(QColor(*value), &dlg);
            if (c.isValid()) {
                *value = c.name();
                paint();
            }
        });
        return b;
    };
    auto *lineButton = colorButton(&lineColor);
    auto *accentButton = colorButton(&accentColor);
    auto *dimButton = colorButton(&dimColor);
    dimButton->setToolTip(tr("Dimension lines and numbers in the drawings on every sheet"));
    auto *weight = new QDoubleSpinBox(&dlg);
    weight->setRange(0.25, 4);
    weight->setSingleStep(0.25);
    weight->setSuffix(QStringLiteral(" x"));
    auto *digits = new QComboBox(&dlg);
    digits->addItem(QStringLiteral("A1, A2 …"), 1);
    digits->addItem(QStringLiteral("A01, A02 …"), 2);
    // How the drawings are drafted.
    auto *weights = new QCheckBox(tr("Drafter's line weights: heavy walls, medium doors, fine dimensions"), &dlg);
    auto *poche = new QCheckBox(tr("Fill walls by type (solid outside walls; hatched new work on remodels)"), &dlg);
    auto *fixedText = new QCheckBox(tr("Same text size at any scale (3/32\" notes, 1/8\" labels)"), &dlg);
    auto *callouts = new QCheckBox(tr("Name the materials on elevations with arrows"), &dlg);
    auto *pdfLayers = new QCheckBox(tr("PDF layers the builder can turn off (dimensions, electrical, furniture…)"), &dlg);
    auto *mark = new QComboBox(&dlg);
    mark->addItem(tr("Slash ticks"), 0);
    mark->addItem(tr("Arrows"), 1);
    mark->addItem(tr("Dots"), 2);
    auto *textAbove = new QCheckBox(tr("Numbers above the line"), &dlg);
    auto *markRow = new QHBoxLayout;
    markRow->addWidget(mark);
    markRow->addWidget(textAbove, 1);

    auto write = [&](const LayoutTemplate &t) {
        name->setText(t.name);
        where->setCurrentIndex(where->findData(int(t.style)));
        size->setValue(t.titleBlockSize);
        border->setCurrentIndex(border->findData(int(t.border)));
        margin->setValue(t.margin);
        firm->setText(t.firmName);
        firm2->setPlainText(t.firmLine2);
        index->setChecked(t.showSheetList);
        bubbles->setChecked(t.titleBubbles);
        logo = t.logo;
        showLogo();
        watermark->setChecked(t.watermark);
        opacity->setValue(int(std::lround(t.watermarkOpacity * 100)));
        titleUsual->setChecked(t.titleFont.isEmpty());
        bodyUsual->setChecked(t.bodyFont.isEmpty());
        titleFont->setEnabled(!t.titleFont.isEmpty());
        bodyFont->setEnabled(!t.bodyFont.isEmpty());
        if (!t.titleFont.isEmpty())
            titleFont->setCurrentFont(QFont(t.titleFont));
        if (!t.bodyFont.isEmpty())
            bodyFont->setCurrentFont(QFont(t.bodyFont));
        textScale->setValue(int(std::lround(t.textScale * 100)));
        lineColor = t.lineColor, accentColor = t.accentColor;
        lineButton->setStyleSheet(QStringLiteral("background: %1; min-width: 60px; min-height: 18px;").arg(lineColor));
        accentButton->setStyleSheet(QStringLiteral("background: %1; min-width: 60px; min-height: 18px;").arg(accentColor));
        dimColor = t.dimensionColor.isEmpty() ? QStringLiteral("#57534e") : t.dimensionColor;
        dimButton->setStyleSheet(QStringLiteral("background: %1; min-width: 60px; min-height: 18px;").arg(dimColor));
        weight->setValue(t.lineWeight);
        digits->setCurrentIndex(t.numberDigits >= 2 ? 1 : 0);
        weights->setChecked(t.drafterWeights);
        poche->setChecked(t.wallPoche);
        fixedText->setChecked(t.fixedTextHeights);
        callouts->setChecked(t.materialCallouts);
        pdfLayers->setChecked(t.pdfLayers);
        mark->setCurrentIndex(std::clamp(t.dimensionMark, 0, 2));
        textAbove->setChecked(t.dimensionTextAbove);
    };
    auto read = [&]() {
        s.tmpl.name = name->text().trimmed();
        s.tmpl.style = TitleBlockStyle(where->currentData().toInt());
        s.tmpl.titleBlockSize = size->value();
        s.tmpl.border = BorderStyle(border->currentData().toInt());
        s.tmpl.margin = margin->value();
        s.tmpl.firmName = firm->text().trimmed();
        s.tmpl.firmLine2 = firm2->toPlainText().trimmed();
        s.tmpl.showSheetList = index->isChecked();
        s.tmpl.titleBubbles = bubbles->isChecked();
        s.tmpl.logo = logo;
        s.tmpl.watermark = watermark->isChecked();
        s.tmpl.watermarkOpacity = opacity->value() / 100.0;
        s.tmpl.titleFont = titleUsual->isChecked() ? QString() : titleFont->currentFont().family();
        s.tmpl.bodyFont = bodyUsual->isChecked() ? QString() : bodyFont->currentFont().family();
        s.tmpl.textScale = textScale->value() / 100.0;
        s.tmpl.lineColor = lineColor;
        s.tmpl.accentColor = accentColor;
        s.tmpl.dimensionColor = QColor(dimColor) == QColor(QStringLiteral("#57534e")) ? QString() : dimColor;
        s.tmpl.lineWeight = weight->value();
        s.tmpl.numberDigits = digits->currentData().toInt();
        s.tmpl.drafterWeights = weights->isChecked();
        s.tmpl.wallPoche = poche->isChecked();
        s.tmpl.fixedTextHeights = fixedText->isChecked();
        s.tmpl.materialCallouts = callouts->isChecked();
        s.tmpl.pdfLayers = pdfLayers->isChecked();
        s.tmpl.dimensionMark = mark->currentData().toInt();
        s.tmpl.dimensionTextAbove = textAbove->isChecked();
    };
    write(s.tmpl);
    // A header wants less height than a strip wants width.
    connect(where, &QComboBox::activated, &dlg, [&] {
        const auto st = TitleBlockStyle(where->currentData().toInt());
        size->setValue(st == TitleBlockStyle::Right ? 2.75 : st == TitleBlockStyle::Bottom ? 1.75 : st == TitleBlockStyle::PlanSet ? 1.0 : 1.5);
    });

    form->addRow(tr("Template name"), name);
    form->addRow(tr("Title block"), where);
    form->addRow(tr("Title block size"), size);
    form->addRow(tr("Border"), border);
    form->addRow(tr("Margin"), margin);
    form->addRow(tr("Logo"), logoRow);
    form->addRow(QString(), wmRow);
    form->addRow(tr("Firm name"), firm);
    form->addRow(tr("Firm details"), firm2);
    form->addRow(QString(), index);
    form->addRow(QString(), bubbles);
    form->addRow(tr("Title font"), fontRow(titleFont, titleUsual));
    form->addRow(tr("Text font"), fontRow(bodyFont, bodyUsual));
    form->addRow(tr("Text size"), textScale);
    form->addRow(tr("Line colour"), lineButton);
    form->addRow(tr("Name and number colour"), accentButton);
    form->addRow(tr("Dimension colour"), dimButton);
    form->addRow(tr("Line weight"), weight);
    form->addRow(tr("Sheet numbers"), digits);
    form->addRow(tr("Drafting"), weights);
    form->addRow(QString(), poche);
    form->addRow(QString(), fixedText);
    form->addRow(QString(), callouts);
    form->addRow(QString(), pdfLayers);
    form->addRow(tr("Dimension ends"), markRow);
    auto *info = new QPushButton(tr("Project information…"), &dlg);
    info->setToolTip(tr("Owner, address, permits, code and loads, team: shown in the title block and on the cover"));
    connect(info, &QPushButton::clicked, &dlg, [this] { editProjectInfo(m_doc, this); });
    form->addRow(info);

    auto *files = new QHBoxLayout;
    auto *saveDefault = new QPushButton(tr("Save as my default"), &dlg);
    saveDefault->setToolTip(tr("New plan sets start from this template and paper"));
    auto *useDefault = new QPushButton(tr("Use my default"), &dlg);
    auto *saveFile = new QPushButton(tr("Save to file…"), &dlg);
    auto *loadFile = new QPushButton(tr("Load…"), &dlg);
    files->addWidget(saveDefault);
    files->addWidget(useDefault);
    files->addWidget(saveFile);
    files->addWidget(loadFile);
    form->addRow(files);
    connect(saveDefault, &QPushButton::clicked, &dlg, [&] {
        read();
        saveDefaultTemplate(s.tmpl, s.paper, s.landscape);
    });
    connect(useDefault, &QPushButton::clicked, &dlg, [&] { write(defaultTemplate(&s.paper, &s.landscape)); });
    connect(saveFile, &QPushButton::clicked, &dlg, [&] {
        read();
        QString path = QFileDialog::getSaveFileName(&dlg, tr("Save template"), s.tmpl.name + QStringLiteral(".hewnsheet"),
                                                    tr("HewnHome sheet template (*.hewnsheet)"));
        if (path.isEmpty())
            return;
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(layoutTemplateToJson(s.tmpl, s.paper, s.landscape)).toJson()) < 0)
            QMessageBox::warning(&dlg, tr("Could not save template"), f.errorString());
    });
    connect(loadFile, &QPushButton::clicked, &dlg, [&] {
        const QString path = QFileDialog::getOpenFileName(&dlg, tr("Load template"), QString(), tr("HewnHome sheet template (*.hewnsheet)"));
        if (path.isEmpty())
            return;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(&dlg, tr("Could not open template"), f.errorString());
            return;
        }
        write(layoutTemplateFromJson(QJsonDocument::fromJson(f.readAll()).object(), &s.paper, &s.landscape));
    });
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return;
    read();
    const int digitsBefore = p.layout.tmpl.numberDigits;
    edit(tr("Change sheet template"), [&](LayoutSettings &l) {
        const LayoutSettings before = l;
        l.tmpl = s.tmpl;
        l.paper = s.paper;
        l.landscape = s.landscape;
        refitLayoutViews(l, before);
        // Sheet numbers follow A1 / A01.
        if (digitsBefore != l.tmpl.numberDigits)
            for (LayoutSheet &sh : l.sheets) {
                int i = 0;
                while (i < sh.number.size() && !sh.number[i].isDigit())
                    ++i;
                bool ok = false;
                const int n = sh.number.mid(i).toInt(&ok);
                if (ok)
                    sh.number = sh.number.left(i) + QStringLiteral("%1").arg(n, l.tmpl.numberDigits, 10, QLatin1Char('0'));
            }
    });
}

void LayoutTab::setCurrentSheet(int index)
{
    const int count = int(m_doc->project().layout.sheets.size());
    index = std::clamp(index, 0, std::max(0, count - 1));
    if (index != m_sheet)
        m_view = -1;
    m_sheet = index;
    refresh();
    m_canvas->markDirty();
}

void LayoutTab::selectView(int index)
{
    m_view = index;
    refreshViewControls();
    m_canvas->update();
}

void LayoutTab::showEvent(QShowEvent *)
{
    if (m_picturesFn) {
        std::vector<QImage> pics = m_picturesFn();
        if (!pics.empty()) {
            m_pictures = std::move(pics);
            m_canvas->markDirty();
        }
    }
}

void LayoutTab::refresh()
{
    m_updating = true;
    const LayoutSettings &s = m_doc->project().layout;
    m_sheet = std::clamp(m_sheet, 0, std::max(0, int(s.sheets.size()) - 1));
    m_paper->setCurrentIndex(std::max(0, m_paper->findData(layoutPaper(s.paper).key)));
    m_landscape->setChecked(s.landscape);
    m_sheets->clear();
    for (const LayoutSheet &sh : s.sheets) {
        auto *item = new QListWidgetItem(QStringLiteral("%1   %2").arg(sh.number, sh.title), m_sheets);
        QStringList names;
        for (const LayoutView &v : sh.views)
            if (const QString n = onSheetName(m_doc->project(), v); !n.isEmpty())
                names << n;
        item->setToolTip(names.isEmpty() ? tr("Nothing on this sheet yet") : names.join(QLatin1Char('\n')));
        if (sh.views.empty())
            item->setForeground(QColor(0x8a, 0x84, 0x7c));
    }
    if (!s.sheets.empty())
        m_sheets->setCurrentRow(m_sheet);
    const bool any = !s.sheets.empty();
    m_number->setEnabled(any);
    m_title->setEnabled(any);
    m_number->setText(any ? s.sheets[size_t(m_sheet)].number : QString());
    m_title->setText(any ? s.sheets[size_t(m_sheet)].title : QString());
    m_updating = false;
    refreshSets();
    refreshViewControls();
    refreshPager();
}

void LayoutTab::refreshPager()
{
    const LayoutSettings &s = m_doc->project().layout;
    const int n = int(s.sheets.size());
    if (n == 0) {
        m_pageLabel->setText(tr("No sheets"));
    } else {
        const LayoutSheet &sh = s.sheets[size_t(m_sheet)];
        const LayoutPaper &paper = layoutPaper(s.paper);
        m_pageLabel->setText(tr("<b>%1</b>  %2   ·   sheet %3 of %4   ·   %5")
                                 .arg(sh.number.toHtmlEscaped(), sh.title.toHtmlEscaped())
                                 .arg(m_sheet + 1)
                                 .arg(n)
                                 .arg(paper.name.section(QStringLiteral("  "), -1).trimmed()));
    }
    m_prev->setEnabled(m_sheet > 0);
    m_next->setEnabled(m_sheet + 1 < n);
}

int LayoutTab::scaleTarget() const
{
    const LayoutSettings &s = m_doc->project().layout;
    if (m_sheet >= int(s.sheets.size()))
        return -1;
    const auto &views = s.sheets[size_t(m_sheet)].views;
    if (m_view >= 0 && m_view < int(views.size()))
        return hasScale(views[size_t(m_view)].kind) ? m_view : -1;
    for (int i = 0; i < int(views.size()); ++i)
        if (hasScale(views[size_t(i)].kind) && views[size_t(i)].kind != LayoutViewKind::Image)
            return i;
    return -1;
}

void LayoutTab::fillScaleCombo(QComboBox *combo, const LayoutView &v) const
{
    combo->clear();
    if (v.kind == LayoutViewKind::Image) {
        combo->addItem(tr("Keep its shape"), -1);
        combo->addItem(tr("Stretch to the frame"), -2);
        combo->setCurrentIndex(std::max(0, combo->findData(v.scale)));
        return;
    }
    // Which view this is, to name the scale "largest that fits" came to when it was drawn.
    QString drawn;
    const LayoutSettings &ls = m_doc->project().layout;
    if (m_drawnSheet == m_sheet && m_sheet < int(ls.sheets.size()))
        for (size_t i = 0; i < ls.sheets[size_t(m_sheet)].views.size() && i < m_drawnScales.size(); ++i)
            if (&ls.sheets[size_t(m_sheet)].views[i] == &v)
                drawn = m_drawnScales[i];
    combo->addItem(drawn.isEmpty() || v.scale != -1 || !v.customScale.isEmpty() ? tr("Largest that fits") : tr("Largest that fits (%1)").arg(drawn), -1);
    const auto scales = layoutScales(m_doc->project().unitSystem);
    for (size_t i = 0; i < scales.size(); ++i)
        combo->addItem(scales[i].label, int(i));
    combo->addItem(tr("Stretch to fit (not to scale)"), -2);
    DrawingScale custom;
    if (!v.customScale.isEmpty() && parseDrawingScale(v.customScale, &custom)) {
        combo->insertItem(1, tr("%1 (typed in)").arg(custom.label), -4);
        combo->setCurrentIndex(1);
    } else {
        combo->setCurrentIndex(std::max(0, combo->findData(v.scale)));
    }
    combo->addItem(tr("Type a scale…"), -3);
}

void LayoutTab::chooseScale(int sheet, int view, int choice)
{
    const LayoutSettings &s = m_doc->project().layout;
    if (sheet < 0 || sheet >= int(s.sheets.size()) || view < 0 || view >= int(s.sheets[size_t(sheet)].views.size()) || choice == -4) {
        refreshViewControls();
        return;
    }
    QString custom;
    if (choice == -3) {
        bool ok = false;
        const QString typed = QInputDialog::getText(this, tr("Type a scale"),
                                                    tr("Scale, like 1/4\" = 1'-0\", 3/32, 1\" = 40' or 1:75:"), QLineEdit::Normal,
                                                    s.sheets[size_t(sheet)].views[size_t(view)].customScale, &ok);
        DrawingScale parsed;
        if (!ok || typed.trimmed().isEmpty()) {
            refreshViewControls();
            return;
        }
        if (!parseDrawingScale(typed, &parsed)) {
            QMessageBox::information(this, tr("Type a scale"), tr("\"%1\" is not a scale HewnHome can read. Try 1/4\" = 1'-0\", 1\" = 20' or 1:50.").arg(typed));
            refreshViewControls();
            return;
        }
        custom = parsed.label;
    }
    edit(tr("Change view scale"), [sheet, view, choice, custom](LayoutSettings &l) {
        LayoutView &v = l.sheets[size_t(sheet)].views[size_t(view)];
        v.customScale = custom;
        v.scale = custom.isEmpty() ? choice : -1;
    });
    if (m_view < 0 && view >= 0)
        selectView(view);
}

void LayoutTab::stepScale(int step)
{
    const int view = scaleTarget();
    const LayoutSettings &l = m_doc->project().layout;
    if (view < 0)
        return;
    const LayoutView &v = l.sheets[size_t(m_sheet)].views[size_t(view)];
    if (v.kind == LayoutViewKind::Image)
        return;
    const auto scales = layoutScales(m_doc->project().unitSystem);
    // From the scale it is drawn at now, the next standard one (the list runs largest first).
    double now = 0;
    DrawingScale custom;
    if (!v.customScale.isEmpty() && parseDrawingScale(v.customScale, &custom))
        now = custom.ptPerMm;
    else if (v.scale >= 0 && v.scale < int(scales.size()))
        now = scales[size_t(v.scale)].ptPerMm;
    else if (m_drawnSheet == m_sheet && view < int(m_drawnScales.size()))
        for (const DrawingScale &s : scales)
            if (s.label == m_drawnScales[size_t(view)])
                now = s.ptPerMm;
    if (now <= 0)
        return;
    int pick = -1;
    if (step > 0) {
        for (int i = int(scales.size()) - 1; i >= 0; --i)
            if (scales[size_t(i)].ptPerMm > now * 1.0001) {
                pick = i;
                break;
            }
    } else {
        for (int i = 0; i < int(scales.size()); ++i)
            if (scales[size_t(i)].ptPerMm < now * 0.9999) {
                pick = i;
                break;
            }
    }
    if (pick >= 0)
        chooseScale(m_sheet, view, pick);
}

void LayoutTab::useScaleForKind(int sheet, int view)
{
    const LayoutSettings &s = m_doc->project().layout;
    if (sheet < 0 || sheet >= int(s.sheets.size()) || view < 0 || view >= int(s.sheets[size_t(sheet)].views.size()))
        return;
    const LayoutView from = s.sheets[size_t(sheet)].views[size_t(view)];
    edit(tr("Use one scale for every %1").arg(layoutViewKindName(from.kind).toLower()), [from](LayoutSettings &l) {
        for (LayoutSheet &sh : l.sheets)
            for (LayoutView &v : sh.views)
                if (v.kind == from.kind)
                    v.scale = from.scale, v.customScale = from.customScale;
    });
}

void LayoutTab::showViewMenu(int view, QPoint globalPos)
{
    const LayoutSettings &s = m_doc->project().layout;
    if (m_sheet >= int(s.sheets.size()) || view < 0 || view >= int(s.sheets[size_t(m_sheet)].views.size()))
        return;
    selectView(view);
    const LayoutView v = s.sheets[size_t(m_sheet)].views[size_t(view)];
    const int sheet = m_sheet;
    QMenu menu(this);
    if (hasScale(v.kind)) {
        QMenu *scaleMenu = menu.addMenu(tr("Scale"));
        QComboBox entries;
        fillScaleCombo(&entries, v);
        for (int i = 0; i < entries.count(); ++i) {
            const int data = entries.itemData(i).toInt();
            QAction *a = scaleMenu->addAction(entries.itemText(i), this, [this, sheet, view, data] { chooseScale(sheet, view, data); });
            a->setCheckable(data != -3);
            a->setChecked(i == entries.currentIndex());
        }
        menu.addAction(tr("Use this scale for every %1").arg(layoutViewKindName(v.kind).toLower()), this,
                       [this, sheet, view] { useScaleForKind(sheet, view); });
        menu.addSeparator();
    }
    QAction *title = menu.addAction(tr("Show title and scale"), this, [this, sheet, view, v] {
        edit(tr("Show view title"), [sheet, view, on = !v.showTitle](LayoutSettings &l) { l.sheets[size_t(sheet)].views[size_t(view)].showTitle = on; });
    });
    title->setCheckable(true);
    title->setChecked(v.showTitle);
    menu.addAction(tr("Fill the sheet"), this, [this, sheet, view] {
        const LayoutRect a = layoutDrawingArea(m_doc->project().layout);
        edit(tr("Fill sheet"), [a, sheet, view](LayoutSettings &l) {
            LayoutView &w = l.sheets[size_t(sheet)].views[size_t(view)];
            w.x = a.x, w.y = a.y, w.w = a.w, w.h = a.h - (w.showTitle ? 0.55 : 0);
        });
    });
    menu.addAction(tr("Centre the drawing in its frame"), this, [this, sheet, view] {
        edit(tr("Centre view"), [sheet, view](LayoutSettings &l) { l.sheets[size_t(sheet)].views[size_t(view)].panX = l.sheets[size_t(sheet)].views[size_t(view)].panY = 0; });
    });
    menu.addSeparator();
    menu.addAction(tr("Delete view"), this, [this, sheet, view] {
        m_view = -1;
        edit(tr("Delete view"), [sheet, view](LayoutSettings &l) {
            auto &vs = l.sheets[size_t(sheet)].views;
            vs.erase(vs.begin() + view);
        });
    });
    menu.exec(globalPos);
}

void LayoutTab::refreshViewControls()
{
    m_updating = true;
    const Project &p = m_doc->project();
    const LayoutSettings &s = p.layout;
    const LayoutView *v = nullptr;
    if (m_sheet < int(s.sheets.size()) && m_view >= 0 && m_view < int(s.sheets[size_t(m_sheet)].views.size()))
        v = &s.sheets[size_t(m_sheet)].views[size_t(m_view)];
    else
        m_view = -1;
    // The list of what is on the sheet, with the selected one picked.
    m_onSheet->clear();
    if (m_sheet < int(s.sheets.size())) {
        const LayoutSheet &sh = s.sheets[size_t(m_sheet)];
        m_onSheetLabel->setText(tr("<b>On sheet %1</b>").arg(sh.number.toHtmlEscaped()));
        for (size_t i = 0; i < sh.views.size(); ++i) {
            const QString name = onSheetName(p, sh.views[i]);
            if (name.isEmpty())
                continue;  // the title block's own pieces
            auto *item = new QListWidgetItem(name, m_onSheet);
            item->setData(Qt::UserRole, int(i));
            item->setToolTip(tr("Click to select it on the sheet"));
            if (int(i) == m_view)
                m_onSheet->setCurrentItem(item);
        }
        if (m_onSheet->count() == 0) {
            auto *empty = new QListWidgetItem(tr("Nothing here yet. Add a drawing below."), m_onSheet);
            empty->setFlags(Qt::NoItemFlags);
        }
    } else {
        m_onSheetLabel->setText(tr("<b>On this sheet</b>"));
        auto *empty = new QListWidgetItem(tr("No sheets yet"), m_onSheet);
        empty->setFlags(Qt::NoItemFlags);
    }
    if (QPushButton *start = m_canvas ? m_canvas->findChild<QPushButton *>(QStringLiteral("layOutPlanSet")) : nullptr) {
        start->setVisible(s.sheets.empty());
        start->move((m_canvas->width() - start->width()) / 2, m_canvas->height() / 2 + 4);
    }
    m_onSheet->setFixedHeight(std::min(150, 8 + m_onSheet->count() * std::max(18, m_onSheet->sizeHintForRow(0))));
    m_viewBox->setEnabled(v);
    if (v) {
        m_viewTitle->setText(v->title);
        m_viewTitle->setPlaceholderText(layoutViewTitle(p, LayoutView{v->kind, v->level, v->arg}));
        m_showTitle->setChecked(v->showTitle);
        fillScaleCombo(m_scale, *v);
        m_scale->setEnabled(hasScale(v->kind));
        m_level->clear();
        for (const Level &l : p.levels())
            m_level->addItem(l.name, QVariant::fromValue<qulonglong>(l.id));
        const Id level = v->level ? v->level : (p.levels().empty() ? 0 : p.levels().front().id);
        m_level->setCurrentIndex(std::max(0, m_level->findData(QVariant::fromValue<qulonglong>(level))));
        m_level->setEnabled((isPlanKind(v->kind) || v->kind == LayoutViewKind::RoomSizes) && p.levels().size() > 1);
        const QString usual = defaultSheetLayerSet(v->kind);
        fillLayerSetCombo(m_layerSet, p, usual.isEmpty() ? tr("As on screen") : tr("Usual (%1)").arg(layerSetName(p, usual)), v->layerSet);
        m_layerSet->setEnabled(isPlanKind(v->kind));
        m_clientColour->setChecked(v->clientColour);
        m_clientColour->setEnabled(isPlanKind(v->kind));
    } else {
        m_viewTitle->clear();
        m_scale->clear();
        m_level->clear();
        m_layerSet->clear();
    }
    if (m_barScale) {
        const int t = scaleTarget();
        if (t >= 0) {
            fillScaleCombo(m_barScale, s.sheets[size_t(m_sheet)].views[size_t(t)]);
            m_barScale->setEnabled(true);
        } else {
            m_barScale->clear();
            m_barScale->addItem(tr("No drawing at a scale"));
            m_barScale->setEnabled(false);
        }
    }
    m_updating = false;
}

// ---- Canvas

LayoutCanvas::LayoutCanvas(LayoutTab *tab) : QWidget(tab), m_tab(tab)
{
    // With no sheets, one plain button to lay the whole set out.
    m_start = new QPushButton(tr("Lay out the plan set for this house"), this);
    m_start->setObjectName(QStringLiteral("layOutPlanSet"));
    m_start->setStyleSheet(QStringLiteral("QPushButton { padding: 8px 18px; border-radius: 6px; border: none; background: #e6c08f; color: #1d1610; "
                                          "font-weight: 600; } QPushButton:hover { background: #f1d4ac; }"));
    m_start->adjustSize();
    m_start->hide();
    connect(m_start, &QPushButton::clicked, tab, [tab] { tab->startPlanSet(false); });
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(300, 200);
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(80);
    connect(m_timer, &QTimer::timeout, this, &LayoutCanvas::render);
}

void LayoutCanvas::zoomToFit()
{
    const auto [W, H] = layoutSheetSize(m_tab->m_doc->project().layout);
    const double k = std::min((width() - 40) / W, (height() - 40) / H);
    m_zoom = std::max(2.0, k);
    m_offset = QPointF((width() - W * m_zoom) / 2, (height() - H * m_zoom) / 2);
    m_fitted = true;
    emit zoomChanged(m_zoom);
    markDirty();
}

void LayoutCanvas::zoomActualSize()
{
    const double dpi = screen() ? screen()->physicalDotsPerInch() : 96.0;
    setZoom(dpi);
}

void LayoutCanvas::setZoom(double z)
{
    // Keep the middle of the window where it is on the sheet.
    z = std::clamp(z, 2.0, 400.0);
    const QPointF at(width() / 2.0, height() / 2.0);
    m_offset = at - (at - m_offset) * (z / m_zoom);
    m_zoom = z;
    m_fitted = false;
    emit zoomChanged(m_zoom);
    markDirty();
}

QRectF LayoutCanvas::titleBlockRect() const
{
    const LayoutRect tb = layoutTitleBlockArea(m_tab->m_doc->project().layout);
    return QRectF(m_offset.x() + tb.x * m_zoom, m_offset.y() + tb.y * m_zoom, tb.w * m_zoom, tb.h * m_zoom);
}

void LayoutCanvas::markDirty()
{
    m_dirty = true;
    if (isVisible())
        m_timer->start();
    update();
}

void LayoutCanvas::render()
{
    if (!isVisible() || m_tab->m_doc->project().layout.sheets.empty()) {
        m_cache = QPixmap();
        update();
        return;
    }
    const qreal dpr = devicePixelRatioF();
    QPixmap pm(size() * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(QColor(0x5a, 0x56, 0x52));
    QPainter painter(&pm);
    const auto [W, H] = layoutSheetSize(m_tab->m_doc->project().layout);
    painter.fillRect(QRectF(m_offset + QPointF(4, 4), QSizeF(W * m_zoom, H * m_zoom)), QColor(0, 0, 0, 70));  // shadow
    std::vector<QString> scales;
    paintLayoutSheet(painter, m_offset, m_zoom, m_tab->paintContext(), m_tab->m_sheet, &scales);
    if (scales != m_tab->m_drawnScales || m_tab->m_drawnSheet != m_tab->m_sheet) {
        // "Largest that fits" names the scale it came to.
        m_tab->m_drawnScales = scales;
        m_tab->m_drawnSheet = m_tab->m_sheet;
        m_tab->refreshViewControls();
    }
    painter.end();
    m_cache = pm;
    m_cacheZoom = m_zoom;
    m_cacheOffset = m_offset;
    m_dirty = false;
    update();
}

void LayoutCanvas::resizeEvent(QResizeEvent *)
{
    if (m_start)
        m_start->move((width() - m_start->width()) / 2, height() / 2 + 4);
    if (m_fitted)
        zoomToFit();
    else
        markDirty();
}

void LayoutCanvas::showEvent(QShowEvent *)
{
    if (m_fitted)
        zoomToFit();
    else if (m_dirty || m_cache.isNull())
        m_timer->start(0);
}

QRectF LayoutCanvas::viewRect(int index) const
{
    const LayoutSettings &s = m_tab->m_doc->project().layout;
    if (m_tab->m_sheet >= int(s.sheets.size()) || index < 0 || index >= int(s.sheets[size_t(m_tab->m_sheet)].views.size()))
        return {};
    const LayoutView &v = s.sheets[size_t(m_tab->m_sheet)].views[size_t(index)];
    return QRectF(m_offset.x() + v.x * m_zoom, m_offset.y() + v.y * m_zoom, v.w * m_zoom, v.h * m_zoom);
}

QRectF LayoutCanvas::handleRect(int index) const
{
    const QRectF r = viewRect(index);
    return r.isNull() ? QRectF() : QRectF(r.bottomRight() - QPointF(6, 6), QSizeF(12, 12));
}

int LayoutCanvas::hit(QPointF pos) const
{
    const LayoutSettings &s = m_tab->m_doc->project().layout;
    if (m_tab->m_sheet >= int(s.sheets.size()))
        return -1;
    const int n = int(s.sheets[size_t(m_tab->m_sheet)].views.size());
    for (int i = n - 1; i >= 0; --i)
        if (viewRect(i).contains(pos))
            return i;
    return -1;
}

void LayoutCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(0x5a, 0x56, 0x52));
    const Project &project = m_tab->m_doc->project();
    if (project.layout.sheets.empty()) {
        p.setPen(QColor(0xee, 0xea, 0xe4));
        QFont f = p.font();
        f.setPointSizeF(f.pointSizeF() * 1.4);
        f.setBold(true);
        p.setFont(f);
        p.drawText(QRectF(0, height() / 2.0 - 90, width(), 30), Qt::AlignCenter, tr("The plan set has no sheets yet"));
        p.setFont(font());
        p.setPen(QColor(0xc9, 0xc3, 0xba));
        p.drawText(QRectF(40, height() / 2.0 - 56, width() - 80, 40), Qt::AlignCenter | Qt::TextWordWrap,
                   tr("HewnHome can lay out every sheet for this house: cover, plans, elevations, sections, schedules and details.\n"
                      "Or press Add on the left for an empty sheet and put drawings on it yourself."));
        return;
    }
    if (!m_cache.isNull()) {
        // The last drawing, moved and scaled to where the sheet is now until it is redrawn.
        const double k = m_zoom / m_cacheZoom;
        p.save();
        p.translate(m_offset - m_cacheOffset * k);
        p.scale(k, k);
        p.drawPixmap(QPointF(0, 0), m_cache);
        p.restore();
    }
    // Every frame faintly, the selected one with its handle.
    p.setRenderHint(QPainter::Antialiasing);
    const auto &views = project.layout.sheets[size_t(std::min<int>(m_tab->m_sheet, int(project.layout.sheets.size()) - 1))].views;
    for (int i = 0; i < int(views.size()); ++i) {
        const QRectF r = viewRect(i);
        if (i == m_tab->m_view) {
            p.setPen(QPen(QColor(0x2f, 0x7d, 0xd1), 1.5, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(r);
            p.setPen(Qt::white);
            p.setBrush(QColor(0x2f, 0x7d, 0xd1));
            p.drawRect(handleRect(i));
        } else {
            p.setPen(QPen(QColor(0x2f, 0x7d, 0xd1, 60), 1, Qt::DotLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(r);
        }
    }
}

void LayoutCanvas::mousePressEvent(QMouseEvent *e)
{
    setFocus();
    m_pressPos = e->position();
    m_moved = false;
    if (e->button() == Qt::MiddleButton || (e->button() == Qt::LeftButton && e->modifiers() & Qt::ControlModifier)) {
        m_drag = Drag::PanSheet;
        m_startOffset = m_offset;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (e->button() != Qt::LeftButton)
        return;
    const int sel = m_tab->m_view;
    if (sel >= 0 && handleRect(sel).contains(e->position())) {
        m_drag = Drag::Resize;
    } else {
        const int i = hit(e->position());
        m_tab->selectView(i);
        if (i < 0) {
            m_drag = Drag::None;
            return;
        }
        m_drag = (e->modifiers() & (Qt::ShiftModifier | Qt::AltModifier)) ? Drag::Crop : Drag::Move;
    }
    m_before = m_tab->m_doc->project();
    m_startView = m_before.layout.sheets[size_t(m_tab->m_sheet)].views[size_t(m_tab->m_view)];
}

void LayoutCanvas::mouseMoveEvent(QMouseEvent *e)
{
    if (m_drag == Drag::None) {
        const int sel = m_tab->m_view;
        setCursor(sel >= 0 && handleRect(sel).contains(e->position()) ? Qt::SizeFDiagCursor
                  : hit(e->position()) >= 0                          ? Qt::SizeAllCursor
                                                                     : Qt::ArrowCursor);
        return;
    }
    const QPointF d = e->position() - m_pressPos;
    if (!m_moved && d.manhattanLength() < 3)
        return;
    m_moved = true;
    if (m_drag == Drag::PanSheet) {
        m_offset = m_startOffset + d;
        m_fitted = false;
        markDirty();
        return;
    }
    Project &p = m_tab->m_doc->project();
    LayoutView &v = p.layout.sheets[size_t(m_tab->m_sheet)].views[size_t(m_tab->m_view)];
    const QPointF in = d / m_zoom;  // inches
    switch (m_drag) {
    case Drag::Move:
        v.x = snap(m_startView.x + in.x());
        v.y = snap(m_startView.y + in.y());
        update();  // the frame moves now; the drawing follows on release
        return;
    case Drag::Resize:
        v.w = std::max(0.5, snap(m_startView.w + in.x()));
        v.h = std::max(0.5, snap(m_startView.h + in.y()));
        update();
        return;
    case Drag::Crop:
        v.panX = m_startView.panX + in.x();
        v.panY = m_startView.panY + in.y();
        markDirty();
        return;
    default:
        return;
    }
}

void LayoutCanvas::mouseReleaseEvent(QMouseEvent *)
{
    const Drag drag = m_drag;
    m_drag = Drag::None;
    unsetCursor();
    if (drag == Drag::None || drag == Drag::PanSheet || !m_moved)
        return;
    Document *doc = m_tab->m_doc;
    const QString text = drag == Drag::Move ? tr("Move view") : drag == Drag::Resize ? tr("Resize view") : tr("Crop view");
    doc->undoStack()->push(new SnapshotCommand(doc, text, m_before, doc->project()));
    doc->notifyChanged();
}

void LayoutCanvas::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (m_tab->m_doc->project().layout.sheets.empty())
        return;
    const int i = hit(e->position());
    if (i < 0) {
        // The title block's words, edited right on the sheet.
        if (titleBlockRect().contains(e->position()))
            m_tab->editTitleBlock();
        return;
    }
    const LayoutView &v = m_tab->m_doc->project().layout.sheets[size_t(m_tab->m_sheet)].views[size_t(i)];
    if (v.kind == LayoutViewKind::JobTitle) {
        m_tab->editTitleBlock();
        return;
    }
    if (v.kind == LayoutViewKind::Notes && v.arg.isEmpty()) {
        m_tab->editGeneralNotes();
        return;
    }
    if (v.kind != LayoutViewKind::Text)
        return;
    bool ok = false;
    const QString t = QInputDialog::getMultiLineText(this, tr("Edit text"), tr("Text"), v.arg, &ok);
    if (!ok)
        return;
    const int sheet = m_tab->m_sheet;
    m_tab->edit(tr("Edit text"), [sheet, i, t](LayoutSettings &s) { s.sheets[size_t(sheet)].views[size_t(i)].arg = t; });
}

void LayoutCanvas::contextMenuEvent(QContextMenuEvent *e)
{
    const int i = hit(e->pos());
    if (i >= 0)
        m_tab->showViewMenu(i, e->globalPos());
}

void LayoutCanvas::wheelEvent(QWheelEvent *e)
{
    const double steps = e->angleDelta().y() / 120.0;
    if (steps == 0)
        return;
    const double k = std::pow(1.15, steps);
    const double z = std::clamp(m_zoom * k, 2.0, 400.0);
    const QPointF at = e->position();
    m_offset = at - (at - m_offset) * (z / m_zoom);
    m_zoom = z;
    m_fitted = false;
    emit zoomChanged(m_zoom);
    markDirty();
}

void LayoutCanvas::keyPressEvent(QKeyEvent *e)
{
    const int sel = m_tab->m_view, sheet = m_tab->m_sheet;
    if (e->key() == Qt::Key_0 || e->key() == Qt::Key_F) {
        zoomToFit();
        return;
    }
    if (e->key() == Qt::Key_1) {
        zoomActualSize();
        return;
    }
    // + and - step the drawing's scale, like the Scale box.
    if (e->key() == Qt::Key_Plus || e->key() == Qt::Key_Equal || e->key() == Qt::Key_Minus) {
        m_tab->stepScale(e->key() == Qt::Key_Minus ? -1 : 1);
        return;
    }
    if (sel < 0) {
        QWidget::keyPressEvent(e);
        return;
    }
    if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) {
        m_tab->m_view = -1;
        m_tab->edit(tr("Delete view"), [sheet, sel](LayoutSettings &s) {
            auto &views = s.sheets[size_t(sheet)].views;
            views.erase(views.begin() + sel);
        });
        return;
    }
    QPointF nudge;
    switch (e->key()) {
    case Qt::Key_Left: nudge = {-kSnap, 0}; break;
    case Qt::Key_Right: nudge = {kSnap, 0}; break;
    case Qt::Key_Up: nudge = {0, -kSnap}; break;
    case Qt::Key_Down: nudge = {0, kSnap}; break;
    default: QWidget::keyPressEvent(e); return;
    }
    m_tab->edit(tr("Move view"), [sheet, sel, nudge](LayoutSettings &s) {
        LayoutView &v = s.sheets[size_t(sheet)].views[size_t(sel)];
        v.x += nudge.x(), v.y += nudge.y();
    });
}
