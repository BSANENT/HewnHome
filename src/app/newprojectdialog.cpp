#include "newprojectdialog.h"

#include "foundation.h"
#include "polebarnworkspace.h"  // LengthEdit
#include "recentprojects.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QToolButton>
#include <QVBoxLayout>

using namespace hewn;

namespace {

const QString kKey = QStringLiteral("newProject/");

double lengthOf(const LengthEdit *e)
{
    // The box only takes a typed value when it loses focus; read the text so Return in it counts.
    const auto v = units::parseLength(e->text());
    return v && *v > 0 ? *v : e->value();
}

LengthEdit *lengthBox(double mm)
{
    auto *e = new LengthEdit;
    e->setValue(mm);
    return e;
}

QLabel *heading(const QString &text)
{
    auto *l = new QLabel(text);
    QFont f = l->font();
    f.setPointSizeF(f.pointSizeF() * 1.35);
    f.setBold(true);
    l->setFont(f);
    return l;
}

QLabel *wrapped(const QString &text)
{
    auto *l = new QLabel(text);
    l->setWordWrap(true);
    return l;
}

QToolButton *bigChoice(const QString &title, const QString &detail)
{
    auto *b = new QToolButton;
    b->setCheckable(true);
    b->setAutoExclusive(true);
    b->setText(title + QStringLiteral("\n\n") + detail);
    b->setToolButtonStyle(Qt::ToolButtonTextOnly);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    b->setMinimumSize(250, 130);
    return b;
}

QString feetText(double mm) { return units::formatLength(mm); }

} // namespace

NewProjectDialog::NewProjectDialog(QWidget *parent, bool atStartup) : QDialog(parent)
{
    setWindowTitle(tr("New project"));
    setObjectName(QStringLiteral("newProjectDialog"));
    auto *outer = new QVBoxLayout(this);
    m_stepLabel = new QLabel;
    outer->addWidget(m_stepLabel);
    m_pages = new QStackedWidget;
    outer->addWidget(m_pages, 1);

    // ---- Step 1: what is it?
    {
        auto *page = new QWidget;
        auto *v = new QVBoxLayout(page);
        v->addWidget(heading(tr("What are you building?")));
        v->addWidget(wrapped(tr("A project is a house plan or a pole barn. You can start the other kind any time; "
                                "it opens in place of this one.")));
        auto *row = new QHBoxLayout;
        auto *house = bigChoice(tr("House plan"),
                                tr("Walls, rooms, doors and windows,\nkitchens and baths, stairs, roof,\nfoundation and a plan set."));
        auto *barn = bigChoice(tr("Pole barn"),
                               tr("Post-frame shop, garage or shed:\nposts, girts, trusses, purlins and steel,\nwith its own drawings."));
        house->setObjectName(QStringLiteral("houseChoice"));
        barn->setObjectName(QStringLiteral("barnChoice"));
        house->setChecked(true);
        m_houseButton = house;
        m_barnButton = barn;
        row->addWidget(house);
        row->addWidget(barn);
        v->addLayout(row);
        auto *form = new QFormLayout;
        m_name = new QLineEdit;
        m_name->setPlaceholderText(tr("Smith residence, 30x40 shop… (optional)"));
        form->addRow(tr("Project name"), m_name);
        v->addLayout(form);
        // Or carry on with one you've worked on: double-click it, or pick it and Open.
        const QStringList recentPaths = recent::projects();
        if (!recentPaths.isEmpty()) {
            v->addSpacing(8);
            v->addWidget(heading(tr("Or open a recent project")));
            m_recent = new QListWidget;
            m_recent->setObjectName(QStringLiteral("recentProjects"));
            for (const QString &path : recentPaths) {
                auto *item = new QListWidgetItem(recent::describe(path), m_recent);
                item->setData(Qt::UserRole, path);
                item->setToolTip(path);
            }
            m_recent->setMaximumHeight(m_recent->sizeHintForRow(0) * std::min<int>(int(recentPaths.size()), 5) + 8);
            v->addWidget(m_recent);
            auto *openRow = new QHBoxLayout;
            auto *open = new QPushButton(tr("Open"));
            open->setObjectName(QStringLiteral("openRecent"));
            open->setEnabled(false);
            openRow->addStretch();
            openRow->addWidget(open);
            v->addLayout(openRow);
            auto openPicked = [this] {
                if (QListWidgetItem *item = m_recent->currentItem()) {
                    m_openPath = item->data(Qt::UserRole).toString();
                    QDialog::accept();
                }
            };
            connect(m_recent, &QListWidget::currentItemChanged, open, [open](QListWidgetItem *item) { open->setEnabled(item); });
            connect(m_recent, &QListWidget::itemActivated, this, openPicked);
            connect(open, &QPushButton::clicked, this, openPicked);
        }
        v->addStretch();
        m_pages->addWidget(page);
        connect(house, &QToolButton::clicked, this, [this] { updatePage(); });
        connect(barn, &QToolButton::clicked, this, [this] { updatePage(); });
    }

    // ---- Step 2: how does it start?
    {
        m_startPages = new QStackedWidget;
        // House
        auto *housePage = new QWidget;
        auto *v = new QVBoxLayout(housePage);
        v->addWidget(heading(tr("How do you want to start?")));
        m_houseStart = new QButtonGroup(this);
        auto radio = [&](QVBoxLayout *lay, QButtonGroup *group, int id, const QString &title, const QString &detail) {
            auto *r = new QRadioButton(title);
            QFont f = r->font();
            f.setBold(true);
            r->setFont(f);
            group->addButton(r, id);
            lay->addWidget(r);
            auto *d = wrapped(detail);
            d->setContentsMargins(24, 0, 0, 6);
            lay->addWidget(d);
            return r;
        };
        radio(v, m_houseStart, int(HouseStart::Blank), tr("Blank plan"),
              tr("Start with just the outside walls at the size you set next (or a clean page), and draw the rooms yourself."));
        radio(v, m_houseStart, int(HouseStart::Brief), tr("Describe it, get a first plan"),
              tr("Give the bedrooms, baths and garage and HewnHome lays out a whole first draft to change as you like."));
        radio(v, m_houseStart, int(HouseStart::Template), tr("Start from a template"),
              tr("A finished plan with rooms, doors, windows, fixtures and a roof, all editable:"));
        m_templates = new QListWidget;
        m_templates->setObjectName(QStringLiteral("templateList"));
        m_templates->setWordWrap(true);
        for (const TemplateInfo &t : starterTemplates()) {
            auto *item = new QListWidgetItem(QStringLiteral("%1\n%2").arg(t.name, t.description), m_templates);
            item->setData(Qt::UserRole, int(t.kind));
            item->setSizeHint(QSize(0, 56));
        }
        m_templates->setCurrentRow(0);
        m_templates->setMinimumHeight(150);
        auto *indent = new QHBoxLayout;
        indent->setContentsMargins(24, 0, 0, 0);
        indent->addWidget(m_templates);
        v->addLayout(indent, 1);
        m_houseStart->button(int(HouseStart::Blank))->setChecked(true);
        connect(m_houseStart, &QButtonGroup::idClicked, this, [this] { updatePage(); });
        connect(m_templates, &QListWidget::currentRowChanged, this, [this] { updatePage(); });
        connect(m_templates, &QListWidget::itemClicked, this, [this] {
            m_houseStart->button(int(HouseStart::Template))->setChecked(true);
            updatePage();
        });
        connect(m_templates, &QListWidget::itemDoubleClicked, this, [this] {
            m_houseStart->button(int(HouseStart::Template))->setChecked(true);
            next();
        });
        m_startPages->addWidget(housePage);

        // Barn
        auto *barnPage = new QWidget;
        auto *bv = new QVBoxLayout(barnPage);
        bv->addWidget(heading(tr("How do you want to start?")));
        m_barnStart = new QButtonGroup(this);
        for (int i = 0; i <= int(barn::kLastBarnStart); ++i)
            radio(bv, m_barnStart, i, barn::barnStartName(barn::BarnStart(i)), barn::barnStartDescription(barn::BarnStart(i)));
        bv->addWidget(wrapped(tr("Doors, windows and lean-tos can all be moved, resized, added or removed afterwards.")));
        bv->addStretch();
        m_barnStart->button(int(barn::BarnStart::Shop))->setChecked(true);
        m_startPages->addWidget(barnPage);
        m_pages->addWidget(m_startPages);
    }

    // ---- Step 3: size, floors and foundation
    {
        m_sizePages = new QStackedWidget;
        // House
        auto *housePage = new QWidget;
        auto *v = new QVBoxLayout(housePage);
        v->addWidget(heading(tr("Size, floors and foundation")));
        m_templateSize = wrapped(QString());
        v->addWidget(m_templateSize);
        m_footprint = new QWidget;
        auto *form = new QFormLayout(m_footprint);
        form->setContentsMargins(0, 0, 0, 0);
        m_width = lengthBox(units::feet(40));
        m_depth = lengthBox(units::feet(28));
        m_width->setObjectName(QStringLiteral("houseWidth"));
        m_depth->setObjectName(QStringLiteral("houseDepth"));
        auto *size = new QHBoxLayout;
        size->addWidget(m_width);
        size->addWidget(new QLabel(QStringLiteral("×")));
        size->addWidget(m_depth);
        size->addWidget(new QLabel(tr("outside, front by depth")));
        size->addStretch();
        form->addRow(tr("Footprint"), size);
        m_stories = new QComboBox;
        m_stories->setObjectName(QStringLiteral("stories"));
        m_stories->addItems({tr("One floor"), tr("Two floors"), tr("Three floors")});
        m_stories->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        form->addRow(tr("Floors"), m_stories);
        m_wallHeight = lengthBox(units::feet(9));
        form->addRow(tr("Wall height"), m_wallHeight);
        m_outline = new QCheckBox(tr("Draw the outside walls now"));
        m_outline->setChecked(true);
        form->addRow(QString(), m_outline);
        v->addWidget(m_footprint);

        auto *fbox = new QGroupBox(tr("Foundation"));
        auto *ff = new QFormLayout(fbox);
        m_foundation = new QComboBox;
        m_foundation->setObjectName(QStringLiteral("foundationKind"));
        for (FoundationKind k : {FoundationKind::Crawlspace, FoundationKind::StemWallSlab, FoundationKind::Slab,
                                 FoundationKind::Basement})
            m_foundation->addItem(foundationKindName(k), int(k));
        ff->addRow(tr("Kind"), m_foundation);
        m_found = NewHouseOptions::guidedFoundation(FoundationKind::Crawlspace);
        m_fWall = lengthBox(m_found.wallHeight);
        m_fWall->setObjectName(QStringLiteral("foundationWall"));
        m_fWallLabel = new QLabel(tr("Foundation wall"));
        ff->addRow(m_fWallLabel, m_fWall);
        m_fExposed = lengthBox(m_found.stemHeight);
        m_fExposed->setObjectName(QStringLiteral("foundationExposed"));
        ff->addRow(tr("Showing above grade"), m_fExposed);
        m_footingWidth = lengthBox(m_found.footingWidth);
        m_footingDepth = lengthBox(m_found.footingDepth);
        auto *footing = new QHBoxLayout;
        footing->addWidget(m_footingWidth);
        footing->addWidget(new QLabel(tr("wide ×")));
        footing->addWidget(m_footingDepth);
        footing->addWidget(new QLabel(tr("thick")));
        footing->addStretch();
        ff->addRow(tr("Footing"), footing);
        m_frost = lengthBox(m_found.frostDepth);
        ff->addRow(tr("Frost depth"), m_frost);
        m_foundationNote = wrapped(QString());
        ff->addRow(m_foundationNote);
        v->addWidget(fbox);
        v->addStretch();
        connect(m_foundation, &QComboBox::currentIndexChanged, this, [this] { updateFoundationFields(); });
        m_sizePages->addWidget(housePage);

        // Barn
        auto *barnPage = new QWidget;
        auto *bv = new QVBoxLayout(barnPage);
        bv->addWidget(heading(tr("Size")));
        auto *bf = new QFormLayout;
        m_barnWidth = lengthBox(units::feet(30));
        m_barnLength = lengthBox(units::feet(40));
        m_barnWidth->setObjectName(QStringLiteral("barnWidth"));
        m_barnLength->setObjectName(QStringLiteral("barnLength"));
        auto *bsize = new QHBoxLayout;
        bsize->addWidget(m_barnWidth);
        bsize->addWidget(new QLabel(QStringLiteral("×")));
        bsize->addWidget(m_barnLength);
        bsize->addWidget(new QLabel(tr("width (truss span) by length")));
        bsize->addStretch();
        bf->addRow(tr("Building"), bsize);
        m_eave = lengthBox(units::feet(12));
        bf->addRow(tr("Eave height"), m_eave);
        m_pitch = new QDoubleSpinBox;
        m_pitch->setRange(1, 12);
        m_pitch->setDecimals(1);
        m_pitch->setValue(4);
        m_pitch->setSuffix(tr(" in 12"));
        m_pitch->setMaximumWidth(110);
        bf->addRow(tr("Roof pitch"), m_pitch);
        m_barnSlab = new QCheckBox(tr("Concrete slab floor"));
        m_barnSlab->setChecked(true);
        bf->addRow(QString(), m_barnSlab);
        bv->addLayout(bf);
        bv->addWidget(wrapped(tr("Posts, girts, trusses, purlins and the post holes follow from the size; "
                                 "change any of them in the barn's settings.")));
        bv->addStretch();
        m_sizePages->addWidget(barnPage);
        m_pages->addWidget(m_sizePages);
    }

    // ---- Buttons
    auto *buttons = new QHBoxLayout;
    m_atStartup = new QCheckBox(tr("Show this when HewnHome starts"));
    m_atStartup->setChecked(QSettings().value(kKey + QStringLiteral("atStartup"), true).toBool());
    m_atStartup->setVisible(atStartup || QSettings().contains(kKey + QStringLiteral("atStartup")));
    buttons->addWidget(m_atStartup);
    buttons->addStretch();
    auto *cancel = new QPushButton(atStartup ? tr("Skip") : tr("Cancel"));
    m_back = new QPushButton(tr("Back"));
    m_next = new QPushButton(tr("Next"));
    m_next->setObjectName(QStringLiteral("nextButton"));
    m_next->setDefault(true);
    m_next->setMinimumWidth(m_next->fontMetrics().horizontalAdvance(tr("Create pole barn")) + 32);
    buttons->addWidget(cancel);
    buttons->addWidget(m_back);
    buttons->addWidget(m_next);
    outer->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_back, &QPushButton::clicked, this, &NewProjectDialog::back);
    connect(m_next, &QPushButton::clicked, this, &NewProjectDialog::next);

    loadSettings();
    updateFoundationFields();
    updatePage();
    resize(640, 520);
}

ProjectType NewProjectDialog::type() const
{
    return m_barnButton->isChecked() ? ProjectType::PoleBarn : ProjectType::House;
}

void NewProjectDialog::setType(ProjectType type)
{
    (type == ProjectType::PoleBarn ? m_barnButton : m_houseButton)->setChecked(true);
    updatePage();
}

void NewProjectDialog::setHouseStart(HouseStart start, StarterTemplate starter)
{
    m_houseStart->button(int(start))->setChecked(true);
    for (int i = 0; i < m_templates->count(); ++i)
        if (m_templates->item(i)->data(Qt::UserRole).toInt() == int(starter))
            m_templates->setCurrentRow(i);
    updatePage();
}

void NewProjectDialog::setBarnStart(barn::BarnStart start)
{
    m_barnStart->button(int(start))->setChecked(true);
    updatePage();
}

int NewProjectDialog::step() const { return m_pages->currentIndex(); }

void NewProjectDialog::next()
{
    if (step() >= m_pages->count() - 1) {
        accept();
        return;
    }
    m_pages->setCurrentIndex(step() + 1);
    updatePage();
}

void NewProjectDialog::back()
{
    if (step() > 0)
        m_pages->setCurrentIndex(step() - 1);
    updatePage();
}

void NewProjectDialog::updatePage()
{
    const bool barn = type() == ProjectType::PoleBarn;
    m_startPages->setCurrentIndex(barn ? 1 : 0);
    m_sizePages->setCurrentIndex(barn ? 1 : 0);
    const int s = step();
    m_stepLabel->setText(tr("Step %1 of 3").arg(s + 1));
    m_back->setEnabled(s > 0);
    m_next->setText(s == m_pages->count() - 1 ? (barn ? tr("Create pole barn") : tr("Create plan")) : tr("Next"));

    const auto start = HouseStart(m_houseStart->checkedId());
    // A template brings its own size and floors; a brief has one or two floors; only a blank plan
    // takes a wall height or leaves its outside walls undrawn.
    const bool templ = start == HouseStart::Template;
    m_footprint->setVisible(!templ);
    m_templateSize->setVisible(templ);
    if (templ && m_templates->currentItem()) {
        const auto kind = StarterTemplate(m_templates->currentItem()->data(Qt::UserRole).toInt());
        const TemplateSize ts = templateSize(kind);
        const QString floors = ts.stories == 1 ? tr("one floor") : ts.stories == 2 ? tr("two floors") : tr("%1 floors").arg(ts.stories);
        m_templateSize->setText(tr("This template is %1 × %2 on %3. Resize it once it is open; it goes on the foundation "
                                   "below.")
                                    .arg(feetText(ts.width), feetText(ts.depth), floors));
    }
    const bool blank = start == HouseStart::Blank;
    m_wallHeight->setEnabled(blank);
    m_outline->setVisible(blank);
    // A brief has at most two floors.
    if (auto *model = qobject_cast<QStandardItemModel *>(m_stories->model()))
        if (QStandardItem *three = model->item(2))
            three->setEnabled(blank);
    if (!blank && m_stories->currentIndex() > 1)
        m_stories->setCurrentIndex(1);
}

void NewProjectDialog::readFoundationFields()
{
    if (m_shownKind < 0)
        return;
    const auto kind = FoundationKind(m_shownKind);
    if (kind == FoundationKind::Basement)
        m_found.basementWallHeight = lengthOf(m_fWall);
    else if (kind != FoundationKind::Slab)
        m_found.wallHeight = lengthOf(m_fWall);
    if (isSlabFoundation(kind))
        m_found.slabAboveGrade = lengthOf(m_fExposed);
    else
        m_found.stemHeight = lengthOf(m_fExposed);
    m_found.footingWidth = lengthOf(m_footingWidth);
    m_found.footingDepth = lengthOf(m_footingDepth);
    m_found.frostDepth = lengthOf(m_frost);
}

void NewProjectDialog::updateFoundationFields()
{
    readFoundationFields();
    const auto kind = FoundationKind(m_foundation->currentData().toInt());
    m_shownKind = int(kind);
    m_found.kind = kind;
    switch (kind) {
    case FoundationKind::Slab:
        m_fWallLabel->setText(tr("Foundation wall"));
        m_fWall->setEnabled(false);
        m_fWall->setText(tr("none"));
        m_foundationNote->setText(tr("The slab's edge is thickened down to the frost depth; the footing is that edge."));
        break;
    case FoundationKind::StemWallSlab:
    case FoundationKind::Crawlspace:
        m_fWallLabel->setText(tr("Foundation wall"));
        m_fWall->setEnabled(true);
        m_fWall->setValue(m_found.wallHeight);
        m_foundationNote->setText(tr("The foundation wall is measured from the top of the footing to the top of the wall."));
        break;
    case FoundationKind::Basement:
        m_fWallLabel->setText(tr("Basement wall"));
        m_fWall->setEnabled(true);
        m_fWall->setValue(m_found.basementWallHeight);
        m_foundationNote->setText(tr("The foundation wall is measured from the top of the footing to the top of the wall."));
        break;
    }
    m_fExposed->setValue(isSlabFoundation(kind) ? m_found.slabAboveGrade : m_found.stemHeight);
    m_footingWidth->setValue(m_found.footingWidth);
    m_footingDepth->setValue(m_found.footingDepth);
    m_frost->setValue(m_found.frostDepth);
}

NewHouseOptions NewProjectDialog::houseOptions() const
{
    NewHouseOptions o;
    o.name = m_name->text().trimmed();
    o.start = HouseStart(m_houseStart->checkedId());
    if (m_templates->currentItem())
        o.starter = StarterTemplate(m_templates->currentItem()->data(Qt::UserRole).toInt());
    o.width = lengthOf(m_width);
    o.depth = lengthOf(m_depth);
    o.stories = m_stories->currentIndex() + 1;
    o.drawOutline = m_outline->isChecked();
    o.wallHeight = lengthOf(m_wallHeight);
    const_cast<NewProjectDialog *>(this)->readFoundationFields();
    o.foundation = m_found;
    o.foundation.kind = FoundationKind(m_foundation->currentData().toInt());
    return o;
}

barn::NewBarnOptions NewProjectDialog::barnOptions() const
{
    barn::NewBarnOptions o;
    o.name = m_name->text().trimmed();
    o.start = barn::BarnStart(m_barnStart->checkedId());
    o.width = lengthOf(m_barnWidth);
    o.length = lengthOf(m_barnLength);
    o.eaveHeight = lengthOf(m_eave);
    o.pitch = m_pitch->value();
    o.slab = m_barnSlab->isChecked();
    return o;
}

void NewProjectDialog::loadSettings()
{
    QSettings s;
    auto len = [&](LengthEdit *e, const char *key) {
        const QVariant v = s.value(kKey + QLatin1String(key));
        if (v.isValid() && v.toDouble() > 0)
            e->setValue(v.toDouble());
    };
    setType(ProjectType(std::clamp(s.value(kKey + QStringLiteral("type"), 0).toInt(), 0, 1)));
    const int hs = std::clamp(s.value(kKey + QStringLiteral("houseStart"), 0).toInt(), 0, 2);
    m_houseStart->button(hs)->setChecked(true);
    m_templates->setCurrentRow(std::clamp(s.value(kKey + QStringLiteral("template"), 0).toInt(), 0, m_templates->count() - 1));
    m_barnStart->button(std::clamp(s.value(kKey + QStringLiteral("barnStart"), 1).toInt(), 0, int(barn::kLastBarnStart)))
        ->setChecked(true);
    len(m_width, "width");
    len(m_depth, "depth");
    len(m_wallHeight, "wallHeight");
    m_stories->setCurrentIndex(std::clamp(s.value(kKey + QStringLiteral("stories"), 1).toInt(), 1, 3) - 1);
    m_outline->setChecked(s.value(kKey + QStringLiteral("outline"), true).toBool());
    const int fk = s.value(kKey + QStringLiteral("foundation"), int(FoundationKind::Crawlspace)).toInt();
    m_found.wallHeight = s.value(kKey + QStringLiteral("fWall"), m_found.wallHeight).toDouble();
    m_found.basementWallHeight = s.value(kKey + QStringLiteral("fBasementWall"), m_found.basementWallHeight).toDouble();
    m_found.stemHeight = s.value(kKey + QStringLiteral("fExposed"), m_found.stemHeight).toDouble();
    m_found.slabAboveGrade = s.value(kKey + QStringLiteral("fSlabExposed"), m_found.slabAboveGrade).toDouble();
    m_found.footingWidth = s.value(kKey + QStringLiteral("footingWidth"), m_found.footingWidth).toDouble();
    m_found.footingDepth = s.value(kKey + QStringLiteral("footingDepth"), m_found.footingDepth).toDouble();
    m_found.frostDepth = s.value(kKey + QStringLiteral("frost"), m_found.frostDepth).toDouble();
    m_shownKind = -1;  // the stored values win over the boxes' defaults
    const int fi = m_foundation->findData(fk);
    m_foundation->blockSignals(true);
    m_foundation->setCurrentIndex(fi < 0 ? 0 : fi);
    m_foundation->blockSignals(false);
    len(m_barnWidth, "barnWidth");
    len(m_barnLength, "barnLength");
    len(m_eave, "eave");
    m_pitch->setValue(s.value(kKey + QStringLiteral("pitch"), 4.0).toDouble());
    m_barnSlab->setChecked(s.value(kKey + QStringLiteral("barnSlab"), true).toBool());
}

void NewProjectDialog::accept()
{
    QSettings s;
    const NewHouseOptions h = houseOptions();
    const barn::NewBarnOptions b = barnOptions();
    s.setValue(kKey + QStringLiteral("type"), int(type()));
    s.setValue(kKey + QStringLiteral("atStartup"), m_atStartup->isChecked());
    s.setValue(kKey + QStringLiteral("houseStart"), int(h.start));
    s.setValue(kKey + QStringLiteral("template"), m_templates->currentRow());
    s.setValue(kKey + QStringLiteral("barnStart"), int(b.start));
    s.setValue(kKey + QStringLiteral("width"), h.width);
    s.setValue(kKey + QStringLiteral("depth"), h.depth);
    s.setValue(kKey + QStringLiteral("wallHeight"), h.wallHeight);
    s.setValue(kKey + QStringLiteral("stories"), h.stories);
    s.setValue(kKey + QStringLiteral("outline"), h.drawOutline);
    s.setValue(kKey + QStringLiteral("foundation"), int(h.foundation.kind));
    s.setValue(kKey + QStringLiteral("fWall"), h.foundation.wallHeight);
    s.setValue(kKey + QStringLiteral("fBasementWall"), h.foundation.basementWallHeight);
    s.setValue(kKey + QStringLiteral("fExposed"), h.foundation.stemHeight);
    s.setValue(kKey + QStringLiteral("fSlabExposed"), h.foundation.slabAboveGrade);
    s.setValue(kKey + QStringLiteral("footingWidth"), h.foundation.footingWidth);
    s.setValue(kKey + QStringLiteral("footingDepth"), h.foundation.footingDepth);
    s.setValue(kKey + QStringLiteral("frost"), h.foundation.frostDepth);
    s.setValue(kKey + QStringLiteral("barnWidth"), b.width);
    s.setValue(kKey + QStringLiteral("barnLength"), b.length);
    s.setValue(kKey + QStringLiteral("eave"), b.eaveHeight);
    s.setValue(kKey + QStringLiteral("pitch"), b.pitch);
    s.setValue(kKey + QStringLiteral("barnSlab"), b.slab);
    QDialog::accept();
}

void NewProjectDialog::openRecent(int row)
{
    if (!m_recent || row < 0 || row >= m_recent->count())
        return;
    m_openPath = m_recent->item(row)->data(Qt::UserRole).toString();
    QDialog::accept();
}

bool NewProjectDialog::showAtStartup()
{
    return QSettings().value(kKey + QStringLiteral("atStartup"), true).toBool();
}
