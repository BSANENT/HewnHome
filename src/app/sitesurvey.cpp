#include "sitesurvey.h"

#include "commands.h"
#include "document.h"
#include "site.h"
#include "survey.h"
#include "units.h"

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QUndoStack>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <cmath>

using namespace hewn;

namespace {

void commit(Document *doc, const QString &text, const Project &after)
{
    Project before = doc->project();
    doc->project() = after;
    doc->notifyChanged();
    doc->undoStack()->push(new SnapshotCommand(doc, text, std::move(before), after));
}

Vec2 lotCentre(const Project &p)
{
    const SitePlan plan = sitePlan(p);
    Vec2 c;
    for (Vec2 v : plan.lot)
        c = c + v;
    if (!plan.lot.empty())
        c = c * (1.0 / double(plan.lot.size()));
    return c;
}

QString feet(double mm) { return QString::number(mm / units::feet(1), 'f', 2) + QStringLiteral("'"); }

} // namespace

bool importSurveyFile(Document *doc, QWidget *parent)
{
    QSettings settings;
    const QString path = QFileDialog::getOpenFileName(parent, QObject::tr("Import a survey"),
                                                      settings.value(QStringLiteral("survey/dir")).toString(),
                                                      QObject::tr("Survey points (*.csv *.txt *.pnt *.dxf);;All files (*)"));
    if (path.isEmpty())
        return false;
    settings.setValue(QStringLiteral("survey/dir"), QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(parent, QObject::tr("Import a survey"), QObject::tr("The file can't be opened."));
        return false;
    }
    const QByteArray data = f.readAll();
    QString error, order;
    std::vector<RawSurveyPoint> raw;
    const bool dxf = path.endsWith(QStringLiteral(".dxf"), Qt::CaseInsensitive);
    if (dxf) {
        raw = parseSurveyDxf(data, &error);
    } else {
        QStringList choices{QObject::tr("Feet (US survey)"), QObject::tr("Metres")};
        bool ok = false;
        const QString unit = QInputDialog::getItem(parent, QObject::tr("Import a survey"),
                                                   QObject::tr("The file's northings, eastings and elevations are in:"), choices, 0, false, &ok);
        if (!ok)
            return false;
        raw = parseSurveyCsv(QString::fromUtf8(data), unit == choices[0] ? 304.8006096 : 1000.0, &order, &error);
    }
    if (raw.size() < 3) {
        QMessageBox::warning(parent, QObject::tr("Import a survey"),
                             error.isEmpty() ? QObject::tr("Fewer than three points with elevations were found in the file.") : error);
        return false;
    }
    Project p = doc->project();
    p.site.surveyPoints = placeSurveyPoints(raw, p.site, lotCentre(p));
    p.site.surveySource = QFileInfo(path).fileName();
    double lo = 1e300, hi = -1e300;
    for (const SurveyPoint &s : p.site.surveyPoints)
        lo = std::min(lo, s.z), hi = std::max(hi, s.z);
    commit(doc, QObject::tr("Import survey"), p);
    QMessageBox::information(parent, QObject::tr("Import a survey"),
                             QObject::tr("%1 points read%2. The ground runs from %3 to %4.\n\n"
                                         "The points are centred on the lot and turned to the site's north. "
                                         "The site plan now draws its contours from them.")
                                 .arg(raw.size())
                                 .arg(order.isEmpty() ? QString() : QObject::tr(" (%1 order)").arg(order))
                                 .arg(feet(lo), feet(hi)));
    return true;
}

namespace {

// Waits for a reply without blocking the window; returns its JSON, or null.
QJsonDocument fetchJson(QNetworkAccessManager &net, const QUrl &url, QString *error)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("HewnHome"));
    req.setTransferTimeout(20000);
    QNetworkReply *reply = net.get(req);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        if (error)
            *error = reply->errorString();
        return {};
    }
    return QJsonDocument::fromJson(reply->readAll());
}

} // namespace

bool lookupUsgsElevations(Document *doc, QWidget *parent)
{
    const Project &cur = doc->project();
    QString address = cur.info.address.trimmed();
    if (!cur.info.cityStateZip.trimmed().isEmpty())
        address += QStringLiteral(", ") + cur.info.cityStateZip.trimmed();
    if (address.isEmpty())
        address = cur.planSet.address;
    bool ok = false;
    address = QInputDialog::getText(parent, QObject::tr("Ground from USGS"),
                                    QObject::tr("The lot's street address (US only). Elevations come from the USGS 3D Elevation Program,\n"
                                                "about 1 m resolution in most places. Good for planning, not a substitute for a survey."),
                                    QLineEdit::Normal, address, &ok);
    if (!ok || address.trimmed().isEmpty())
        return false;

    QNetworkAccessManager net;
    QString error;
    QUrl geo(QStringLiteral("https://geocoding.geo.census.gov/geocoder/locations/onelineaddress"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("address"), address.trimmed());
    q.addQueryItem(QStringLiteral("benchmark"), QStringLiteral("Public_AR_Current"));
    q.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    geo.setQuery(q);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QJsonDocument g = fetchJson(net, geo, &error);
    QApplication::restoreOverrideCursor();
    const QJsonArray matches = g.object().value(QStringLiteral("result")).toObject().value(QStringLiteral("addressMatches")).toArray();
    if (matches.isEmpty()) {
        QMessageBox::warning(parent, QObject::tr("Ground from USGS"),
                             error.isEmpty() ? QObject::tr("The address wasn't found. Try the full street address with city, state and ZIP.")
                                             : QObject::tr("The address lookup failed: %1").arg(error));
        return false;
    }
    const QJsonObject c = matches[0].toObject().value(QStringLiteral("coordinates")).toObject();
    const double lon0 = c.value(QStringLiteral("x")).toDouble(), lat0 = c.value(QStringLiteral("y")).toDouble();

    // A grid over the lot and a little past it.
    Project p = cur;
    const SitePlan plan = sitePlan(p);
    if (plan.lot.empty())
        return false;
    Vec2 lo{1e300, 1e300}, hi{-1e300, -1e300};
    for (Vec2 v : plan.lot)
        lo = {std::min(lo.x, v.x), std::min(lo.y, v.y)}, hi = {std::max(hi.x, v.x), std::max(hi.y, v.y)};
    const double margin = units::feet(15);
    lo = lo - Vec2{margin, margin}, hi = hi + Vec2{margin, margin};
    const Vec2 centre = lotCentre(p);
    const double spacing = std::max(units::feet(15), std::max(hi.x - lo.x, hi.y - lo.y) / 10.0);
    const int nx = std::max(3, int(std::ceil((hi.x - lo.x) / spacing)) + 1);
    const int ny = std::max(3, int(std::ceil((hi.y - lo.y) / spacing)) + 1);
    const double a = p.site.northAngle * M_PI / 180.0;
    const Vec2 north{std::sin(a), std::cos(a)}, east{std::cos(a), -std::sin(a)};
    const double mPerDegLat = 111320.0, mPerDegLon = 111320.0 * std::cos(lat0 * M_PI / 180.0);

    QProgressDialog progress(QObject::tr("Looking up ground elevations…"), QObject::tr("Cancel"), 0, nx * ny, parent);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    std::vector<SurveyPoint> pts;
    int done = 0, failed = 0;
    for (int j = 0; j < ny && !progress.wasCanceled(); ++j)
        for (int i = 0; i < nx && !progress.wasCanceled(); ++i) {
            const Vec2 at{lo.x + (hi.x - lo.x) * i / (nx - 1), lo.y + (hi.y - lo.y) * j / (ny - 1)};
            const Vec2 d = at - centre;
            const double n = dot(d, north) / 1000.0, e = dot(d, east) / 1000.0;
            QUrl u(QStringLiteral("https://epqs.nationalmap.gov/v1/json"));
            QUrlQuery uq;
            uq.addQueryItem(QStringLiteral("x"), QString::number(lon0 + e / mPerDegLon, 'f', 8));
            uq.addQueryItem(QStringLiteral("y"), QString::number(lat0 + n / mPerDegLat, 'f', 8));
            uq.addQueryItem(QStringLiteral("wkid"), QStringLiteral("4326"));
            uq.addQueryItem(QStringLiteral("units"), QStringLiteral("Feet"));
            u.setQuery(uq);
            const QJsonDocument r = fetchJson(net, u, &error);
            bool numOk = false;
            const QJsonValue v = r.object().value(QStringLiteral("value"));
            const double ft = v.isString() ? v.toString().toDouble(&numOk) : (v.isDouble() ? (numOk = true, v.toDouble()) : 0);
            if (numOk && ft > -1000)
                pts.push_back({at, units::feet(ft), QStringLiteral("USGS")});
            else
                ++failed;
            progress.setValue(++done);
        }
    if (progress.wasCanceled())
        return false;
    if (pts.size() < 3) {
        QMessageBox::warning(parent, QObject::tr("Ground from USGS"),
                             QObject::tr("The elevation service didn't answer%1.").arg(error.isEmpty() ? QString() : QStringLiteral(": ") + error));
        return false;
    }
    p.site.surveyPoints = std::move(pts);
    p.site.surveySource = QStringLiteral("USGS 3DEP");
    if (p.site.contourInterval <= 0)
        p.site.contourInterval = units::feet(1);
    commit(doc, QObject::tr("Ground from USGS"), p);
    QMessageBox::information(parent, QObject::tr("Ground from USGS"),
                             QObject::tr("%1 elevations placed over the lot%2. The site plan draws its contours from them. "
                                         "Floors > Grades and floor height shows the ground at the house corners and a suggested floor.")
                                 .arg(p.site.surveyPoints.size())
                                 .arg(failed ? QObject::tr(" (%1 missing)").arg(failed) : QString()));
    return true;
}

bool editSiteGrades(Document *doc, QWidget *parent)
{
    const Project &cur = doc->project();
    const HouseGrades g = houseGrades(cur);
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Grades and floor height"));
    auto *lay = new QVBoxLayout(&dlg);
    auto *form = new QFormLayout;
    lay->addLayout(form);
    auto lengthEdit = [](double mm) {
        auto *e = new QLineEdit(mm != 0 ? QString::number(mm / units::feet(1), 'f', 2) : QString());
        e->setPlaceholderText(QObject::tr("feet, e.g. 5280.50"));
        return e;
    };
    form->addRow(new QLabel(cur.site.surveyPoints.size() >= 3
                                ? QObject::tr("Ground from %1 (%2 points).").arg(cur.site.surveySource).arg(cur.site.surveyPoints.size())
                                : QObject::tr("No survey yet: import one or look up the ground from USGS for grades at the house.")));
    if (g.valid) {
        QStringList corners;
        for (size_t i = 0; i < g.corners.size(); ++i)
            corners << feet(g.corners[i].second);
        auto *c = new QLabel(corners.join(QStringLiteral(", ")));
        c->setWordWrap(true);
        form->addRow(QObject::tr("Ground at the corners"), c);
        form->addRow(QObject::tr("Highest / lowest"), new QLabel(QStringLiteral("%1 / %2 (%3 of fall)").arg(feet(g.highest), feet(g.lowest), feet(g.highest - g.lowest))));
        form->addRow(QObject::tr("Suggested floor"), new QLabel(feet(g.suggestedFloor)));
        form->addRow(QObject::tr("Suggested garage slab"), new QLabel(feet(g.suggestedGarage)));
    }
    auto *floor = lengthEdit(cur.site.floorElevation);
    form->addRow(QObject::tr("Finished floor elevation"), floor);
    if (g.valid) {
        auto *use = new QPushButton(QObject::tr("Use the suggested floor"));
        QObject::connect(use, &QPushButton::clicked, &dlg, [floor, g] { floor->setText(QString::number(g.suggestedFloor / units::feet(1), 'f', 2)); });
        form->addRow(QString(), use);
    }
    auto *bm = lengthEdit(cur.site.benchmarkSet ? cur.site.benchmarkElevation : 0);
    form->addRow(QObject::tr("Benchmark elevation"), bm);
    auto *note = new QLabel(QObject::tr("A benchmark is a known elevation on site (a nail in the curb, a monument). "
                                        "Setting it shifts every survey point so the ground near the lot's front-left corner matches."));
    note->setWordWrap(true);
    form->addRow(note);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    lay->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted)
        return false;
    Project p = cur;
    bool ok = false;
    const double ff = floor->text().toDouble(&ok);
    p.site.floorElevation = ok ? units::feet(ff) : 0;
    const double b = bm->text().toDouble(&ok);
    if (ok && !bm->text().trimmed().isEmpty()) {
        const SitePlan plan = sitePlan(p);
        const Vec2 at = plan.lot.empty() ? Vec2{} : plan.lot.front();
        const double newBm = units::feet(b);
        if (const auto ground = groundElevation(p.site, at); ground && !p.site.benchmarkSet) {
            const double shift = newBm - *ground;
            for (SurveyPoint &s : p.site.surveyPoints)
                s.z += shift;
        } else if (p.site.benchmarkSet) {
            const double shift = newBm - p.site.benchmarkElevation;
            for (SurveyPoint &s : p.site.surveyPoints)
                s.z += shift;
        }
        p.site.benchmarkAt = at;
        p.site.benchmarkElevation = newBm;
        p.site.benchmarkSet = true;
    } else if (bm->text().trimmed().isEmpty()) {
        p.site.benchmarkSet = false;
    }
    if (p.site == cur.site)
        return false;
    commit(doc, QObject::tr("Change grades"), p);
    return true;
}

bool clearSurvey(Document *doc, QWidget *parent)
{
    if (doc->project().site.surveyPoints.empty())
        return false;
    if (QMessageBox::question(parent, QObject::tr("Clear survey"), QObject::tr("Remove the %1 survey points? Contours go back to the lot-corner grades.")
                                                                       .arg(doc->project().site.surveyPoints.size())) != QMessageBox::Yes)
        return false;
    Project p = doc->project();
    p.site.surveyPoints.clear();
    p.site.surveySource.clear();
    p.site.benchmarkSet = false;
    commit(doc, QObject::tr("Clear survey"), p);
    return true;
}
