#include "projectinfo.h"

#include "finishes.h"
#include "foundation.h"

#include <QJsonArray>
#include <QObject>

namespace hewn {

const std::vector<InfoField> &projectInfoFields()
{
    static const std::vector<InfoField> fields = {
        {"owner", "Owner", "Job", &ProjectInfo::owner},
        {"projectName", "Project", "Job", &ProjectInfo::projectName},
        {"address", "Site address", "Job", &ProjectInfo::address},
        {"cityStateZip", "City, state, ZIP", "Job", &ProjectInfo::cityStateZip},
        {"parcel", "Parcel / APN", "Job", &ProjectInfo::parcel},
        {"legalDescription", "Legal description", "Job", &ProjectInfo::legalDescription},
        {"jurisdiction", "Jurisdiction", "Code and loads", &ProjectInfo::jurisdiction},
        {"codeEdition", "Code", "Code and loads", &ProjectInfo::codeEdition},
        {"occupancy", "Occupancy", "Code and loads", &ProjectInfo::occupancy},
        {"constructionType", "Construction type", "Code and loads", &ProjectInfo::constructionType},
        {"climateZone", "Climate zone", "Code and loads", &ProjectInfo::climateZone},
        {"snowLoad", "Ground snow load", "Code and loads", &ProjectInfo::snowLoad},
        {"windSpeed", "Wind speed", "Code and loads", &ProjectInfo::windSpeed},
        {"seismicCategory", "Seismic design category", "Code and loads", &ProjectInfo::seismicCategory},
        {"frostDepth", "Frost depth", "Code and loads", &ProjectInfo::frostDepth},
        {"lumber", "Framing lumber", "Code and loads", &ProjectInfo::lumber},
        {"fireDistrict", "Fire district", "Permits and utilities", &ProjectInfo::fireDistrict},
        {"waterSewer", "Water / sewer", "Permits and utilities", &ProjectInfo::waterSewer},
        {"stormWaterPermit", "Storm water permit", "Permits and utilities", &ProjectInfo::stormWaterPermit},
        {"buildingPermit", "Building permit", "Permits and utilities", &ProjectInfo::buildingPermit},
        {"siteDisturbance", "Site disturbance", "Permits and utilities", &ProjectInfo::siteDisturbance},
        {"designer", "Designer", "Team", &ProjectInfo::designer},
        {"designConsultant", "Design consultant", "Team", &ProjectInfo::designConsultant},
        {"builder", "Builder", "Team", &ProjectInfo::builder},
        {"engineering", "Engineering", "Team", &ProjectInfo::engineering},
        {"windowSupplier", "Window supplier", "Suppliers", &ProjectInfo::windowSupplier},
        {"doorSupplier", "Door supplier", "Suppliers", &ProjectInfo::doorSupplier},
    };
    return fields;
}

QString projectInfoValue(const Project &p, const InfoField &field)
{
    const QString own = (p.info.*field.member).trimmed();
    if (!own.isEmpty())
        return own;
    const QString key = QString::fromLatin1(field.key);
    if (key == QLatin1String("projectName"))
        return p.planSet.projectName;
    if (key == QLatin1String("owner"))
        return p.planSet.client;
    if (key == QLatin1String("address"))
        return p.planSet.address;
    if (key == QLatin1String("designer"))
        return p.planSet.company.isEmpty() ? p.planSet.designer : p.planSet.company;
    if (key == QLatin1String("lumber"))
        return QStringLiteral("Douglas fir-larch #2");
    if (key == QLatin1String("frostDepth"))
        return units::formatLength(p.foundation.frostDepth, p.unitSystem);
    return {};
}

AreaSummary areaSummary(const Project &p)
{
    AreaSummary s;
    for (const Level &l : p.levels()) {
        double living = 0;
        for (const Room &r : p.rooms()) {
            if (r.level != l.id)
                continue;
            const RoomType t = roomTypeOf(r);
            if (t == RoomType::Garage)
                s.garage += r.area();
            else if (t == RoomType::Porch)
                s.porches += r.area();
            else
                living += r.area();
        }
        if (living > 0)
            s.floors.push_back({l.name, living});
        s.living += living;
    }
    for (const Deck &d : p.decks())
        s.decks += d.area();
    return s;
}

QJsonObject projectInfoToJson(const ProjectInfo &info)
{
    QJsonObject o;
    const ProjectInfo blank;
    for (const InfoField &f : projectInfoFields())
        if (info.*f.member != blank.*f.member)
            o.insert(QLatin1String(f.key), info.*f.member);
    if (!info.disclaimer.isEmpty())
        o.insert("disclaimer", info.disclaimer);
    QJsonArray revs;
    for (const Revision &r : info.revisions)
        revs.append(QJsonObject{{"number", r.number}, {"date", r.date}, {"description", r.description}});
    if (!revs.isEmpty())
        o.insert("revisions", revs);
    return o;
}

ProjectInfo projectInfoFromJson(const QJsonObject &o)
{
    ProjectInfo info;
    for (const InfoField &f : projectInfoFields())
        if (o.contains(QLatin1String(f.key)))
            info.*f.member = o[QLatin1String(f.key)].toString();
    info.disclaimer = o["disclaimer"].toString();
    for (const QJsonValue &v : o["revisions"].toArray()) {
        const QJsonObject r = v.toObject();
        info.revisions.push_back({r["number"].toString(), r["date"].toString(), r["description"].toString()});
    }
    return info;
}

} // namespace hewn
