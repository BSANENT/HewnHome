// The Plan set tab's tools for turning the plan into sheets: exporting all,
// one or a range of sheets under a good file name, laying out again while
// keeping your changes, favourite sheets, the template gallery, and sets kept
// side by side (a client presentation beside the permit set).
#include "layouttab.h"

#include "commands.h"
#include "document.h"
#include "layout.h"
#include "layoutmerge.h"
#include "layoutpaint.h"
#include "planscene.h"
#include "plansetlayout.h"
#include "sheettools.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QUndoStack>
#include <QUrl>
#include <QVBoxLayout>

using namespace hewn;

namespace {

QString appDataDir(const QString &sub)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QLatin1Char('/') + sub;
    QDir().mkpath(dir);
    return dir;
}

QString favouritesDir() { return appDataDir(QStringLiteral("favourite-sheets")); }

// A file name made from a name the user typed.
QString fileStem(const QString &name)
{
    QString s = name;
    s.replace(QRegularExpression(QStringLiteral("[^\\w\\- ]")), QStringLiteral("_"));
    return s.simplified().left(80);
}

// Where this plan's PDFs were last saved (per plan file), else the plan's own folder, else the last folder used.
QString pdfFolderKey(const QString &planPath)
{
    return QStringLiteral("planset/pdfFolder/") +
           QString::fromLatin1(QCryptographicHash::hash(planPath.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
}

QString rememberedPdfFolder(const QString &planPath)
{
    QSettings settings;
    for (const QString &dir : {planPath.isEmpty() ? QString() : settings.value(pdfFolderKey(planPath)).toString(),
                               planPath.isEmpty() ? QString() : QFileInfo(planPath).absolutePath(),
                               settings.value(QStringLiteral("planset/pdfFolder")).toString()})
        if (!dir.isEmpty() && QFileInfo(dir).isDir())
            return dir;
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

// The next free number in the series of `like` ("A-4" after A-1 to A-3).
QString nextSheetNumber(const LayoutSettings &l, const QString &like)
{
    int i = 0;
    while (i < like.size() && !like[i].isDigit())
        ++i;
    const QString prefix = like.left(i).isEmpty() ? QStringLiteral("A") : like.left(i);
    int last = 0;
    for (const LayoutSheet &sh : l.sheets)
        if (sh.number.startsWith(prefix))
            last = std::max(last, sh.number.mid(prefix.size()).section(QLatin1Char(' '), 0, 0).toInt());
    return prefix + QString::number(last + 1);
}

} // namespace

// ---- PDF: which sheets, its name and folder

QString LayoutTab::pdfFileName(const std::vector<int> &sheets) const
{
    const Project &p = m_doc->project();
    const bool all = sheets.empty() || int(sheets.size()) == int(p.layout.sheets.size());
    return planSetPdfName(p, jobTitle(), layoutSetName(p.layout), all ? QString() : sheetRangeLabel(p.layout, sheets));
}

void LayoutTab::exportPdfInteractive()
{
    const Project &p = m_doc->project();
    if (p.layout.sheets.empty()) {
        QMessageBox::information(this, tr("Export PDF"), tr("Lay out some sheets first: \"Lay out again\" builds the plan set."));
        return;
    }
    if (m_beforeExport && !m_beforeExport())
        return;
    const LayoutSettings &l = p.layout;
    const int count = int(l.sheets.size());
    const LayoutSheet &here = l.sheets[size_t(std::clamp(m_sheet, 0, count - 1))];

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Export PDF"));
    auto *form = new QFormLayout(&dlg);
    auto *all = new QRadioButton(count == 1 ? tr("The one sheet") : tr("All %1 sheets").arg(count), &dlg);
    auto *one = new QRadioButton(tr("This sheet: %1").arg(here.number.isEmpty() ? here.title : QStringLiteral("%1  %2").arg(here.number, here.title)), &dlg);
    auto *some = new QRadioButton(tr("These sheets:"), &dlg);
    auto *range = new QLineEdit(&dlg);
    range->setPlaceholderText(tr("A-1, A-3 to A-5"));
    range->setToolTip(tr("Sheet numbers or places in the set, with commas between and \"to\" for a run: A-1, A-3 to A-5, S-1 or 2-4"));
    auto *group = new QButtonGroup(&dlg);
    group->addButton(all);
    group->addButton(one);
    group->addButton(some);
    all->setChecked(true);
    auto *rangeRow = new QHBoxLayout;
    rangeRow->addWidget(some);
    rangeRow->addWidget(range, 1);
    auto *which = new QVBoxLayout;
    which->addWidget(all);
    which->addWidget(one);
    which->addLayout(rangeRow);
    form->addRow(tr("Sheets"), which);
    auto *problem = new QLabel(&dlg);
    problem->setStyleSheet(QStringLiteral("color: #b3261e;"));
    problem->hide();
    form->addRow(QString(), problem);

    auto *name = new QLineEdit(pdfFileName(), &dlg);
    name->setMinimumWidth(420);
    form->addRow(tr("File name"), name);
    QString folder = rememberedPdfFolder(m_doc->filePath());
    auto *folderLabel = new QLabel(QDir::toNativeSeparators(folder), &dlg);
    folderLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *change = new QPushButton(tr("Change…"), &dlg);
    auto *folderRow = new QHBoxLayout;
    folderRow->addWidget(folderLabel, 1);
    folderRow->addWidget(change);
    form->addRow(tr("Folder"), folderRow);
    connect(change, &QPushButton::clicked, &dlg, [&] {
        const QString dir = QFileDialog::getExistingDirectory(&dlg, tr("Save the PDF in"), folder);
        if (!dir.isEmpty()) {
            folder = dir;
            folderLabel->setText(QDir::toNativeSeparators(dir));
        }
    });
    auto *open = new QCheckBox(tr("Open the PDF when it's saved"), &dlg);
    open->setChecked(QSettings().value(QStringLiteral("planset/openPdfAfter"), true).toBool());
    form->addRow(QString(), open);
    auto *note = new QLabel(tr("Each sheet gets a bookmark, and the sheet index and section callouts jump to their sheets."), &dlg);
    note->setStyleSheet(QStringLiteral("color: #8a847c; font-size: 11px;"));
    form->addRow(QString(), note);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Save)->setText(tr("Save PDF"));
    form->addRow(buttons);

    // The sheets picked now; the name follows them until it is typed over.
    std::vector<int> picked;
    bool nameTyped = false;
    connect(name, &QLineEdit::textEdited, &dlg, [&] { nameTyped = true; });
    auto update = [&] {
        QString error;
        bool ok = true;
        picked.clear();
        if (one->isChecked())
            picked = {std::clamp(m_sheet, 0, count - 1)};
        else if (some->isChecked())
            ok = parseSheetRange(l, range->text(), &picked, &error);
        problem->setText(error);
        problem->setVisible(!ok);
        buttons->button(QDialogButtonBox::Save)->setEnabled(ok);
        if (ok && !nameTyped)
            name->setText(pdfFileName(picked));
    };
    connect(group, &QButtonGroup::buttonClicked, &dlg, update);
    connect(range, &QLineEdit::textEdited, &dlg, [&] {
        some->setChecked(true);
        update();
    });
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    update();
    if (dlg.exec() != QDialog::Accepted)
        return;

    QString file = name->text().trimmed();
    if (file.isEmpty())
        file = pdfFileName(picked);
    if (!file.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
        file += QStringLiteral(".pdf");
    const QString path = QDir(folder).filePath(file);
    if (QFileInfo::exists(path) &&
        QMessageBox::question(this, tr("Export PDF"), tr("%1 is already there. Replace it?").arg(file)) != QMessageBox::Yes)
        return;
    QSettings settings;
    settings.setValue(QStringLiteral("planset/pdfFolder"), folder);
    if (!m_doc->filePath().isEmpty())
        settings.setValue(pdfFolderKey(m_doc->filePath()), folder);
    settings.setValue(QStringLiteral("planset/openPdfAfter"), open->isChecked());

    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString error;
    const bool ok = exportPdf(path, &error, picked);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::warning(this, tr("Could not export PDF"), error);
        return;
    }
    if (m_afterExport)
        m_afterExport(path);
    if (open->isChecked())
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

// ---- Lay out again, keeping your changes

void LayoutTab::layOutAgain()
{
    const Project &p = m_doc->project();
    if (p.layout.sheets.empty()) {
        startPlanSet(false);
        return;
    }
    const bool client = p.layout.name == clientPresentationName();
    const LayoutSettings fresh = client ? clientPresentationLayout(p, p.layout) : planSetLayout(p, jobTitle(), true);
    LayoutMergeReport r;
    LayoutSettings merged = mergeLayout(p.layout, fresh, &r);

    // What would change, before anything does.
    auto list = [](const QStringList &items, int most = 12) {
        QString html = QStringLiteral("<ul style='margin-top: 2px'>");
        for (int i = 0; i < items.size() && i < most; ++i)
            html += QStringLiteral("<li>%1</li>").arg(items[i].toHtmlEscaped());
        if (items.size() > most)
            html += QStringLiteral("<li>%1</li>").arg(tr("and %1 more").arg(items.size() - most));
        return html + QStringLiteral("</ul>");
    };
    QString html;
    if (!r.changes.isEmpty())
        html += QStringLiteral("<p><b>%1</b></p>").arg(tr("Your changes stay")) + list(r.changes);
    if (!r.added.isEmpty())
        html += QStringLiteral("<p><b>%1</b></p>").arg(tr("New sheets")) + list(r.added);
    if (!r.updated.isEmpty())
        html += QStringLiteral("<p><b>%1</b> %2</p>")
                    .arg(tr("Updated from the plan as it is now:"),
                         r.updated.size() == 1 ? tr("1 sheet you hadn't changed") : tr("%1 sheets you hadn't changed").arg(r.updated.size()));
    if (!r.ownSheets.isEmpty())
        html += QStringLiteral("<p><b>%1</b></p>").arg(tr("Sheets you added, left as they are")) + list(r.ownSheets);
    if (!r.stayDeleted.isEmpty())
        html += QStringLiteral("<p><b>%1</b></p>").arg(tr("Sheets you deleted stay deleted")) + list(r.stayDeleted);
    if (!r.removed.isEmpty())
        html += QStringLiteral("<p><b>%1</b></p>").arg(tr("Taken out: no longer in the set")) + list(r.removed);

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Lay out again"));
    auto *col = new QVBoxLayout(&dlg);
    auto *intro = new QLabel(r.hasUserChanges() ? tr("The sheets are laid out again from the plan and the plan set settings. What you changed on them stays:")
                                                : tr("You haven't changed the sheets, so they are laid out again from the plan as it is now:"),
                             &dlg);
    intro->setWordWrap(true);
    col->addWidget(intro);
    auto *what = new QTextBrowser(&dlg);
    what->setHtml(html);
    what->setMinimumSize(520, 280);
    col->addWidget(what, 1);
    auto *buttons = new QDialogButtonBox(&dlg);
    QPushButton *keep = buttons->addButton(tr("Lay out again"), QDialogButtonBox::AcceptRole);
    QPushButton *over = buttons->addButton(tr("Start over"), QDialogButtonBox::DestructiveRole);
    over->setToolTip(tr("Lay every sheet out fresh, as the plan set puts them: your changes to the sheets are replaced"));
    buttons->addButton(QDialogButtonBox::Cancel);
    keep->setDefault(true);
    col->addWidget(buttons);
    int choice = 0;
    connect(keep, &QPushButton::clicked, &dlg, [&] {
        choice = 1;
        dlg.accept();
    });
    connect(over, &QPushButton::clicked, &dlg, [&] {
        choice = 2;
        dlg.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted || choice == 0)
        return;
    if (choice == 2) {
        LayoutSettings s = fresh;
        s.name = p.layout.name;
        stampLayoutBase(s);
        edit(tr("Lay out the plan set"), [s](LayoutSettings &l) { l = s; });
    } else {
        edit(tr("Lay out again"), [merged](LayoutSettings &l) { l = merged; });
    }
    setCurrentSheet(std::min(m_sheet, int(m_doc->project().layout.sheets.size()) - 1));
    m_canvas->zoomToFit();
}

// ---- Favourite sheets

QStringList LayoutTab::favouriteSheetNames()
{
    QStringList names;
    const QDir dir(favouritesDir());
    for (const QString &f : dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        QFile file(dir.filePath(f));
        if (file.open(QIODevice::ReadOnly))
            if (const QString n = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("name")).toString(); !n.isEmpty())
                names << n;
    }
    return names;
}

bool LayoutTab::removeFavouriteSheet(const QString &name)
{
    return QFile::remove(QDir(favouritesDir()).filePath(fileStem(name) + QStringLiteral(".json")));
}

void LayoutTab::saveFavouriteSheet(const QString &name)
{
    const FavouriteSheet f = makeFavouriteSheet(m_doc->project().layout, m_sheet, name);
    QFile file(QDir(favouritesDir()).filePath(fileStem(name) + QStringLiteral(".json")));
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(favouriteSheetToJson(f)).toJson()) < 0)
        QMessageBox::warning(this, tr("Could not save the favourite"), file.errorString());
}

void LayoutTab::addFavouriteSheet(const QString &name)
{
    QFile file(QDir(favouritesDir()).filePath(fileStem(name) + QStringLiteral(".json")));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const FavouriteSheet f = favouriteSheetFromJson(QJsonDocument::fromJson(file.readAll()).object());
    const Project &p = m_doc->project();
    LayoutSheet sh = placeFavouriteSheet(f, p.layout, p);
    const bool clash = std::any_of(p.layout.sheets.begin(), p.layout.sheets.end(), [&](const LayoutSheet &o) { return o.number == sh.number; });
    if (clash || sh.number.isEmpty())
        sh.number = nextSheetNumber(p.layout, sh.number);
    const int at = std::min(m_sheet + 1, int(p.layout.sheets.size()));
    edit(tr("Add %1").arg(f.name), [sh, at](LayoutSettings &l) { l.sheets.insert(l.sheets.begin() + std::min<size_t>(size_t(at), l.sheets.size()), sh); });
    setCurrentSheet(at);
}

// ---- The template gallery

QString LayoutTab::templateGalleryDir() { return appDataDir(QStringLiteral("sheet-templates")); }

void LayoutTab::applyTemplate(const LayoutTemplate &t, const QString &paper, bool landscape)
{
    edit(tr("Change sheet template"), [&](LayoutSettings &l) {
        const LayoutSettings before = l;
        const int digitsBefore = l.tmpl.numberDigits;
        l.tmpl = t;
        if (!paper.isEmpty()) {
            l.paper = paper;
            l.landscape = landscape;
        }
        refitLayoutViews(l, before);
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

void LayoutTab::showTemplateGallery()
{
    const Project &p = m_doc->project();
    struct Entry {
        QString name, description, file;  // file: saved in the gallery (can be removed)
        LayoutTemplate tmpl;
        QString paper;
        bool landscape = true;
    };
    std::vector<Entry> entries;
    entries.push_back({tr("As it is now"), tr("The template these sheets use now"), {}, p.layout.tmpl, {}, true});
    for (const BuiltInTemplate &b : builtInTemplates())
        entries.push_back({b.name, b.description, {}, withFirmDetails(b.tmpl, p.layout.tmpl), {}, true});
    if (!QSettings().value(QStringLiteral("layout/template")).toByteArray().isEmpty()) {
        Entry e{tr("My default"), tr("The template saved as your default"), {}, {}, {}, true};
        e.tmpl = defaultTemplate(&e.paper, &e.landscape);
        entries.push_back(e);
    }
    const QDir dir(templateGalleryDir());
    for (const QString &f : dir.entryList({QStringLiteral("*.hewnsheet")}, QDir::Files, QDir::Name)) {
        QFile file(dir.filePath(f));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        Entry e;
        e.tmpl = layoutTemplateFromJson(QJsonDocument::fromJson(file.readAll()).object(), &e.paper, &e.landscape);
        e.name = e.tmpl.name.isEmpty() ? QFileInfo(f).completeBaseName() : e.tmpl.name;
        e.description = tr("Saved in your gallery");
        e.file = dir.filePath(f);
        entries.push_back(e);
    }

    // A picture of this sheet under each template.
    const QSize thumb(240, 170);
    Project preview = p;
    LayoutPaintContext ctx = paintContext();
    ctx.project = &preview;
    auto picture = [&](const Entry &e) {
        LayoutSettings l = p.layout;
        const LayoutSettings before = l;
        l.tmpl = e.tmpl;
        if (!e.paper.isEmpty())
            l.paper = e.paper, l.landscape = e.landscape;
        if (l.sheets.empty())
            l.sheets.push_back({QStringLiteral("A-1"), tr("Floor plan"), {}, {}});
        else
            l.sheets = {l.sheets[size_t(std::clamp(m_sheet, 0, int(l.sheets.size()) - 1))]};
        refitLayoutViews(l, before);
        preview.layout = l;
        const auto [W, H] = layoutSheetSize(l);
        const double ppi = std::min((thumb.width() - 12) / W, (thumb.height() - 12) / H);
        QImage img(thumb, QImage::Format_ARGB32_Premultiplied);
        img.fill(QColor(0xe9, 0xe6, 0xe1));
        QPainter painter(&img);
        painter.setRenderHint(QPainter::Antialiasing);
        const QPointF origin((thumb.width() - W * ppi) / 2, (thumb.height() - H * ppi) / 2);
        painter.fillRect(QRectF(origin + QPointF(2, 2), QSizeF(W, H) * ppi), QColor(0, 0, 0, 40));
        painter.fillRect(QRectF(origin, QSizeF(W, H) * ppi), Qt::white);
        paintLayoutSheet(painter, origin, ppi, ctx, 0);
        return QPixmap::fromImage(img);
    };

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Sheet templates"));
    auto *col = new QVBoxLayout(&dlg);
    auto *intro = new QLabel(tr("Pick a border and title block. Your company's name, details and logo carry over to each."), &dlg);
    intro->setWordWrap(true);
    col->addWidget(intro);
    auto *grid = new QListWidget(&dlg);
    grid->setViewMode(QListView::IconMode);
    grid->setIconSize(thumb);
    grid->setGridSize(thumb + QSize(24, 44));
    grid->setResizeMode(QListView::Adjust);
    grid->setMovement(QListView::Static);
    grid->setWordWrap(true);
    grid->setMinimumSize(4 * (thumb.width() + 24) + 30, 2 * (thumb.height() + 44) + 20);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for (const Entry &e : entries) {
        auto *item = new QListWidgetItem(QIcon(picture(e)), e.name, grid);
        item->setToolTip(e.description);
    }
    QApplication::restoreOverrideCursor();
    grid->setCurrentRow(0);
    col->addWidget(grid, 1);
    auto *about = new QLabel(&dlg);
    about->setWordWrap(true);
    col->addWidget(about);
    auto *buttons = new QDialogButtonBox(&dlg);
    QPushButton *use = buttons->addButton(tr("Use this template"), QDialogButtonBox::AcceptRole);
    QPushButton *customise = buttons->addButton(tr("Customise…"), QDialogButtonBox::ActionRole);
    customise->setToolTip(tr("Use it, then change the border, title block, fonts, colours and logo"));
    QPushButton *save = buttons->addButton(tr("Add current to gallery…"), QDialogButtonBox::ActionRole);
    QPushButton *load = buttons->addButton(tr("Add from file…"), QDialogButtonBox::ActionRole);
    QPushButton *remove = buttons->addButton(tr("Remove"), QDialogButtonBox::ActionRole);
    buttons->addButton(QDialogButtonBox::Cancel);
    use->setDefault(true);
    col->addWidget(buttons);
    auto current = [&]() -> const Entry * {
        const int i = grid->currentRow();
        return i >= 0 && i < int(entries.size()) ? &entries[size_t(i)] : nullptr;
    };
    auto updateButtons = [&] {
        const Entry *e = current();
        about->setText(e ? QStringLiteral("<b>%1</b>: %2").arg(e->name.toHtmlEscaped(), e->description.toHtmlEscaped()) : QString());
        remove->setEnabled(e && !e->file.isEmpty());
        use->setEnabled(e);
    };
    connect(grid, &QListWidget::currentRowChanged, &dlg, updateButtons);
    connect(grid, &QListWidget::itemDoubleClicked, &dlg, &QDialog::accept);
    updateButtons();
    int action = 0;  // 1: use, 2: use and customise
    connect(use, &QPushButton::clicked, &dlg, [&] {
        action = 1;
        dlg.accept();
    });
    connect(grid, &QListWidget::itemDoubleClicked, &dlg, [&] { action = 1; });
    connect(customise, &QPushButton::clicked, &dlg, [&] {
        action = 2;
        dlg.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto addEntry = [&](const Entry &e) {
        entries.push_back(e);
        auto *item = new QListWidgetItem(QIcon(picture(e)), e.name, grid);
        item->setToolTip(e.description);
        grid->setCurrentItem(item);
    };
    auto saveToGallery = [&](const LayoutTemplate &t, const QString &paper, bool landscape) {
        const QString path = QDir(templateGalleryDir()).filePath(fileStem(t.name.isEmpty() ? tr("My template") : t.name) + QStringLiteral(".hewnsheet"));
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(layoutTemplateToJson(t, paper, landscape)).toJson()) < 0) {
            QMessageBox::warning(&dlg, tr("Could not save template"), f.errorString());
            return;
        }
        addEntry({t.name, tr("Saved in your gallery"), path, t, paper, landscape});
    };
    connect(save, &QPushButton::clicked, &dlg, [&] {
        bool ok = false;
        const QString n = QInputDialog::getText(&dlg, tr("Add to gallery"), tr("Name"), QLineEdit::Normal, p.layout.tmpl.name, &ok);
        if (!ok || n.trimmed().isEmpty())
            return;
        LayoutTemplate t = p.layout.tmpl;
        t.name = n.trimmed();
        saveToGallery(t, p.layout.paper, p.layout.landscape);
    });
    connect(load, &QPushButton::clicked, &dlg, [&] {
        const QString path = QFileDialog::getOpenFileName(&dlg, tr("Add a template"), QString(), tr("HewnHome sheet template (*.hewnsheet)"));
        if (path.isEmpty())
            return;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(&dlg, tr("Could not open template"), f.errorString());
            return;
        }
        QString paper;
        bool landscape = true;
        LayoutTemplate t = layoutTemplateFromJson(QJsonDocument::fromJson(f.readAll()).object(), &paper, &landscape);
        if (t.name.isEmpty())
            t.name = QFileInfo(path).completeBaseName();
        saveToGallery(t, paper, landscape);
    });
    connect(remove, &QPushButton::clicked, &dlg, [&] {
        const int i = grid->currentRow();
        if (i < 0 || i >= int(entries.size()) || entries[size_t(i)].file.isEmpty())
            return;
        if (QMessageBox::question(&dlg, tr("Remove template"), tr("Take %1 out of the gallery?").arg(entries[size_t(i)].name)) != QMessageBox::Yes)
            return;
        QFile::remove(entries[size_t(i)].file);
        entries.erase(entries.begin() + i);
        delete grid->takeItem(i);
    });
    if (dlg.exec() != QDialog::Accepted || !current())
        return;
    const Entry e = *current();
    if (e.tmpl != p.layout.tmpl || (!e.paper.isEmpty() && (e.paper != p.layout.paper || e.landscape != p.layout.landscape)))
        applyTemplate(e.tmpl, e.paper, e.landscape);
    if (action == 2)
        editTemplate();
}

// ---- Sets of sheets side by side

QStringList LayoutTab::setNames() const
{
    const Project &p = m_doc->project();
    QStringList names{layoutSetName(p.layout)};
    for (const LayoutSettings &l : p.otherLayouts)
        names << layoutSetName(l);
    return names;
}

void LayoutTab::switchToSet(int index)
{
    const Project &p = m_doc->project();
    if (index <= 0 || index > int(p.otherLayouts.size()))
        return;
    editProject(tr("Show %1").arg(setNames().value(index)), [index](Project &pr) {
        std::swap(pr.layout, pr.otherLayouts[size_t(index - 1)]);
        // The set shown first, the others in the order they were made.
        LayoutSettings was = pr.otherLayouts[size_t(index - 1)];
        pr.otherLayouts.erase(pr.otherLayouts.begin() + (index - 1));
        pr.otherLayouts.insert(pr.otherLayouts.begin(), was);
    });
    setCurrentSheet(0);
    m_canvas->zoomToFit();
}

void LayoutTab::startClientPresentation()
{
    const Project &p = m_doc->project();
    // Already made: show it.
    for (int i = 0; i < int(p.otherLayouts.size()); ++i)
        if (p.otherLayouts[size_t(i)].name == clientPresentationName()) {
            switchToSet(i + 1);
            return;
        }
    if (p.layout.name == clientPresentationName())
        return;
    LayoutSettings client = clientPresentationLayout(p, p.layout.sheets.empty() ? planSetLayout(p, jobTitle(), true) : p.layout);
    stampLayoutBase(client);
    editProject(tr("Make a client presentation"), [client](Project &pr) {
        if (!pr.layout.sheets.empty()) {
            if (pr.layout.name.isEmpty())
                pr.layout.name = QObject::tr("Permit set");
            pr.otherLayouts.insert(pr.otherLayouts.begin(), pr.layout);
        }
        pr.layout = client;
    });
    setCurrentSheet(0);
    m_canvas->zoomToFit();
}

QWidget *LayoutTab::buildSheetsExtras(QWidget *parent)
{
    auto *box = new QWidget(parent);
    auto *row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    auto *label = new QLabel(tr("Set"), box);
    m_set = new QComboBox(box);
    m_set->setToolTip(tr("The set of sheets you're working on. Keep a client presentation beside the permit set and switch between them here."));
    m_set->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    row->addWidget(label);
    row->addWidget(m_set, 1);
    connect(m_set, &QComboBox::activated, this, [this](int i) {
        const int data = m_set->itemData(i).toInt();
        if (data == -2) {
            startClientPresentation();
        } else if (data == -3) {
            const Project &p = m_doc->project();
            if (!p.otherLayouts.empty() &&
                QMessageBox::question(this, tr("Delete this set"), tr("Delete the %1 and its %2 sheets?")
                                                                       .arg(layoutSetName(p.layout).toLower())
                                                                       .arg(p.layout.sheets.size())) == QMessageBox::Yes) {
                editProject(tr("Delete %1").arg(layoutSetName(p.layout)), [](Project &pr) {
                    pr.layout = pr.otherLayouts.front();
                    pr.otherLayouts.erase(pr.otherLayouts.begin());
                });
                setCurrentSheet(0);
                m_canvas->zoomToFit();
            }
        } else if (data > 0) {
            switchToSet(data);
        }
        refreshSets();
    });
    return box;
}

void LayoutTab::refreshSets()
{
    if (!m_set)
        return;
    const bool was = m_set->blockSignals(true);
    m_set->clear();
    const QStringList names = setNames();
    for (int i = 0; i < names.size(); ++i)
        m_set->addItem(names[i], i);
    m_set->insertSeparator(m_set->count());
    const Project &p = m_doc->project();
    const bool hasClient = p.layout.name == clientPresentationName() ||
                           std::any_of(p.otherLayouts.begin(), p.otherLayouts.end(), [](const LayoutSettings &l) { return l.name == clientPresentationName(); });
    if (!hasClient)
        m_set->addItem(tr("New client presentation"), -2);
    if (!p.otherLayouts.empty())
        m_set->addItem(tr("Delete this set…"), -3);
    m_set->setCurrentIndex(0);
    m_set->blockSignals(was);
}
