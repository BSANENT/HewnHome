// MainWindow's plan reuse: the plan library (save a house, start a job from
// one), mirroring the whole house, and kitchen finishes for a whole kitchen.
// Print presets live in the plan set dialog and the Layout tab. The model work
// is in core/library.
#include "mainwindow.h"
#include "icons.h"

#include "cabinets.h"
#include "commands.h"
#include "document.h"
#include "library.h"
#include "planscene.h"
#include "planview.h"
#include "theme.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QVBoxLayout>

using namespace hewn;

namespace {

QMenu *menuNamed(QMenuBar *bar, const QString &title)
{
    for (QAction *a : bar->actions())
        if (a->menu() && a->text() == title)
            return a->menu();
    return nullptr;
}

QString libraryDir() { return QSettings().value(QStringLiteral("planLibraryDir"), defaultLibraryDir()).toString(); }

QString picturePath(const QString &plan) { return plan.left(plan.size() - 5) + QStringLiteral(".png"); }

// The first floor drawn small on light paper, for the library card.
QImage planPicture(const Project &project, QSize size)
{
    Project p = project;
    for (const Level &l : p.levels())
        if (std::any_of(p.walls().begin(), p.walls().end(), [&](const Wall &w) { return w.level == l.id; })) {
            p.setActiveLevel(l.id);
            break;
        }
    PrintColors light;
    PlanScene scene;
    scene.rebuild(p);
    scene.setPrintMode(true);
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    QPainter painter(&img);
    painter.setRenderHint(QPainter::Antialiasing);
    QRectF source = scene.itemsBoundingRect();
    source.adjust(-600, -600, 600, 600);
    scene.render(&painter, QRectF(QPointF(0, 0), size), source, Qt::KeepAspectRatio);
    return img;
}

template <typename F>
void snapshotEdit(Document *doc, const QString &text, F change)
{
    Project before = doc->project();
    change(doc->project());
    doc->notifyChanged();
    doc->undoStack()->push(new SnapshotCommand(doc, text, std::move(before), doc->project()));
}

} // namespace

void MainWindow::createLibraryTools()
{
    QMenu *file = menuNamed(menuBar(), tr("&File"));
    QMenu *edit = menuNamed(menuBar(), tr("&Edit"));

    auto *fromLibrary = new QAction(tr("New from plan library…"), this);
    fromLibrary->setToolTip(tr("Start a new job from one of your own saved houses"));
    connect(fromLibrary, &QAction::triggered, this, &MainWindow::newFromLibrary);
    auto *toLibrary = new QAction(tr("Save to plan library…"), this);
    toLibrary->setToolTip(tr("Keep this house as a plan to start new jobs from (the job's client and address aren't carried over)"));
    connect(toLibrary, &QAction::triggered, this, &MainWindow::saveToPlanLibrary);
    if (file) {
        // Beside New from template.
        QAction *after = nullptr;
        const auto actions = file->actions();
        for (int i = 0; i < actions.size(); ++i)
            if (actions[i]->text().remove(QLatin1Char('&')).startsWith(tr("New from template")))
                after = i + 1 < actions.size() ? actions[i + 1] : nullptr;
        file->insertAction(after, fromLibrary);
        file->insertAction(after, toLibrary);
    }

    auto mirror = [this](bool leftRight) {
        snapshotEdit(m_doc, leftRight ? tr("Mirror whole plan left to right") : tr("Mirror whole plan top to bottom"),
                     [&](Project &p) { mirrorWholePlan(p, leftRight); });
        m_view->zoomToFit();
    };
    auto *mirrorLR = new QAction(tr("Mirror whole plan left to right"), this);
    mirrorLR->setToolTip(tr("Flip the house, every floor, with its doors, cabinets, stairs and roof: the reverse plan of the same house"));
    connect(mirrorLR, &QAction::triggered, this, [mirror] { mirror(true); });
    auto *mirrorTB = new QAction(tr("Mirror whole plan top to bottom"), this);
    connect(mirrorTB, &QAction::triggered, this, [mirror] { mirror(false); });
    if (edit) {
        edit->addSeparator();
        edit->addAction(mirrorLR);
        edit->addAction(mirrorTB);
    }

    auto *finishes = new QAction(tr("Kitchen finishes…"), this);
    finishes->setToolTip(tr("Cabinet door style, countertop, edge, backsplash, crown and light rail for every cabinet in the kitchen at once"));
    connect(finishes, &QAction::triggered, this, &MainWindow::kitchenFinishes);
    finishes->setIcon(toolIcon(QStringLiteral("finishes")));
    m_options[Tool::Fixture].push_back(finishes);
    if (QMenu *draw = menuNamed(menuBar(), tr("&Draw")))
        for (QAction *a : draw->actions())
            if (a->menu() && a->text() == tr("Plan helpers")) {
                const auto items = a->menu()->actions();
                a->menu()->insertAction(items.size() > 2 ? items[2] : nullptr, finishes);  // after the kitchen and bath layouts
            }
}

void MainWindow::saveToPlanLibrary()
{
    const Project &p = m_doc->project();
    if (p.walls().empty()) {
        QMessageBox::information(this, tr("Save to plan library"), tr("Draw a house first."));
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Save to plan library"));
    auto *form = new QFormLayout(&dialog);
    QString suggested = p.info.projectName.isEmpty() ? p.planSet.projectName : p.info.projectName;
    if (suggested.isEmpty() && !m_doc->filePath().isEmpty())
        suggested = QFileInfo(m_doc->filePath()).completeBaseName();
    auto *name = new QLineEdit(suggested, &dialog);
    name->setPlaceholderText(tr("Like \"Cedar ranch\" or \"Lot 14 two-story\""));
    form->addRow(tr("Name"), name);
    auto *description = new QLineEdit(&dialog);
    description->setPlaceholderText(tr("Optional: what it's good for"));
    form->addRow(tr("Note"), description);
    form->addRow(new QLabel(describePlan(p).summary(), &dialog));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || name->text().trimmed().isEmpty())
        return;
    const QString dir = libraryDir();
    for (const LibraryPlan &existing : listLibrary(dir))
        if (existing.name.compare(name->text().trimmed(), Qt::CaseInsensitive) == 0 &&
            QMessageBox::question(this, tr("Save to plan library"), tr("Replace the plan called %1 in the library?").arg(existing.name)) !=
                QMessageBox::Yes)
            return;
    QString error;
    const QString path = saveToLibrary(p, dir, name->text(), description->text(), &error);
    if (path.isEmpty()) {
        QMessageBox::warning(this, tr("Save to plan library"), error);
        return;
    }
    planPicture(p, QSize(360, 240)).save(picturePath(path));
    statusBar()->showMessage(tr("Saved %1 to the plan library").arg(name->text().trimmed()), 5000);
}

void MainWindow::newFromLibrary()
{
    const QString dir = libraryDir();
    std::vector<LibraryPlan> plans = listLibrary(dir);
    if (plans.empty()) {
        QMessageBox::information(this, tr("Plan library"),
                                 tr("Your plan library is empty. Open a house you've drawn and use File > Save to plan library… "
                                    "to keep it as a plan to start new jobs from."));
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("New from plan library"));
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(tr("Start a new job from one of your houses. Client and address details start blank."), &dialog));
    auto *list = new QListWidget(&dialog);
    list->setViewMode(QListView::IconMode);
    list->setIconSize(QSize(240, 160));
    list->setGridSize(QSize(270, 230));
    list->setResizeMode(QListView::Adjust);
    list->setMovement(QListView::Static);
    list->setWordWrap(true);
    list->setMinimumSize(840, 520);
    auto fill = [&] {
        list->clear();
        for (size_t i = 0; i < plans.size(); ++i) {
            const LibraryPlan &plan = plans[i];
            QPixmap pic(picturePath(plan.path));
            auto *item = new QListWidgetItem(QIcon(pic), QStringLiteral("%1\n%2").arg(plan.name, plan.summary()), list);
            item->setToolTip(plan.description.isEmpty() ? plan.summary() : plan.description);
            item->setData(Qt::UserRole, int(i));
        }
        list->setCurrentRow(0);
    };
    fill();
    layout->addWidget(list, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Start plan"));
    auto *mirrored = new QCheckBox(tr("Reversed (mirrored left to right)"), &dialog);
    auto *remove = new QPushButton(tr("Remove from library"), &dialog);
    auto *row = new QHBoxLayout;
    row->addWidget(mirrored);
    row->addStretch();
    row->addWidget(remove);
    row->addWidget(buttons);
    layout->addLayout(row);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        if (!list->currentItem())
            return;
        const size_t i = size_t(list->currentItem()->data(Qt::UserRole).toInt());
        if (QMessageBox::question(&dialog, tr("Plan library"), tr("Remove %1 from the library?").arg(plans[i].name)) != QMessageBox::Yes)
            return;
        removeFromLibrary(plans[i]);
        plans = listLibrary(dir);
        if (plans.empty())
            dialog.reject();
        else
            fill();
    });
    if (dialog.exec() != QDialog::Accepted || !list->currentItem())
        return;
    const LibraryPlan plan = plans[size_t(list->currentItem()->data(Qt::UserRole).toInt())];
    if (!confirmDiscard())
        return;
    Project p;
    QString error;
    if (!startFromLibrary(plan, p, &error)) {
        QMessageBox::warning(this, tr("Plan library"), error);
        return;
    }
    if (mirrored->isChecked())
        mirrorWholePlan(p, true);
    m_doc->newProject(p);
    m_view->zoomToFit();
    statusBar()->showMessage(tr("Started from %1%2").arg(plan.name, mirrored->isChecked() ? tr(", reversed") : QString()), 5000);
}

void MainWindow::kitchenFinishes()
{
    const Room *room = roomForLayout(RoomType::Kitchen);
    if (!room) {
        QMessageBox::information(this, tr("Kitchen finishes"), tr("Select the kitchen room first (click inside it in Select)."));
        return;
    }
    const Id roomId = room->id;
    const KitchenFinish now = kitchenFinishOf(m_doc->project(), roomId);
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Kitchen finishes"));
    auto *form = new QFormLayout(&dialog);
    form->addRow(new QLabel(tr("For every cabinet in %1:").arg(room->name.toHtmlEscaped()), &dialog));
    auto combo = [&](const QString &label, int count, auto nameOf, int current) {
        auto *c = new QComboBox(&dialog);
        for (int i = 0; i < count; ++i)
            c->addItem(nameOf(i), i);
        c->setCurrentIndex(current);
        form->addRow(label, c);
        return c;
    };
    auto *style = combo(tr("Door style"), int(kLastCabinetStyle) + 1, [](int i) { return cabinetStyleName(CabinetStyle(i)); }, int(now.style));
    auto *counter = combo(tr("Countertop"), int(kLastCounterKind) + 1, [](int i) { return counterName(CounterKind(i)); }, int(now.counter));
    auto *edge = combo(tr("Edge"), int(kLastCounterEdge) + 1, [](int i) { return counterEdgeName(CounterEdge(i)); }, int(now.edge));
    auto *splash = combo(tr("Backsplash"), int(kLastBacksplash) + 1, [](int i) { return backsplashName(Backsplash(i)); }, int(now.backsplash));
    auto *crown = new QCheckBox(tr("Crown molding on the wall and tall cabinets"), &dialog);
    crown->setChecked(now.crown);
    form->addRow(QString(), crown);
    auto *rail = new QCheckBox(tr("Light rail under the wall cabinets"), &dialog);
    rail->setChecked(now.lightRail);
    form->addRow(QString(), rail);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Apply"));
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    KitchenFinish k;
    k.style = CabinetStyle(style->currentData().toInt());
    k.counter = CounterKind(counter->currentData().toInt());
    k.edge = CounterEdge(edge->currentData().toInt());
    k.backsplash = Backsplash(splash->currentData().toInt());
    k.crown = crown->isChecked();
    k.lightRail = rail->isChecked();
    int n = 0;
    snapshotEdit(m_doc, tr("Kitchen finishes"), [&](Project &p) { n = applyKitchenFinish(p, roomId, k); });
    statusBar()->showMessage(tr("%n cabinet(s) changed", nullptr, n), 5000);
}
