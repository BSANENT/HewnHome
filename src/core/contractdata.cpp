#include "contractdata.h"

#include <QJsonArray>
#include <algorithm>

namespace hewn {

std::vector<PaymentDraw> defaultDraws()
{
    return {{QStringLiteral("Deposit on signing"), 10},
            {QStringLiteral("Foundation complete"), 15},
            {QStringLiteral("Framed and dried in"), 25},
            {QStringLiteral("Rough plumbing, electrical and HVAC passed"), 20},
            {QStringLiteral("Drywall hung and finished"), 15},
            {QStringLiteral("Final inspection and walkthrough"), 15}};
}

QString jobEntryKindName(JobEntryKind k)
{
    switch (k) {
    case JobEntryKind::Photo: return QStringLiteral("Photo");
    case JobEntryKind::Permit: return QStringLiteral("Permit");
    case JobEntryKind::Inspection: return QStringLiteral("Inspection");
    case JobEntryKind::Note: return QStringLiteral("Note");
    case JobEntryKind::Document: return QStringLiteral("Document");
    }
    return {};
}

namespace {

double num(const QJsonObject &o, const char *key, double fallback, double lo, double hi)
{
    return std::clamp(o.value(QLatin1String(key)).toDouble(fallback), lo, hi);
}

} // namespace

QJsonObject contractDataToJson(const ContractData &d)
{
    QJsonObject out;
    const ContractData blank;
    if (d.energy != blank.energy) {
        const EnergySettings &e = d.energy;
        QJsonObject o{{"climateZone", e.climateZone}, {"marine", e.marine}, {"wallCavityR", e.wallCavityR},
                      {"wallContinuousR", e.wallContinuousR}, {"ceilingR", e.ceilingR}, {"floorR", e.floorR},
                      {"basementWallR", e.basementWallR}, {"crawlWallR", e.crawlWallR}, {"slabEdgeR", e.slabEdgeR},
                      {"slabEdgeDepth", e.slabEdgeDepth}, {"windowU", e.windowU}, {"windowSHGC", e.windowSHGC},
                      {"doorU", e.doorU}, {"ach50", e.ach50}};
        if (e.heatingDesignF != EnergySettings::kNoDesignTemp)
            o.insert(QStringLiteral("heatingDesignF"), e.heatingDesignF);
        if (e.coolingDesignF != EnergySettings::kNoDesignTemp)
            o.insert(QStringLiteral("coolingDesignF"), e.coolingDesignF);
        QJsonObject u;
        for (const auto &[id, value] : e.openingU)
            u.insert(QString::number(id), value);
        if (!u.isEmpty())
            o.insert(QStringLiteral("openingU"), u);
        out.insert(QStringLiteral("energy"), o);
    }
    if (d.bid != blank.bid) {
        const BidSettings &b = d.bid;
        QJsonArray draws;
        for (const PaymentDraw &dr : b.draws)
            draws.append(QJsonObject{{"name", dr.name}, {"percent", dr.percent}});
        out.insert(QStringLiteral("bid"), QJsonObject{{"laborRate", b.laborRate}, {"validDays", b.validDays}, {"scope", b.scope},
                                                       {"exclusions", b.exclusions}, {"terms", b.terms}, {"draws", draws}});
    }
    if (!d.baseline.empty() || !d.baseline.changeOrders.empty()) {
        const ContractBaseline &c = d.baseline;
        QJsonArray orders;
        for (const ChangeOrderRecord &r : c.changeOrders)
            orders.append(QJsonObject{{"number", r.number}, {"date", r.date}, {"description", r.description}, {"amount", r.amount}});
        out.insert(QStringLiteral("baseline"),
                   QJsonObject{{"plan", QString::fromUtf8(c.json)}, {"date", c.date}, {"label", c.label}, {"amount", c.amount},
                               {"changeOrders", orders}});
    }
    if (!d.job.empty()) {
        QJsonArray job;
        for (const JobEntry &j : d.job) {
            QJsonObject o{{"id", j.id}, {"kind", int(j.kind)}, {"title", j.title}, {"date", j.date}};
            auto put = [&](const char *key, const QString &v) {
                if (!v.isEmpty())
                    o.insert(QLatin1String(key), v);
            };
            put("notes", j.notes);
            put("file", j.file);
            put("number", j.number);
            put("issuer", j.issuer);
            put("expires", j.expires);
            put("inspector", j.inspector);
            put("result", j.result);
            job.append(o);
        }
        out.insert(QStringLiteral("job"), job);
    }
    return out;
}

ContractData contractDataFromJson(const QJsonObject &in)
{
    ContractData d;
    if (const QJsonObject o = in.value(QStringLiteral("energy")).toObject(); !o.isEmpty()) {
        EnergySettings &e = d.energy;
        e.climateZone = int(num(o, "climateZone", 0, 0, 8));
        e.marine = o.value(QStringLiteral("marine")).toBool(false);
        e.wallCavityR = num(o, "wallCavityR", e.wallCavityR, 0, 60);
        e.wallContinuousR = num(o, "wallContinuousR", e.wallContinuousR, 0, 60);
        e.ceilingR = num(o, "ceilingR", e.ceilingR, 0, 100);
        e.floorR = num(o, "floorR", e.floorR, 0, 80);
        e.basementWallR = num(o, "basementWallR", e.basementWallR, 0, 60);
        e.crawlWallR = num(o, "crawlWallR", e.crawlWallR, 0, 60);
        e.slabEdgeR = num(o, "slabEdgeR", e.slabEdgeR, 0, 60);
        e.slabEdgeDepth = num(o, "slabEdgeDepth", e.slabEdgeDepth, 0, units::feet(8));
        e.windowU = num(o, "windowU", e.windowU, 0.05, 1.5);
        e.windowSHGC = num(o, "windowSHGC", e.windowSHGC, 0.05, 1.0);
        e.doorU = num(o, "doorU", e.doorU, 0.05, 1.5);
        e.ach50 = num(o, "ach50", e.ach50, 0.1, 30);
        if (o.contains(QStringLiteral("heatingDesignF")))
            e.heatingDesignF = num(o, "heatingDesignF", 0, -60, 70);
        if (o.contains(QStringLiteral("coolingDesignF")))
            e.coolingDesignF = num(o, "coolingDesignF", 90, 60, 125);
        const QJsonObject u = o.value(QStringLiteral("openingU")).toObject();
        for (auto it = u.begin(); it != u.end(); ++it)
            if (const std::uint64_t id = it.key().toULongLong())
                e.openingU[id] = std::clamp(it.value().toDouble(0.3), 0.05, 1.5);
    }
    if (const QJsonObject o = in.value(QStringLiteral("bid")).toObject(); !o.isEmpty()) {
        BidSettings &b = d.bid;
        b.laborRate = num(o, "laborRate", b.laborRate, 0, 1000);
        b.validDays = int(num(o, "validDays", b.validDays, 1, 365));
        b.scope = o.value(QStringLiteral("scope")).toString();
        b.exclusions = o.value(QStringLiteral("exclusions")).toString();
        b.terms = o.value(QStringLiteral("terms")).toString();
        for (const QJsonValue v : o.value(QStringLiteral("draws")).toArray())
            b.draws.push_back({v.toObject().value(QStringLiteral("name")).toString(),
                               std::clamp(v.toObject().value(QStringLiteral("percent")).toDouble(), 0.0, 100.0)});
    }
    if (const QJsonObject o = in.value(QStringLiteral("baseline")).toObject(); !o.isEmpty()) {
        ContractBaseline &c = d.baseline;
        c.json = o.value(QStringLiteral("plan")).toString().toUtf8();
        c.date = o.value(QStringLiteral("date")).toString();
        c.label = o.value(QStringLiteral("label")).toString();
        c.amount = o.value(QStringLiteral("amount")).toDouble();
        for (const QJsonValue v : o.value(QStringLiteral("changeOrders")).toArray()) {
            const QJsonObject r = v.toObject();
            c.changeOrders.push_back({r.value(QStringLiteral("number")).toInt(), r.value(QStringLiteral("date")).toString(),
                                      r.value(QStringLiteral("description")).toString(), r.value(QStringLiteral("amount")).toDouble()});
        }
    }
    for (const QJsonValue v : in.value(QStringLiteral("job")).toArray()) {
        const QJsonObject o = v.toObject();
        JobEntry j;
        j.id = o.value(QStringLiteral("id")).toString();
        j.kind = JobEntryKind(std::clamp(o.value(QStringLiteral("kind")).toInt(), 0, int(kLastJobEntryKind)));
        j.title = o.value(QStringLiteral("title")).toString();
        j.date = o.value(QStringLiteral("date")).toString();
        j.notes = o.value(QStringLiteral("notes")).toString();
        j.file = o.value(QStringLiteral("file")).toString();
        j.number = o.value(QStringLiteral("number")).toString();
        j.issuer = o.value(QStringLiteral("issuer")).toString();
        j.expires = o.value(QStringLiteral("expires")).toString();
        j.inspector = o.value(QStringLiteral("inspector")).toString();
        j.result = o.value(QStringLiteral("result")).toString();
        d.job.push_back(j);
    }
    return d;
}

} // namespace hewn
