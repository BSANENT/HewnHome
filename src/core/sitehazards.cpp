#include "sitehazards.h"

#include "projectinfo.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QUrlQuery>

namespace hewn {

QString siteAddressLine(const Project &p)
{
    QString line = p.info.address.trimmed();
    if (line.isEmpty())
        line = p.planSet.address.trimmed();
    const QString city = p.info.cityStateZip.trimmed();
    if (!city.isEmpty() && !line.contains(city))
        line += (line.isEmpty() ? QString() : QStringLiteral(", ")) + city;
    return line;
}

QUrl censusGeocodeUrl(const QString &address)
{
    QUrl url(QStringLiteral("https://geocoding.geo.census.gov/geocoder/locations/onelineaddress"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("address"), address.trimmed());
    q.addQueryItem(QStringLiteral("benchmark"), QStringLiteral("Public_AR_Current"));
    q.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    url.setQuery(q);
    return url;
}

GeoMatch parseCensusGeocode(const QByteArray &json)
{
    GeoMatch m;
    const QJsonArray matches =
        QJsonDocument::fromJson(json).object().value(QStringLiteral("result")).toObject().value(QStringLiteral("addressMatches")).toArray();
    if (matches.isEmpty())
        return m;
    const QJsonObject first = matches.first().toObject();
    const QJsonObject c = first.value(QStringLiteral("coordinates")).toObject();
    if (!c.contains(QStringLiteral("x")) || !c.contains(QStringLiteral("y")))
        return m;
    m.lon = c.value(QStringLiteral("x")).toDouble();
    m.lat = c.value(QStringLiteral("y")).toDouble();
    m.state = first.value(QStringLiteral("addressComponents")).toObject().value(QStringLiteral("state")).toString().toUpper();
    m.matched = first.value(QStringLiteral("matchedAddress")).toString();
    m.ok = true;
    return m;
}

QUrl usgsSeismicUrl(double lat, double lon)
{
    QUrl url(QStringLiteral("https://earthquake.usgs.gov/ws/building-codes/asce7-16/calculate"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("latitude"), QString::number(lat, 'f', 5));
    q.addQueryItem(QStringLiteral("longitude"), QString::number(lon, 'f', 5));
    q.addQueryItem(QStringLiteral("riskCategory"), QStringLiteral("II"));
    q.addQueryItem(QStringLiteral("siteClass"), QStringLiteral("D"));
    q.addQueryItem(QStringLiteral("title"), QStringLiteral("HewnHome"));
    url.setQuery(q);
    return url;
}

namespace {
// The object holding "sds", wherever the service nests it (response.data).
QJsonObject findSeismic(const QJsonValue &v, int depth = 0)
{
    if (depth > 6)
        return {};
    if (v.isObject()) {
        const QJsonObject o = v.toObject();
        if (o.contains(QStringLiteral("sds")) && o.value(QStringLiteral("sds")).isDouble())
            return o;
        for (auto it = o.begin(); it != o.end(); ++it)
            if (QJsonObject f = findSeismic(it.value(), depth + 1); !f.isEmpty())
                return f;
    } else if (v.isArray()) {
        for (const QJsonValue &e : v.toArray())
            if (QJsonObject f = findSeismic(e, depth + 1); !f.isEmpty())
                return f;
    }
    return {};
}
} // namespace

SeismicResult parseUsgsSeismic(const QByteArray &json)
{
    SeismicResult r;
    const QJsonObject d = findSeismic(QJsonDocument::fromJson(json).object());
    if (d.isEmpty())
        return r;
    r.ss = d.value(QStringLiteral("ss")).toDouble();
    r.s1 = d.value(QStringLiteral("s1")).toDouble();
    r.sds = d.value(QStringLiteral("sds")).toDouble();
    r.sd1 = d.value(QStringLiteral("sd1")).toDouble();
    r.ok = true;
    return r;
}

QString ircSeismicCategory(double sds)
{
    if (sds <= 0.17)
        return QStringLiteral("A");
    if (sds <= 0.33)
        return QStringLiteral("B");
    if (sds <= 0.50)
        return QStringLiteral("C");
    if (sds <= 0.67)
        return QStringLiteral("D0");
    if (sds <= 0.83)
        return QStringLiteral("D1");
    if (sds <= 1.25)
        return QStringLiteral("D2");
    return QStringLiteral("E");
}

const StateDesignValues *stateDesignValues(const QString &abbr)
{
    // Inland wind speed (ASCE 7-16 Figure 26.5-1B, risk category II), ground
    // snow at low elevation (ASCE 7-16 Figure 7.2-1 / IRC Figure R301.2(5))
    // and the IECC climate zone covering most of the state.
    static const StateDesignValues states[] = {
        {"AL", "Alabama", 115, 5, "3A", true, false},       {"AK", "Alaska", 130, 50, "7", false, true},
        {"AZ", "Arizona", 100, 5, "2B", false, true},       {"AR", "Arkansas", 112, 10, "3A", false, false},
        {"CA", "California", 95, 0, "3B", false, true},     {"CO", "Colorado", 110, 30, "5B", false, true},
        {"CT", "Connecticut", 120, 30, "5A", true, false},  {"DE", "Delaware", 115, 20, "4A", true, false},
        {"DC", "District of Columbia", 110, 25, "4A", false, false}, {"FL", "Florida", 140, 0, "2A", true, false},
        {"GA", "Georgia", 115, 5, "3A", true, false},        {"HI", "Hawaii", 130, 0, "1A", true, true},
        {"ID", "Idaho", 105, 30, "5B", false, true},        {"IL", "Illinois", 110, 20, "5A", false, false},
        {"IN", "Indiana", 110, 20, "5A", false, false},     {"IA", "Iowa", 113, 30, "5A", false, false},
        {"KS", "Kansas", 115, 15, "4A", false, false},      {"KY", "Kentucky", 110, 15, "4A", false, false},
        {"LA", "Louisiana", 120, 0, "2A", true, false},     {"ME", "Maine", 115, 70, "6A", true, true},
        {"MD", "Maryland", 115, 25, "4A", true, true},      {"MA", "Massachusetts", 125, 40, "5A", true, false},
        {"MI", "Michigan", 110, 40, "5A", false, false},    {"MN", "Minnesota", 112, 50, "6A", false, false},
        {"MS", "Mississippi", 115, 5, "3A", true, false},   {"MO", "Missouri", 112, 20, "4A", false, false},
        {"MT", "Montana", 107, 30, "6B", false, true},      {"NE", "Nebraska", 115, 25, "5A", false, false},
        {"NV", "Nevada", 100, 5, "3B", false, true},        {"NH", "New Hampshire", 115, 60, "6A", true, true},
        {"NJ", "New Jersey", 115, 25, "4A", true, false},   {"NM", "New Mexico", 105, 10, "4B", false, true},
        {"NY", "New York", 115, 40, "5A", true, true},      {"NC", "North Carolina", 115, 10, "4A", true, true},
        {"ND", "North Dakota", 115, 50, "6A", false, false}, {"OH", "Ohio", 110, 20, "5A", false, false},
        {"OK", "Oklahoma", 115, 10, "3A", false, false},    {"OR", "Oregon", 97, 10, "4C", false, true},
        {"PA", "Pennsylvania", 110, 30, "5A", false, true}, {"RI", "Rhode Island", 130, 30, "5A", true, false},
        {"SC", "South Carolina", 120, 5, "3A", true, false}, {"SD", "South Dakota", 115, 40, "6A", false, true},
        {"TN", "Tennessee", 110, 10, "4A", false, true},    {"TX", "Texas", 115, 5, "3A", true, false},
        {"UT", "Utah", 105, 25, "5B", false, true},         {"VT", "Vermont", 110, 60, "6A", false, true},
        {"VA", "Virginia", 110, 20, "4A", true, true},      {"WA", "Washington", 98, 15, "4C", false, true},
        {"WV", "West Virginia", 110, 25, "5A", false, true}, {"WI", "Wisconsin", 110, 40, "6A", false, false},
        {"WY", "Wyoming", 110, 30, "6B", false, true},
    };
    for (const StateDesignValues &s : states)
        if (abbr.compare(QLatin1String(s.abbr), Qt::CaseInsensitive) == 0)
            return &s;
    return nullptr;
}

std::vector<LoadSuggestion> suggestDesignLoads(const GeoMatch &where, const SeismicResult &seismic)
{
    std::vector<LoadSuggestion> out;
    if (seismic.ok) {
        out.push_back({QStringLiteral("seismicCategory"), QObject::tr("Seismic design category"), ircSeismicCategory(seismic.sds),
                       QObject::tr("USGS design maps (ASCE 7-16, site class D): SDS = %1, SD1 = %2; IRC Table R301.2.2.1.1")
                           .arg(seismic.sds, 0, 'f', 3)
                           .arg(seismic.sd1, 0, 'f', 3)});
    }
    const StateDesignValues *s = stateDesignValues(where.state);
    if (!s)
        return out;
    const QString state = QString::fromLatin1(s->name);
    QString wind = QObject::tr("Typical inland value for %1 (ASCE 7-16, risk category II)").arg(state);
    if (s->hurricaneCoast)
        wind += QObject::tr("; higher near the coast, so check the wind map for the lot");
    out.push_back({QStringLiteral("windSpeed"), QObject::tr("Wind speed"), QObject::tr("%1 mph").arg(s->wind), wind, true});
    QString snow = QObject::tr("Typical low-elevation value for %1").arg(state);
    if (s->mountainSnow)
        snow += QObject::tr("; mountain areas are case studies set by the building department");
    out.push_back({QStringLiteral("snowLoad"), QObject::tr("Ground snow load"), QObject::tr("%1 psf").arg(s->snow), snow, true});
    out.push_back({QStringLiteral("climateZone"), QObject::tr("Climate zone"), QString::fromLatin1(s->climate),
                   QObject::tr("IECC zone for most of %1; check the county list in IECC Table R301.1").arg(state), true});
    return out;
}

void applyLoadSuggestions(Project &p, const std::vector<LoadSuggestion> &chosen)
{
    for (const LoadSuggestion &c : chosen)
        for (const InfoField &f : projectInfoFields())
            if (c.key == QLatin1String(f.key))
                p.info.*f.member = c.value;
}

} // namespace hewn
