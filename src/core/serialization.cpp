#include "serialization.h"
#include "projectinfo.h"
#include "layout.h"
#include "planset.h"

#include "finishes.h"
#include "porch.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace hewn {

namespace {

const char *foundationKindKey(FoundationKind k)
{
    switch (k) {
    case FoundationKind::Crawlspace: return "crawlspace";
    case FoundationKind::StemWallSlab: return "stemwallslab";
    case FoundationKind::Basement: return "basement";
    case FoundationKind::Slab: break;
    }
    return "slab";
}

FoundationKind foundationKindFromKey(const QString &key)
{
    for (int i = 0; i <= int(kLastFoundationKind); ++i)
        if (key == QLatin1String(foundationKindKey(FoundationKind(i))))
            return FoundationKind(i);
    return FoundationKind::Slab;
}


QJsonArray pointToJson(Vec2 p) { return QJsonArray{p.x, p.y}; }
Vec2 pointFromJson(const QJsonValue &v)
{
    const QJsonArray a = v.toArray();
    return {a.at(0).toDouble(), a.at(1).toDouble()};
}
QString idStr(Id id) { return QString::number(id); }
Id idFrom(const QJsonValue &v) { return v.toString().toULongLong(); }

const char *const kRoofStyleKeys[] = {"hip", "gable", "shed", "flat", "gambrel", "mansard", "dutchhip"};
QString roofStyleKey(RoofStyle s) { return QString::fromLatin1(kRoofStyleKeys[int(s)]); }
RoofStyle roofStyleFromKey(const QString &key)
{
    for (int i = 0; i <= int(kLastRoofStyle); ++i)
        if (key == QLatin1String(kRoofStyleKeys[i]))
            return RoofStyle(i);
    return RoofStyle::Hip;
}

// Remodel phase: written only when it is not new, so plain projects are unchanged.
QJsonObject withPhase(QJsonObject o, Phase ph)
{
    if (ph == Phase::Existing)
        o.insert("phase", "existing");
    else if (ph == Phase::Demolish)
        o.insert("phase", "demolish");
    return o;
}

Phase phaseFrom(const QJsonValue &v)
{
    const QString s = v.toString();
    if (s == QLatin1String("existing"))
        return Phase::Existing;
    if (s == QLatin1String("demolish"))
        return Phase::Demolish;
    return Phase::New;
}

void setError(QString *error, const QString &msg)
{
    if (error)
        *error = msg;
}

} // namespace

QJsonObject toJson(const Project &p)
{
    QJsonArray layers;
    for (const Layer &l : p.layers())
        layers.append(QJsonObject{{"id", idStr(l.id)}, {"name", l.name}, {"visible", l.visible}, {"locked", l.locked}});

    QJsonArray walls;
    auto colorStr = [](unsigned c) { return QStringLiteral("#%1").arg(c, 6, 16, QLatin1Char('0')); };
    for (const Wall &w : p.allWalls()) {
        QJsonObject wo = withPhase(QJsonObject{{"id", idStr(w.id)},
                                 {"start", pointToJson(w.start)},
                                 {"end", pointToJson(w.end)},
                                 {"thickness", w.thickness},
                                 {"height", w.height},
                                 {"kind", w.kind == WallKind::Exterior ? "exterior" : "interior"},
                                 {"layer", idStr(w.layer)},
                                 {"level", idStr(w.level)}}, w.phase);
        if (w.roofRole == RoofRole::Gable)
            wo.insert("gableEnd", true);  // older files read this
        if (w.roofRole != RoofRole::Auto) {
            static const char *roles[] = {"auto", "gable", "hip", "high-shed", "low-shed"};
            wo.insert("roofRole", roles[int(w.roofRole)]);
        }
        if (w.roofPitch > 0)
            wo.insert("roofPitch", w.roofPitch);
        if (w.kneeWall)
            wo.insert("kneeWall", true);
        if (w.divider)
            wo.insert("divider", true);
        if (w.hideDimension)
            wo.insert("hideDim", true);
        if (w.hold != WallFace::Centre)
            wo.insert("hold", w.hold == WallFace::Left ? "left" : "right");
        if (w.curve) {
            wo.insert("curve", idStr(w.curve));
            wo.insert("curveCentre", pointToJson(w.curveCentre));
            wo.insert("curveRadius", w.curveRadius);
            if (w.curveSegments > 0)
                wo.insert("curveSegments", w.curveSegments);
        }
        if (!w.sides[0].isDefault() || !w.sides[1].isDefault()) {
            QJsonArray sides;
            for (const WallSide &sd : w.sides) {
                QJsonObject so;
                if (sd.color)
                    so.insert("color", colorStr(sd.color));
                if (sd.finish != WallFinish::Paint) {
                    so.insert("finish", wallFinishKey(sd.finish));
                    so.insert("finishHeight", sd.finishHeight);
                    if (sd.finishColor)
                        so.insert("finishColor", colorStr(sd.finishColor));
                }
                sides.append(so);
            }
            wo.insert("sides", sides);
        }
        walls.append(wo);
    }

    QJsonArray openings;
    for (const Opening &o : p.openings()) {
        QJsonObject op{{"id", idStr(o.id)},
                                    {"wall", idStr(o.wallId)},
                                    {"kind", o.kind == OpeningKind::Door ? "door" : "window"},
                                    {"offset", o.offset},
                                    {"width", o.width},
                                    {"height", o.height},
                                    {"sill", o.sill},
                                    {"layer", idStr(o.layer)},
                                    {"doorStyle", int(o.doorStyle)},
                                    {"windowStyle", int(o.windowStyle)},
                                    {"swingFlipped", o.swingFlipped},
                                    {"hingeAtEnd", o.hingeAtEnd}};
        if (!o.header.isEmpty())
            op.insert("header", o.header);
        if (o.grids)
            op.insert("grids", true);
        if (o.gridPattern != GridPattern::Colonial)
            op.insert("gridPattern", int(o.gridPattern));
        if (o.doorDesign != DoorDesign::Panel)
            op.insert("doorDesign", int(o.doorDesign));
        if (o.garageDesign != GarageDesign::RaisedPanel)
            op.insert("garageDesign", int(o.garageDesign));
        if (o.casing != CasingStyle::Standard)
            op.insert("casing", int(o.casing));
        if (o.shutters != ShutterStyle::None)
            op.insert("shutters", int(o.shutters));
        if (!o.supplier.isEmpty())
            op.insert("supplier", o.supplier);
        if (!o.model.isEmpty())
            op.insert("model", o.model);
        openings.append(withPhase(op, o.phase));
    }

    QJsonArray rooms;
    for (const Room &r : p.rooms()) {
        QJsonArray boundary;
        for (Vec2 pt : r.boundary)
            boundary.append(pointToJson(pt));
        QJsonObject room{{"id", idStr(r.id)}, {"name", r.name}, {"boundary", boundary}, {"layer", idStr(r.layer)},
                         {"level", idStr(r.level)}, {"floor", floorFinishKey(r.floor)},
                         {"wallColor", QStringLiteral("#%1").arg(r.wallColor, 6, 16, QLatin1Char('0'))}};
        if (r.floorColor)
            room.insert("floorColor", QStringLiteral("#%1").arg(r.floorColor, 6, 16, QLatin1Char('0')));
        if (r.ceiling != CeilingKind::Flat || r.ceilingHeight > 0 || r.beams != CeilingBeams::None) {
            QJsonObject c{{"kind", r.ceiling == CeilingKind::Vaulted ? "vaulted"
                                   : r.ceiling == CeilingKind::Tray ? "tray"
                                   : r.ceiling == CeilingKind::Coffered ? "coffered"
                                                                        : "flat"}};
            if (r.beams != CeilingBeams::None)
                c.insert("beams", r.beams == CeilingBeams::Across ? "across" : "along");
            if (r.beams != CeilingBeams::None || r.ceiling == CeilingKind::Coffered) {
                c.insert("beamSpacing", r.beamSpacing);
                c.insert("beamDepth", r.beamDepth);
                c.insert("beamWidth", r.beamWidth);
            }
            if (r.ceilingHeight > 0)
                c.insert("height", r.ceilingHeight);
            if (r.vaultPitch > 0)
                c.insert("vaultPitch", r.vaultPitch);
            if (r.vaultTop > 0)
                c.insert("vaultTop", r.vaultTop);
            if (r.vaultAlong.length() > 0)
                c.insert("vaultAlong", QJsonArray{r.vaultAlong.x, r.vaultAlong.y});
            c.insert("trayDepth", r.trayDepth);
            c.insert("trayInset", r.trayInset);
            room.insert("ceiling", c);
        }
        if (r.type != RoomType::Unset)
            room.insert("type", QString::fromLatin1(roomTypeKey(r.type)));
        if (!r.showLabel)
            room.insert("showLabel", false);
        if (r.floorKind != RoomFloor::Auto)
            room.insert("floorKind", r.floorKind == RoomFloor::House ? "house" : "slab");
        if (r.stepDown >= 0)
            room.insert("stepDown", r.stepDown);
        if (r.plateHeight > 0)
            room.insert("plateHeight", r.plateHeight);
        rooms.append(withPhase(room, r.phase));
    }

    QJsonArray stairs;
    for (const Stair &s : p.stairs())
        stairs.append(QJsonObject{{"id", idStr(s.id)},
                                  {"level", idStr(s.level)},
                                  {"start", pointToJson(s.start)},
                                  {"direction", pointToJson(s.direction)},
                                  {"width", s.width},
                                  {"shape", int(s.shape)},
                                  {"layer", idStr(s.layer)}});

    QJsonArray fixtures;
    for (const Fixture &f : p.fixtures()) {
        QJsonObject fo = withPhase(QJsonObject{{"id", idStr(f.id)},
                                    {"level", idStr(f.level)},
                                    {"kind", int(f.kind)},
                                    {"position", pointToJson(f.position)},
                                    {"facing", pointToJson(f.facing)},
                                    {"width", f.width},
                                    {"depth", f.depth},
                                    {"height", f.height},
                                    {"elevation", f.elevation},
                                    {"layer", idStr(f.layer)}}, f.phase);
        if (f.cabinetStyle != CabinetStyle::Shaker)
            fo.insert("cabinetStyle", int(f.cabinetStyle));
        if (f.mirrored)
            fo.insert("mirrored", true);
        if (f.endPanels != EndPanels::Auto)
            fo.insert("endPanels", int(f.endPanels));
        if (f.crown)
            fo.insert("crown", true);
        if (f.lightRail)
            fo.insert("lightRail", true);
        if (f.counter != CounterKind::Quartz)
            fo.insert("counter", int(f.counter));
        if (f.backsplash != Backsplash::Short)
            fo.insert("backsplash", int(f.backsplash));
        if (f.counterEdge != CounterEdge::Eased)
            fo.insert("counterEdge", int(f.counterEdge));
        if (f.seatingOverhang > 0)
            fo.insert("seatingOverhang", f.seatingOverhang);
        if (f.switchedBy)
            fo.insert("switchedBy", idStr(f.switchedBy));
        fixtures.append(fo);
    }

    QJsonArray decks;
    for (const Deck &d : p.decks()) {
        QJsonArray boundary;
        for (Vec2 pt : d.boundary)
            boundary.append(pointToJson(pt));
        QJsonObject deck{{"id", idStr(d.id)},
                         {"level", idStr(d.level)},
                         {"name", d.name},
                         {"boundary", boundary},
                         {"height", d.height},
                         {"railing", d.railing},
                         {"layer", idStr(d.layer)}};
        if (d.flatwork()) {
            static const char *keys[] = {"deck", "concretepatio", "paverpatio", "walkway", "driveway", "outbuilding"};
            deck.insert("kind", QString::fromLatin1(keys[int(d.kind)]));
            deck.insert("thickness", d.thickness);
        }
        if (d.covered) {
            deck.insert("covered", true);
            deck.insert("columns", columnStyleKey(d.columns));
            if (d.columnSize > 0)
                deck.insert("columnSize", d.columnSize);
            if (d.roofPitch > 0)
                deck.insert("roofPitch", d.roofPitch);
        }
        if (!d.flatwork()) {
            // The deck builder's choices, only where they differ from the defaults.
            const Deck plain;
            if (d.joists != plain.joists)
                deck.insert("joists", int(d.joists));
            if (d.joistSpacing != plain.joistSpacing)
                deck.insert("joistSpacing", d.joistSpacing);
            if (d.beam != plain.beam)
                deck.insert("beam", int(d.beam));
            if (d.post != plain.post)
                deck.insert("post", int(d.post));
            if (d.boards != plain.boards)
                deck.insert("boards", int(d.boards));
            if (d.rail != plain.rail)
                deck.insert("rail", int(d.rail));
            if (d.freestanding)
                deck.insert("freestanding", true);
            if (!d.stairs.empty()) {
                QJsonArray stairs;
                for (const DeckStair &st : d.stairs)
                    stairs.append(QJsonObject{{"edge", st.edge}, {"offset", st.offset}, {"width", st.width}});
                deck.insert("stairs", stairs);
            }
        }
        decks.append(deck);
    }

    QJsonArray annotations;
    for (const Annotation &a : p.annotations()) {
        QJsonObject ao{{"id", idStr(a.id)},
                       {"level", idStr(a.level)},
                       {"kind", a.kind == AnnotationKind::Dimension ? "dimension" : a.kind == AnnotationKind::Point ? "point" : a.kind == AnnotationKind::Revision ? "revision" : "note"},
                       {"start", pointToJson(a.start)},
                       {"end", pointToJson(a.end)},
                       {"offset", a.offset},
                       {"text", a.text},
                       {"layer", idStr(a.layer)}};
        if (a.host) {
            ao.insert("host", idStr(a.host));
            ao.insert("along", a.along);
            ao.insert("across", a.across);
        }
        if (a.kind == AnnotationKind::Point && a.height >= 0)
            ao.insert("height", a.height);
        if (a.startPoint)
            ao.insert("startPoint", idStr(a.startPoint));
        if (a.endPoint)
            ao.insert("endPoint", idStr(a.endPoint));
        if (a.leader)
            ao.insert("leader", true);
        if (a.autoExterior)
            ao.insert("autoExterior", true);
        if (!a.detail.isEmpty())
            ao.insert("detail", a.detail);
        annotations.append(ao);
    }

    QJsonArray levels;
    for (const Level &l : p.levels())
        levels.append([&] {
            QJsonObject o{{"id", idStr(l.id)}, {"name", l.name}, {"elevation", l.elevation}, {"height", l.height}};
            if (l.attic)
                o.insert("attic", true);
            if (l.placedExteriorDims)
                o.insert("placedExteriorDims", true);
            if (l.split)
                o.insert("split", true);
            return o;
        }());

    // nextId is recomputed on load from the max id, so it is not stored.
    return QJsonObject{
        {"format", "hewnhome"},
        {"version", kFormatVersion},
        {"units", p.unitSystem == units::System::Imperial ? "imperial" : "metric"},
        {"layers", layers},
        {"walls", walls},
        {"openings", openings},
        {"rooms", rooms},
        {"levels", levels},
        {"stairs", stairs},
        {"fixtures", fixtures},
        {"annotations", annotations},
        {"decks", decks},
        {"activeLevel", idStr(p.activeLevel())},
        {"exterior", [&] {
             QJsonObject e{{"siding", sidingKey(p.exterior.siding)},
                           {"sidingColor", QStringLiteral("#%1").arg(p.exterior.sidingColor, 6, 16, QLatin1Char('0'))},
                           {"roofing", roofingKey(p.exterior.roofing)},
                           {"roofColor", QStringLiteral("#%1").arg(p.exterior.roofColor, 6, 16, QLatin1Char('0'))},
                           {"trimColor", QStringLiteral("#%1").arg(p.exterior.trimColor, 6, 16, QLatin1Char('0'))}};
             if (!p.exterior.partColors.empty()) {
                 QJsonObject parts;
                 for (const auto &[key, rgb] : p.exterior.partColors)
                     parts.insert(key, QStringLiteral("#%1").arg(rgb, 6, 16, QLatin1Char('0')));
                 e.insert("partColors", parts);
             }
             if (!p.exterior.sidingProduct.isEmpty())
                 e.insert("sidingProduct", p.exterior.sidingProduct);
             if (!p.exterior.roofProduct.isEmpty())
                 e.insert("roofProduct", p.exterior.roofProduct);
             if (!p.exterior.options.empty()) {
                 QJsonArray opts;
                 auto hex = [](unsigned c) { return QStringLiteral("#%1").arg(c, 6, 16, QLatin1Char('0')); };
                 for (const FinishOption &o : p.exterior.options)
                     opts.append(QJsonObject{{"name", o.name}, {"siding", sidingKey(o.siding)}, {"sidingColor", hex(o.sidingColor)},
                                             {"roofing", roofingKey(o.roofing)}, {"roofColor", hex(o.roofColor)}, {"trimColor", hex(o.trimColor)}});
                 e.insert("options", opts);
             }
             return e;
         }()},
        {"costs", [&] {
             QJsonObject prices;
             for (const auto &[item, price] : p.costs.prices)
                 prices.insert(item, price);
             QJsonObject costs{{"region", p.costs.region},
                                {"regionFactor", p.costs.regionFactor},
                                {"includeLabor", p.costs.includeLabor},
                                {"overheadProfit", p.costs.overheadProfit},
                                {"contingency", p.costs.contingency},
                                {"salesTax", p.costs.salesTax},
                                {"prices", prices}};
             if (!p.costs.phases.empty()) {
                 QJsonObject phases;
                 for (const auto &[item, phase] : p.costs.phases)
                     phases.insert(item, phase);
                 costs.insert("phases", phases);
             }
             if (!p.costs.priceSource.isEmpty())
                 costs.insert("priceSource", p.costs.priceSource);
             return costs;
         }()},
        {"foundation", QJsonObject{{"kind", foundationKindKey(p.foundation.kind)},
                                   {"wallThickness", p.foundation.wallThickness},
                                   {"basementWallHeight", p.foundation.basementWallHeight},
                                   {"slabAboveGrade", p.foundation.slabAboveGrade},
                                   {"footingWidth", p.foundation.footingWidth},
                                   {"footingDepth", p.foundation.footingDepth},
                                   {"frostDepth", p.foundation.frostDepth},
                                   {"stemHeight", p.foundation.stemHeight},
                                   {"wallHeight", p.foundation.wallHeight},
                                   {"slabThickness", p.foundation.slabThickness},
                                   {"joist", int(p.foundation.joist)},
                                   {"joistSpacing", p.foundation.joistSpacing},
                                   {"subfloorThickness", p.foundation.subfloorThickness},
                                   {"joistRun", int(p.foundation.joistRun)},
                                   {"autoBeamSize", p.foundation.autoBeamSize},
                                   {"customSupports", p.foundation.customSupports},
                                   {"walkout", int(p.foundation.walkout)},
                                   {"walkoutSlabAboveGrade", p.foundation.walkoutSlabAboveGrade},
                                   {"beams", [&] {
                                        QJsonArray a;
                                        for (const FoundationBeam &b : p.foundation.beams)
                                            a.append(QJsonObject{{"a", pointToJson(b.a)}, {"b", pointToJson(b.b)}, {"size", b.size}, {"flush", b.flush}});
                                        return a;
                                    }()},
                                   {"posts", [&] {
                                        QJsonArray a;
                                        for (const FoundationPost &q : p.foundation.posts)
                                            a.append(QJsonObject{{"at", pointToJson(q.at)}, {"kind", int(q.kind)}, {"pad", q.padSize}, {"padDepth", q.padDepth}});
                                        return a;
                                    }()}}},
        {"site", QJsonObject{{"placed", p.site.placed},
                             {"lotWidth", p.site.lotWidth},
                             {"lotDepth", p.site.lotDepth},
                             {"lotCorner", pointToJson(p.site.lotCorner)},
                             {"frontSetback", p.site.frontSetback},
                             {"sideSetback", p.site.sideSetback},
                             {"rearSetback", p.site.rearSetback},
                             {"northAngle", p.site.northAngle},
                             {"driveway", p.site.driveway},
                             {"street", p.site.street},
                             {"courses", [&] {
                                  QJsonArray a;
                                  for (const LotCourse &c : p.site.courses)
                                      a.append(QJsonObject{{"bearing", c.bearing}, {"distance", c.distance}});
                                  return a;
                              }()},
                             {"easements", [&] {
                                  QJsonArray a;
                                  for (const Easement &e : p.site.easements)
                                      a.append(QJsonObject{{"line", e.line}, {"width", e.width}, {"label", e.label}});
                                  return a;
                              }()},
                             {"surveyPoints", [&] {
                                  QJsonArray a;
                                  for (const SurveyPoint &sp : p.site.surveyPoints)
                                      a.append(QJsonArray{sp.at.x, sp.at.y, sp.z, sp.code});
                                  return a;
                              }()},
                             {"surveySource", p.site.surveySource},
                             {"benchmark", p.site.benchmarkSet ? QJsonValue(QJsonArray{p.site.benchmarkAt.x, p.site.benchmarkAt.y, p.site.benchmarkElevation}) : QJsonValue()},
                             {"cornerElevations", [&] {
                                  QJsonArray a;
                                  for (double z : p.site.cornerElevations)
                                      a.append(z);
                                  return a;
                              }()},
                             {"contourInterval", p.site.contourInterval},
                             {"floorElevation", p.site.floorElevation},
                             {"services", QJsonObject{{"water", p.site.showWater}, {"sewer", p.site.showSewer},
                                                      {"gas", p.site.showGas}, {"electric", p.site.showElectric}}},
                             {"showDrainage", p.site.showDrainage},
                             {"maxDrivewaySlope", p.site.maxDrivewaySlope},
                             {"landscape", [&] {
                                  QJsonArray a;
                                  for (const LandscapeItem &it : p.site.landscape)
                                      a.append(QJsonObject{{"id", idStr(it.id)}, {"kind", int(it.kind)}, {"at", QJsonArray{it.at.x, it.at.y}},
                                                           {"spread", it.spread}, {"name", it.name}, {"auto", it.autoPlaced}});
                                  return a;
                              }()},
                             {"swales", [&] {
                                  QJsonArray a;
                                  for (const Polygon &sw : p.site.swales) {
                                      QJsonArray pts;
                                      for (Vec2 v : sw)
                                          pts.append(QJsonArray{v.x, v.y});
                                      a.append(pts);
                                  }
                                  return a;
                              }()}}},
        {"remodel", QJsonObject{{"keepFoundation", p.remodel.keepFoundation},
                                {"keepRoof", p.remodel.keepRoof},
                                {"keepSiding", p.remodel.keepSiding}}},
        {"traces", [&] {
             QJsonArray traces;
             for (const TraceImage &t : p.traces)
                 traces.append(QJsonObject{{"level", idStr(t.level)},
                                           {"image", QString::fromLatin1(t.image.toBase64())},
                                           {"origin", pointToJson(t.origin)},
                                           {"mmPerPixel", t.mmPerPixel},
                                           {"opacity", t.opacity},
                                           {"visible", t.visible}});
             return traces;
         }()},
        {"roof", QJsonObject{{"enabled", p.roof.enabled},
                             {"style", roofStyleKey(p.roof.style)},
                             {"pitch", p.roof.pitch},
                             {"overhang", p.roof.overhang},
                             {"framing", p.roof.framing == RoofFraming::Rafters ? "rafters" : "trusses"},
                             {"turnRidge", p.roof.turnRidge},
                             {"gutters", p.roof.gutters},
                             {"rainfall", p.roof.rainfall},
                             {"eaveReturn", p.roof.eaveReturn == EaveReturn::BirdBox ? "birdBox"
                                            : p.roof.eaveReturn == EaveReturn::Hip ? "hip" : "flush"},
                             {"bonus", QJsonObject{{"enabled", p.roof.bonus.enabled},
                                                   {"width", p.roof.bonus.width},
                                                   {"ceiling", p.roof.bonus.ceiling},
                                                   {"start", p.roof.bonus.start},
                                                   {"length", p.roof.bonus.length}}}}},
        {"dormers", [&] {
             QJsonArray out;
             static const char *kinds[] = {"gable", "hip", "shed"};
             for (const Dormer &d : p.dormers)
                 out.append(QJsonObject{{"kind", kinds[int(d.kind)]},
                                        {"at", pointToJson(d.at)},
                                        {"width", d.width},
                                        {"wallHeight", d.wallHeight},
                                        {"pitch", d.pitch},
                                        {"window", d.window},
                                        {"windowWidth", d.windowWidth},
                                        {"windowHeight", d.windowHeight}});
             return out;
         }()},
        {"floorBeams", [&] {
             QJsonArray out;
             for (const FloorBeam &b : p.floorBeams) {
                 QJsonArray posts;
                 for (double d : b.posts)
                     posts.append(d);
                 out.append(QJsonObject{{"level", idStr(b.level)}, {"a", pointToJson(b.a)}, {"b", pointToJson(b.b)},
                                        {"size", b.size}, {"flush", b.flush}, {"posts", posts}, {"postKind", int(b.postKind)}});
             }
             return out;
         }()},
        {"chimneys", [&] {
             QJsonArray out;
             for (const Chimney &c : p.chimneys)
                 out.append(QJsonObject{{"at", pointToJson(c.at)}, {"width", c.width}, {"depth", c.depth}});
             return out;
         }()},
        {"roofPlanes", [&] {
             QJsonArray planes;
             for (const CustomRoofPlane &c : p.roofPlanes) {
                 QJsonArray outline;
                 for (Vec2 v : c.outline)
                     outline.append(pointToJson(v));
                 planes.append(QJsonObject{{"id", idStr(c.id)},
                                           {"level", idStr(c.level)},
                                           {"outline", outline},
                                           {"baseEdge", c.baseEdge},
                                           {"pitch", c.pitch},
                                           {"baseHeight", c.baseHeight}});
             }
             return planes;
         }()},
        {"details", QJsonArray::fromStringList(p.details)},
        {"detailNote", p.detailNote},
        {"layout", p.layout.sheets.empty() && p.layout == LayoutSettings{} ? QJsonValue() : QJsonValue(layoutToJson(p.layout))},
        {"otherLayouts", [&] {
             QJsonArray sets;
             for (const LayoutSettings &l : p.otherLayouts)
                 sets.append(layoutToJson(l));
             return sets.isEmpty() ? QJsonValue() : QJsonValue(sets);
         }()},
        {"sectionCut", p.sectionCutSet ? QJsonValue(QJsonArray{pointToJson(p.sectionCutA), pointToJson(p.sectionCutB)}) : QJsonValue()},
        {"layerSets", [&] {
             QJsonArray sets;
             for (const auto &[name, hidden] : p.layerSets) {
                 QJsonArray ids;
                 for (Id id : hidden)
                     ids.append(idStr(id));
                 sets.append(QJsonObject{{"name", name}, {"hidden", ids}});
             }
             return sets;
         }()},
        {"viewLayerSets", [&] {
             QJsonObject views;
             for (const auto &[view, set] : p.viewLayerSets)
                 views.insert(view, set);
             return views;
         }()},
        {"planDims", QJsonObject{{"on", p.planDims.on}, {"openings", p.planDims.openings}, {"walls", p.planDims.walls},
                                 {"overall", p.planDims.overall},
                                 {"face", p.planDims.face == DimensionFace::Finish ? "finish" : "framing"}}},
        {"savedSpots", [&] {
             QJsonArray spots;
             for (const SavedSpot &spot : p.savedSpots) {
                 QJsonObject o{{"name", spot.name}};
                 if (spot.plan) {
                     o.insert("level", idStr(spot.level));
                     o.insert("show", spot.show);
                     o.insert("centre", pointToJson(spot.centre));
                     o.insert("zoom", spot.zoom);
                 }
                 if (spot.camera.size() == 6) {
                     QJsonArray cam;
                     for (double v : spot.camera)
                         cam.append(v);
                     o.insert("camera", cam);
                 }
                 spots.append(o);
             }
             return spots.isEmpty() ? QJsonValue() : QJsonValue(spots);
         }()},
        {"storyPole", [&] {
             const StoryPoleSettings &sp = p.storyPole;
             return QJsonObject{{"points", sp.points}, {"show", sp.show}, {"footing", sp.footing}, {"grade", sp.grade}, {"foundation", sp.foundation}, {"subfloor", sp.subfloor}, {"floors", sp.floors}, {"heads", sp.heads}, {"plates", sp.plates}, {"ceilings", sp.ceilings}, {"ridge", sp.ridge}};
         }()},
        {"info", projectInfoToJson(p.info)},
        {"contract", contractDataToJson(p.contract)},
        {"planSet", [&] {
             const PlanSetSettings &ps = p.planSet;
             QJsonObject o{{"paper", paperKey(ps.paper)}};
             const std::pair<const char *, const QString *> fields[] = {
                 {"company", &ps.company}, {"designer", &ps.designer}, {"contact", &ps.contact},
                 {"projectName", &ps.projectName}, {"client", &ps.client}, {"address", &ps.address},
                 {"revision", &ps.revision}, {"date", &ps.date}, {"generalNotes", &ps.generalNotes}, {"status", &ps.status}};
             if (!ps.keyPlan)
                 o.insert("keyPlan", false);
             if (!ps.stampBox)
                 o.insert("stampBox", false);
             if (ps.coverCamera.size() == 6) {
                 QJsonArray cam;
                 for (double v : ps.coverCamera)
                     cam.append(v);
                 o.insert("coverCamera", cam);
             }
             for (const auto &[key, value] : fields)
                 if (!value->isEmpty())
                     o.insert(QLatin1String(key), *value);
             if (!ps.sheets.empty()) {
                 QJsonArray sheets;
                 for (const PlanSheet &sh : ps.sheets) {
                     QJsonObject so{{"kind", sheetKindKey(sh.kind)}};
                     if (sh.level)
                         so.insert("level", idStr(sh.level));
                     if (!sh.include)
                         so.insert("include", false);
                     if (sh.scale >= 0)
                         so.insert("scale", sh.scale);
                     if (!sh.title.isEmpty())
                         so.insert("title", sh.title);
                     if (!sh.layerSet.isEmpty())
                         so.insert("layerSet", sh.layerSet);
                     sheets.append(so);
                 }
                 o.insert("sheets", sheets);
             }
             return o;
         }()},
    };
}

bool fromJson(const QJsonObject &json, Project &project, QString *error)
{
    if (json.value("format").toString() != QLatin1String("hewnhome")) {
        setError(error, QStringLiteral("This is not a HewnHome file."));
        return false;
    }
    const int version = json.value("version").toInt();
    if (version < 1 || version > kFormatVersion) {
        setError(error, QStringLiteral("This file was made by a newer version of HewnHome (file version %1).").arg(version));
        return false;
    }

    Id maxId = 0;
    auto track = [&maxId](Id id) {
        maxId = std::max(maxId, id);
        return id;
    };

    std::vector<Layer> layers;
    for (const QJsonValue &v : json.value("layers").toArray()) {
        const QJsonObject o = v.toObject();
        layers.push_back(Layer{track(idFrom(o["id"])), o["name"].toString(), o["visible"].toBool(true), o["locked"].toBool(false)});
    }

    std::vector<Wall> walls;
    for (const QJsonValue &v : json.value("walls").toArray()) {
        const QJsonObject o = v.toObject();
        Wall w;
        w.id = track(idFrom(o["id"]));
        w.start = pointFromJson(o["start"]);
        w.end = pointFromJson(o["end"]);
        w.thickness = o["thickness"].toDouble();
        w.height = o["height"].toDouble();
        w.kind = o["kind"].toString() == QLatin1String("interior") ? WallKind::Interior : WallKind::Exterior;
        w.layer = idFrom(o["layer"]);
        w.level = idFrom(o["level"]);
        w.hideDimension = o["hideDim"].toBool();
        if (o.contains("curve") && o["curveRadius"].toDouble() > 0) {
            w.curve = track(idFrom(o["curve"]));
            w.curveCentre = pointFromJson(o["curveCentre"]);
            w.curveRadius = o["curveRadius"].toDouble();
            w.curveSegments = std::max(0, o["curveSegments"].toInt());
        }
        w.phase = phaseFrom(o["phase"]);
        {
            const QString role = o["roofRole"].toString();
            w.roofRole = role == QLatin1String("gable")       ? RoofRole::Gable
                         : role == QLatin1String("hip")       ? RoofRole::Hip
                         : role == QLatin1String("high-shed") ? RoofRole::HighShed
                         : role == QLatin1String("low-shed")  ? RoofRole::LowShed
                         : o["gableEnd"].toBool()             ? RoofRole::Gable
                                                              : RoofRole::Auto;
        }
        w.roofPitch = std::max(0.0, o["roofPitch"].toDouble());
        w.kneeWall = o["kneeWall"].toBool();
        w.divider = o["divider"].toBool();
        w.hold = o["hold"].toString() == QLatin1String("left")    ? WallFace::Left
                 : o["hold"].toString() == QLatin1String("right") ? WallFace::Right
                                                                  : WallFace::Centre;
        const QJsonArray sides = o["sides"].toArray();
        auto readColor = [](const QJsonValue &v) -> unsigned {
            const QString c = v.toString();
            bool ok = false;
            const unsigned x = c.startsWith(QLatin1Char('#')) ? c.mid(1).toUInt(&ok, 16) : 0;
            return ok && x <= 0xffffff ? x : 0;
        };
        for (int k = 0; k < 2 && k < sides.size(); ++k) {
            const QJsonObject so = sides[k].toObject();
            WallSide &sd = w.sides[k];
            sd.color = readColor(so["color"]);
            sd.finish = wallFinishFromKey(so["finish"].toString());
            sd.finishHeight = std::clamp(so["finishHeight"].toDouble(), 0.0, units::feet(20));
            sd.finishColor = readColor(so["finishColor"]);
        }
        walls.push_back(w);
    }

    std::vector<Opening> openings;
    for (const QJsonValue &v : json.value("openings").toArray()) {
        const QJsonObject o = v.toObject();
        Opening op;
        op.id = track(idFrom(o["id"]));
        op.wallId = idFrom(o["wall"]);
        op.kind = o["kind"].toString() == QLatin1String("window") ? OpeningKind::Window : OpeningKind::Door;
        op.offset = o["offset"].toDouble();
        op.width = o["width"].toDouble();
        op.height = o["height"].toDouble();
        op.sill = o["sill"].toDouble();
        op.layer = idFrom(o["layer"]);
        op.phase = phaseFrom(o["phase"]);
        // Added after the first release of format 1; missing keys keep the defaults.
        op.doorStyle = DoorStyle(std::clamp(o["doorStyle"].toInt(0), 0, int(kLastDoorStyle)));
        op.windowStyle = WindowStyle(std::clamp(o["windowStyle"].toInt(int(WindowStyle::Sliding)), 0, int(kLastWindowStyle)));
        op.swingFlipped = o["swingFlipped"].toBool(false);
        op.hingeAtEnd = o["hingeAtEnd"].toBool(false);
        op.header = o["header"].toString();
        op.grids = o["grids"].toBool(false);
        op.gridPattern = GridPattern(std::clamp(o["gridPattern"].toInt(0), 0, int(kLastGridPattern)));
        op.doorDesign = DoorDesign(std::clamp(o["doorDesign"].toInt(0), 0, int(kLastDoorDesign)));
        op.garageDesign = GarageDesign(std::clamp(o["garageDesign"].toInt(0), 0, int(kLastGarageDesign)));
        op.casing = CasingStyle(std::clamp(o["casing"].toInt(0), 0, int(kLastCasingStyle)));
        op.shutters = ShutterStyle(std::clamp(o["shutters"].toInt(0), 0, int(kLastShutterStyle)));
        op.supplier = o["supplier"].toString();
        op.model = o["model"].toString();
        openings.push_back(op);
    }

    std::vector<Room> rooms;
    for (const QJsonValue &v : json.value("rooms").toArray()) {
        const QJsonObject o = v.toObject();
        Room r;
        r.id = track(idFrom(o["id"]));
        r.name = o["name"].toString();
        for (const QJsonValue &pt : o["boundary"].toArray())
            r.boundary.push_back(pointFromJson(pt));
        r.layer = idFrom(o["layer"]);
        r.level = idFrom(o["level"]);
        r.phase = phaseFrom(o["phase"]) == Phase::Existing ? Phase::Existing : Phase::New;
        if (o.contains("floor"))
            r.floor = floorFinishFromKey(o["floor"].toString());
        r.type = roomTypeFromKey(o["type"].toString());
        r.showLabel = o["showLabel"].toBool(true);
        const QString fk = o["floorKind"].toString();
        r.floorKind = fk == QLatin1String("house") ? RoomFloor::House : fk == QLatin1String("slab") ? RoomFloor::Slab : RoomFloor::Auto;
        r.stepDown = o.contains("stepDown") ? std::clamp(o["stepDown"].toDouble(), 0.0, units::feet(6)) : -1.0;
        r.plateHeight = std::clamp(o["plateHeight"].toDouble(0), 0.0, units::feet(40));
        if (const QString c = o["wallColor"].toString(); c.startsWith(QLatin1Char('#'))) {
            bool ok = false;
            const unsigned v = c.mid(1).toUInt(&ok, 16);
            if (ok && v <= 0xffffff)
                r.wallColor = v;
        }
        if (const QString c = o["floorColor"].toString(); c.startsWith(QLatin1Char('#'))) {
            bool ok = false;
            const unsigned v = c.mid(1).toUInt(&ok, 16);
            if (ok && v <= 0xffffff)
                r.floorColor = v;
        }
        if (const QJsonObject c = o["ceiling"].toObject(); !c.isEmpty()) {
            const QString k = c["kind"].toString();
            r.ceiling = k == QLatin1String("vaulted")    ? CeilingKind::Vaulted
                        : k == QLatin1String("tray")     ? CeilingKind::Tray
                        : k == QLatin1String("coffered") ? CeilingKind::Coffered
                                                         : CeilingKind::Flat;
            const QString beams = c["beams"].toString();
            r.beams = beams == QLatin1String("across") ? CeilingBeams::Across : beams == QLatin1String("along") ? CeilingBeams::Along : CeilingBeams::None;
            r.beamSpacing = std::clamp(c["beamSpacing"].toDouble(r.beamSpacing), units::inches(12), units::feet(12));
            r.beamDepth = std::clamp(c["beamDepth"].toDouble(r.beamDepth), units::inches(2), units::inches(24));
            r.beamWidth = std::clamp(c["beamWidth"].toDouble(r.beamWidth), units::inches(2), units::inches(16));
            r.ceilingHeight = std::clamp(c["height"].toDouble(), 0.0, units::feet(40));
            r.vaultPitch = std::clamp(c["vaultPitch"].toDouble(), 0.0, 24.0);
            r.vaultTop = std::clamp(c["vaultTop"].toDouble(), 0.0, units::feet(40));
            if (const QJsonArray a = c["vaultAlong"].toArray(); a.size() == 2)
                r.vaultAlong = Vec2{a[0].toDouble(), a[1].toDouble()}.normalized();
            r.trayDepth = std::clamp(c["trayDepth"].toDouble(r.trayDepth), units::inches(2), units::feet(4));
            r.trayInset = std::clamp(c["trayInset"].toDouble(r.trayInset), units::inches(4), units::feet(6));
        }
        rooms.push_back(r);
    }

    project.unitSystem = json.value("units").toString() == QLatin1String("metric") ? units::System::Metric
                                                                                   : units::System::Imperial;
    std::vector<Level> levels;
    for (const QJsonValue &v : json.value("levels").toArray()) {
        const QJsonObject o = v.toObject();
        levels.push_back(Level{track(idFrom(o["id"])), o["name"].toString(), o["elevation"].toDouble(), o["height"].toDouble(),
                               o["attic"].toBool(), o["placedExteriorDims"].toBool(), o["split"].toBool()});
    }

    std::vector<Stair> stairs;
    for (const QJsonValue &v : json.value("stairs").toArray()) {
        const QJsonObject o = v.toObject();
        Stair s;
        s.id = track(idFrom(o["id"]));
        s.level = idFrom(o["level"]);
        s.start = pointFromJson(o["start"]);
        s.direction = pointFromJson(o["direction"]);
        s.width = o["width"].toDouble();
        s.shape = StairShape(std::clamp(o["shape"].toInt(0), 0, int(kLastStairShape)));
        s.layer = idFrom(o["layer"]);
        stairs.push_back(s);
    }

    std::vector<Fixture> fixtures;
    for (const QJsonValue &v : json.value("fixtures").toArray()) {
        const QJsonObject o = v.toObject();
        Fixture f;
        f.id = track(idFrom(o["id"]));
        f.level = idFrom(o["level"]);
        f.kind = FixtureKind(std::clamp(o["kind"].toInt(0), 0, int(kLastFixtureKind)));
        f.position = pointFromJson(o["position"]);
        f.facing = pointFromJson(o["facing"]);
        f.width = o["width"].toDouble();
        f.depth = o["depth"].toDouble();
        f.height = o["height"].toDouble();
        f.elevation = o["elevation"].toDouble();
        f.layer = idFrom(o["layer"]);
        f.phase = phaseFrom(o["phase"]);
        f.cabinetStyle = CabinetStyle(std::clamp(o["cabinetStyle"].toInt(0), 0, int(kLastCabinetStyle)));
        f.mirrored = o["mirrored"].toBool(false);
        f.endPanels = EndPanels(std::clamp(o["endPanels"].toInt(0), 0, int(kLastEndPanels)));
        f.crown = o["crown"].toBool(false);
        f.lightRail = o["lightRail"].toBool(false);
        f.counter = CounterKind(std::clamp(o["counter"].toInt(0), 0, int(kLastCounterKind)));
        f.backsplash = Backsplash(std::clamp(o["backsplash"].toInt(1), 0, int(kLastBacksplash)));
        f.counterEdge = CounterEdge(std::clamp(o["counterEdge"].toInt(0), 0, int(kLastCounterEdge)));
        f.seatingOverhang = std::clamp(o["seatingOverhang"].toDouble(0), 0.0, units::inches(24));
        f.switchedBy = o.contains("switchedBy") ? idFrom(o["switchedBy"]) : 0;
        fixtures.push_back(f);
    }

    std::vector<Annotation> annotations;
    for (const QJsonValue &v : json.value("annotations").toArray()) {
        const QJsonObject o = v.toObject();
        Annotation a;
        a.id = track(idFrom(o["id"]));
        a.level = idFrom(o["level"]);
        const QString kind = o["kind"].toString();
        a.kind = kind == QLatin1String("dimension") ? AnnotationKind::Dimension
                 : kind == QLatin1String("point")   ? AnnotationKind::Point
                 : kind == QLatin1String("revision") ? AnnotationKind::Revision
                                                    : AnnotationKind::Note;
        a.host = idFrom(o["host"]);
        a.along = o["along"].toDouble();
        a.across = o["across"].toDouble();
        a.height = o.contains("height") ? std::clamp(o["height"].toDouble(), 0.0, units::feet(60)) : -1.0;
        a.startPoint = idFrom(o["startPoint"]);
        a.endPoint = idFrom(o["endPoint"]);
        a.leader = o["leader"].toBool();
        a.autoExterior = o["autoExterior"].toBool();
        a.detail = o["detail"].toString();
        a.start = pointFromJson(o["start"]);
        a.end = pointFromJson(o["end"]);
        a.offset = o["offset"].toDouble();
        a.text = o["text"].toString();
        a.layer = idFrom(o["layer"]);
        annotations.push_back(a);
    }

    std::vector<Deck> decks;
    for (const QJsonValue &v : json.value("decks").toArray()) {
        const QJsonObject o = v.toObject();
        Deck d;
        d.id = track(idFrom(o["id"]));
        d.level = idFrom(o["level"]);
        d.name = o["name"].toString();
        for (const QJsonValue &pt : o["boundary"].toArray())
            d.boundary.push_back(pointFromJson(pt));
        d.height = std::max(0.0, o["height"].toDouble(units::inches(24)));
        d.railing = o["railing"].toBool(true);
        d.layer = idFrom(o["layer"]);
        d.covered = o["covered"].toBool();
        d.columns = columnStyleFromKey(o["columns"].toString());
        d.columnSize = std::clamp(o["columnSize"].toDouble(), 0.0, units::inches(36));
        d.roofPitch = std::clamp(o["roofPitch"].toDouble(), 0.0, 12.0);
        {
            static const char *keys[] = {"deck", "concretepatio", "paverpatio", "walkway", "driveway", "outbuilding"};
            const QString k = o["kind"].toString();
            for (int i = 0; i <= int(kLastOutdoorKind); ++i)
                if (k == QLatin1String(keys[i]))
                    d.kind = OutdoorKind(i);
            d.thickness = d.kind == OutdoorKind::Outbuilding
                              ? std::clamp(o["thickness"].toDouble(units::feet(8)), units::feet(6), units::feet(20))
                              : std::clamp(o["thickness"].toDouble(units::inches(4)), units::inches(2), units::inches(12));
        }
        d.joists = DeckLumber(std::clamp(o["joists"].toInt(0), 0, int(kLastDeckLumber)));
        d.joistSpacing = std::clamp(o["joistSpacing"].toDouble(d.joistSpacing), units::inches(12), units::inches(24));
        d.beam = DeckBeam(std::clamp(o["beam"].toInt(0), 0, int(kLastDeckBeam)));
        d.post = DeckPost(std::clamp(o["post"].toInt(0), 0, 1));
        d.boards = DeckBoards(std::clamp(o["boards"].toInt(0), 0, 1));
        d.rail = DeckRail(std::clamp(o["rail"].toInt(0), 0, int(kLastDeckRail)));
        d.freestanding = o["freestanding"].toBool(false);
        for (const QJsonValue &sv : o["stairs"].toArray()) {
            const QJsonObject so = sv.toObject();
            DeckStair st;
            st.edge = std::max(0, so["edge"].toInt());
            st.offset = std::max(0.0, so["offset"].toDouble());
            st.width = std::clamp(so["width"].toDouble(st.width), units::inches(36), units::feet(16));
            if (st.edge < int(d.boundary.size()))
                d.stairs.push_back(st);
        }
        if (d.boundary.size() >= 3)
            decks.push_back(d);
    }

    project.foundation = FoundationSettings{};
    if (const QJsonObject f = json.value("foundation").toObject(); !f.isEmpty()) {
        FoundationSettings &fs = project.foundation;
        fs.kind = foundationKindFromKey(f.value("kind").toString());
        auto len = [&](const char *key, double fallback, double lo, double hi) {
            return std::clamp(f.value(QLatin1String(key)).toDouble(fallback), lo, hi);
        };
        fs.footingWidth = len("footingWidth", fs.footingWidth, units::inches(8), units::inches(48));
        fs.footingDepth = len("footingDepth", fs.footingDepth, units::inches(6), units::inches(24));
        fs.frostDepth = len("frostDepth", fs.frostDepth, units::inches(6), units::inches(100));
        fs.stemHeight = len("stemHeight", fs.stemHeight, units::inches(4), units::inches(72));
        fs.slabThickness = len("slabThickness", fs.slabThickness, units::inches(3), units::inches(8));
        fs.wallThickness = len("wallThickness", fs.wallThickness, units::inches(6), units::inches(16));
        fs.basementWallHeight = len("basementWallHeight", fs.basementWallHeight, units::inches(48), units::inches(144));
        fs.slabAboveGrade = len("slabAboveGrade", fs.slabAboveGrade, units::inches(0), units::inches(36));
        // Plans from before the wall height was its own setting: the wall ran from the
        // footing at frost depth up to its height above grade. Keep it where it was.
        const double aboveGrade = fs.kind == FoundationKind::StemWallSlab ? fs.slabAboveGrade : fs.stemHeight;
        fs.wallHeight = len("wallHeight", f.contains(QLatin1String("wallHeight")) ? fs.wallHeight : aboveGrade + fs.frostDepth - fs.footingDepth,
                            units::inches(12), units::inches(144));
        fs.joist = FloorJoist(std::clamp(f.value("joist").toInt(int(fs.joist)), 0, int(kLastFloorJoist)));
        fs.joistSpacing = len("joistSpacing", fs.joistSpacing, units::inches(12), units::inches(24));
        fs.subfloorThickness = len("subfloorThickness", fs.subfloorThickness, units::inches(0.625), units::inches(1.125));
        fs.joistRun = JoistRun(std::clamp(f.value("joistRun").toInt(0), 0, 2));
        fs.autoBeamSize = f.value("autoBeamSize").toString(fs.autoBeamSize);
        fs.customSupports = f.value("customSupports").toBool(false);
        fs.walkout = Walkout(std::clamp(f.value("walkout").toInt(0), 0, int(kLastWalkout)));
        fs.walkoutSlabAboveGrade = len("walkoutSlabAboveGrade", fs.walkoutSlabAboveGrade, units::inches(0), units::inches(24));
        for (const QJsonValue &v : f.value("beams").toArray()) {
            const QJsonObject o = v.toObject();
            FoundationBeam b;
            b.a = pointFromJson(o["a"]), b.b = pointFromJson(o["b"]);
            b.size = o["size"].toString(b.size);
            b.flush = o["flush"].toBool(false);
            fs.beams.push_back(b);
        }
        for (const QJsonValue &v : f.value("posts").toArray()) {
            const QJsonObject o = v.toObject();
            FoundationPost q;
            q.at = pointFromJson(o["at"]);
            q.kind = SupportKind(std::clamp(o["kind"].toInt(0), 0, int(kLastSupportKind)));
            q.padSize = std::clamp(o["pad"].toDouble(q.padSize), units::inches(12), units::inches(72));
            q.padDepth = std::clamp(o["padDepth"].toDouble(q.padDepth), units::inches(6), units::inches(36));
            fs.posts.push_back(q);
        }
    }

    project.site = SiteSettings{};
    if (const QJsonObject o = json.value("site").toObject(); !o.isEmpty()) {
        SiteSettings &st = project.site;
        auto len = [&](const char *key, double fallback, double lo, double hi) {
            return std::clamp(o.value(QLatin1String(key)).toDouble(fallback), lo, hi);
        };
        st.placed = o.value("placed").toBool(false);
        st.lotWidth = len("lotWidth", st.lotWidth, units::feet(10), units::feet(5000));
        st.lotDepth = len("lotDepth", st.lotDepth, units::feet(10), units::feet(5000));
        if (o.contains("lotCorner"))
            st.lotCorner = pointFromJson(o.value("lotCorner"));
        st.frontSetback = len("frontSetback", st.frontSetback, 0, units::feet(500));
        st.sideSetback = len("sideSetback", st.sideSetback, 0, units::feet(500));
        st.rearSetback = len("rearSetback", st.rearSetback, 0, units::feet(500));
        st.northAngle = std::fmod(o.value("northAngle").toDouble(0) + 3600.0, 360.0);
        st.driveway = o.value("driveway").toBool(true);
        st.street = o.value("street").toString();
        for (const QJsonValue &v : o.value("courses").toArray()) {
            const QJsonObject c = v.toObject();
            st.courses.push_back({std::fmod(c.value("bearing").toDouble() + 3600.0, 360.0),
                                  std::clamp(c.value("distance").toDouble(), 0.0, units::feet(50000))});
        }
        for (const QJsonValue &v : o.value("easements").toArray()) {
            const QJsonObject e = v.toObject();
            st.easements.push_back({e.value("line").toInt(), std::clamp(e.value("width").toDouble(), 0.0, units::feet(500)),
                                    e.value("label").toString()});
        }
        for (const QJsonValue &v : o.value("cornerElevations").toArray())
            st.cornerElevations.push_back(v.toDouble());
        for (const QJsonValue &v : o.value("surveyPoints").toArray()) {
            const QJsonArray a = v.toArray();
            if (a.size() >= 3)
                st.surveyPoints.push_back({{a[0].toDouble(), a[1].toDouble()}, a[2].toDouble(), a.size() > 3 ? a[3].toString() : QString()});
        }
        st.surveySource = o.value("surveySource").toString();
        if (const QJsonArray b = o.value("benchmark").toArray(); b.size() == 3) {
            st.benchmarkSet = true;
            st.benchmarkAt = {b[0].toDouble(), b[1].toDouble()};
            st.benchmarkElevation = b[2].toDouble();
        }
        st.contourInterval = len("contourInterval", st.contourInterval, 10.0, units::feet(100));
        st.floorElevation = o.value("floorElevation").toDouble(0);
        const QJsonObject services = o.value("services").toObject();
        st.showWater = services.value("water").toBool();
        st.showSewer = services.value("sewer").toBool();
        st.showGas = services.value("gas").toBool();
        st.showElectric = services.value("electric").toBool();
        st.showDrainage = o.value("showDrainage").toBool();
        st.maxDrivewaySlope = std::clamp(o.value("maxDrivewaySlope").toDouble(12.0), 1.0, 40.0);
        for (const QJsonValue &v : o.value("landscape").toArray()) {
            const QJsonObject li = v.toObject();
            LandscapeItem it;
            it.id = idFrom(li.value("id"));
            it.kind = LandscapeKind(std::clamp(li.value("kind").toInt(), 0, int(kLastLandscapeKind)));
            const QJsonArray at = li.value("at").toArray();
            if (at.size() == 2)
                it.at = {at[0].toDouble(), at[1].toDouble()};
            it.spread = std::clamp(li.value("spread").toDouble(), 0.0, units::feet(120));
            it.name = li.value("name").toString();
            it.autoPlaced = li.value("auto").toBool();
            st.landscape.push_back(it);
        }
        for (const QJsonValue &v : o.value("swales").toArray()) {
            Polygon sw;
            for (const QJsonValue &q : v.toArray())
                if (const QJsonArray a = q.toArray(); a.size() == 2)
                    sw.push_back({a[0].toDouble(), a[1].toDouble()});
            if (sw.size() >= 2)
                st.swales.push_back(sw);
        }
    }
    if (const QJsonObject o = json.value("remodel").toObject(); !o.isEmpty()) {
        project.remodel.keepFoundation = o.value("keepFoundation").toBool(true);
        project.remodel.keepRoof = o.value("keepRoof").toBool(true);
        project.remodel.keepSiding = o.value("keepSiding").toBool(true);
    }

    project.costs = CostSettings{};
    const QJsonObject costs = json.value("costs").toObject();
    if (!costs.isEmpty()) {
        CostSettings &c = project.costs;
        c.region = costs.value("region").toString(c.region);
        c.regionFactor = std::clamp(costs.value("regionFactor").toDouble(1.0), 0.3, 3.0);
        c.includeLabor = costs.value("includeLabor").toBool(true);
        c.overheadProfit = std::clamp(costs.value("overheadProfit").toDouble(c.overheadProfit), 0.0, 100.0);
        c.contingency = std::clamp(costs.value("contingency").toDouble(c.contingency), 0.0, 100.0);
        c.salesTax = std::clamp(costs.value("salesTax").toDouble(c.salesTax), 0.0, 30.0);
        const QJsonObject prices = costs.value("prices").toObject();
        for (auto it = prices.begin(); it != prices.end(); ++it)
            if (it.value().toDouble(-1) >= 0)
                c.prices[it.key()] = it.value().toDouble();
        const QJsonObject phases = costs.value("phases").toObject();
        for (auto it = phases.begin(); it != phases.end(); ++it)
            if (const int ph = it.value().toInt(-1); ph >= 0 && ph <= 3)
                c.phases[it.key()] = ph;
        c.priceSource = costs.value("priceSource").toString();
    }

    const QJsonObject ext = json.value("exterior").toObject();
    project.exterior = ExteriorFinish{};
    auto colour = [](const QJsonValue &v, unsigned fallback) {
        const QString s = v.toString();
        bool ok = false;
        const unsigned c = s.startsWith(QLatin1Char('#')) ? s.mid(1).toUInt(&ok, 16) : 0;
        return ok && c <= 0xffffff ? c : fallback;
    };
    if (!ext.isEmpty()) {
        project.exterior.siding = sidingFromKey(ext.value("siding").toString());
        project.exterior.sidingColor = colour(ext.value("sidingColor"), project.exterior.sidingColor);
        project.exterior.roofing = roofingFromKey(ext.value("roofing").toString());
        project.exterior.roofColor = colour(ext.value("roofColor"), project.exterior.roofColor);
        project.exterior.trimColor = colour(ext.value("trimColor"), project.exterior.trimColor);
        const QJsonObject parts = ext.value("partColors").toObject();
        for (auto it = parts.begin(); it != parts.end(); ++it)
            if (const unsigned c = colour(it.value(), 0x1000000); c <= 0xffffff)
                project.exterior.partColors[it.key()] = c;
        project.exterior.sidingProduct = ext.value("sidingProduct").toString();
        project.exterior.roofProduct = ext.value("roofProduct").toString();
        for (const QJsonValue &v : ext.value("options").toArray()) {
            const QJsonObject o = v.toObject();
            FinishOption f;
            f.name = o.value("name").toString();
            f.siding = sidingFromKey(o.value("siding").toString());
            f.sidingColor = colour(o.value("sidingColor"), f.sidingColor);
            f.roofing = roofingFromKey(o.value("roofing").toString());
            f.roofColor = colour(o.value("roofColor"), f.roofColor);
            f.trimColor = colour(o.value("trimColor"), f.trimColor);
            project.exterior.options.push_back(f);
        }
    }

    const QJsonObject roof = json.value("roof").toObject();
    project.roof = RoofSettings{};
    project.roof.enabled = roof.value("enabled").toBool(false);
    project.roof.style = roofStyleFromKey(roof.value("style").toString());
    project.roof.framing = roof.value("framing").toString() == QLatin1String("rafters") ? RoofFraming::Rafters : RoofFraming::Trusses;
    project.roof.pitch = std::clamp(roof.value("pitch").toDouble(6.0), 1.0, 24.0);
    project.roof.turnRidge = roof.value("turnRidge").toBool();
    project.roof.gutters = roof.value("gutters").toBool();
    project.roof.rainfall = std::clamp(roof.value("rainfall").toDouble(6.0), 1.0, 15.0);
    {
        const QString r = roof.value("eaveReturn").toString();
        project.roof.eaveReturn = r == QLatin1String("birdBox") ? EaveReturn::BirdBox
                                  : r == QLatin1String("hip") ? EaveReturn::Hip : EaveReturn::Flush;
    }
    project.roof.overhang = std::clamp(roof.value("overhang").toDouble(units::inches(12)), 0.0, units::feet(4));
    if (const QJsonObject b = roof.value("bonus").toObject(); !b.isEmpty()) {
        RoofSettings::BonusRoom &br = project.roof.bonus;
        br.enabled = b.value("enabled").toBool();
        br.width = std::clamp(b.value("width").toDouble(br.width), units::feet(4), units::feet(40));
        br.ceiling = std::clamp(b.value("ceiling").toDouble(br.ceiling), units::feet(5), units::feet(12));
        br.start = std::clamp(b.value("start").toDouble(), 0.0, units::feet(200));
        br.length = std::clamp(b.value("length").toDouble(), 0.0, units::feet(200));
    }

    project.setContents(std::move(layers), std::move(walls), std::move(openings), std::move(rooms), maxId + 1,
                        std::move(levels), idFrom(json.value("activeLevel")), std::move(stairs),
                        std::move(fixtures));
    // Notes from files saved before the Notes layer existed land on it.
    for (Annotation &a : annotations)
        if (!project.layer(a.layer))
            a.layer = a.kind == AnnotationKind::Note ? project.noteLayer() : project.dimensionLayer();
    project.setAnnotations(std::move(annotations));
    for (Deck &d : decks)
        if (!project.layer(d.layer))
            d.layer = project.deckLayer();
    project.setDecks(std::move(decks));
    // Fresh ids for the foundation's posts and girders: nothing refers to them across saves.
    for (FoundationBeam &b : project.foundation.beams)
        b.id = project.nextId();
    for (FoundationPost &q : project.foundation.posts)
        q.id = project.nextId();
    for (LandscapeItem &it : project.site.landscape)
        it.id = project.nextId();
    project.traces.clear();
    for (const QJsonValue &v : json.value("traces").toArray()) {
        const QJsonObject o = v.toObject();
        TraceImage t;
        t.level = idFrom(o["level"]);
        t.image = QByteArray::fromBase64(o["image"].toString().toLatin1());
        t.origin = pointFromJson(o["origin"]);
        t.mmPerPixel = std::clamp(o["mmPerPixel"].toDouble(10.0), 1e-3, 1e4);
        t.opacity = std::clamp(o["opacity"].toDouble(0.5), 0.05, 1.0);
        t.visible = o["visible"].toBool(true);
        if (!t.image.isEmpty() && project.level(t.level) && std::none_of(project.traces.begin(), project.traces.end(), [&](const TraceImage &x) { return x.level == t.level; }))
            project.traces.push_back(t);
    }
    project.dormers.clear();
    for (const QJsonValue &v : json.value("dormers").toArray()) {
        const QJsonObject o = v.toObject();
        Dormer d;
        d.id = project.nextId();
        const QString kind = o["kind"].toString();
        d.kind = kind == QLatin1String("hip") ? DormerKind::Hip : kind == QLatin1String("shed") ? DormerKind::Shed : DormerKind::Gable;
        d.at = pointFromJson(o["at"]);
        d.width = std::clamp(o["width"].toDouble(d.width), units::feet(2), units::feet(40));
        d.wallHeight = std::clamp(o["wallHeight"].toDouble(d.wallHeight), units::feet(1), units::feet(12));
        d.pitch = std::clamp(o["pitch"].toDouble(0), 0.0, 24.0);
        d.window = o["window"].toBool(true);
        d.windowWidth = std::max(0.0, o["windowWidth"].toDouble(d.windowWidth));
        d.windowHeight = std::max(0.0, o["windowHeight"].toDouble(d.windowHeight));
        project.dormers.push_back(d);
    }
    project.chimneys.clear();
    for (const QJsonValue &v : json.value("chimneys").toArray()) {
        const QJsonObject o = v.toObject();
        Chimney c;
        c.id = project.nextId();
        c.at = pointFromJson(o["at"]);
        c.width = std::clamp(o["width"].toDouble(c.width), units::inches(12), units::feet(12));
        c.depth = std::clamp(o["depth"].toDouble(c.depth), units::inches(12), units::feet(12));
        project.chimneys.push_back(c);
    }
    project.floorBeams.clear();
    for (const QJsonValue &v : json.value("floorBeams").toArray()) {
        const QJsonObject o = v.toObject();
        FloorBeam b;
        b.id = project.nextId();
        b.level = idFrom(o["level"]);
        b.a = pointFromJson(o["a"]), b.b = pointFromJson(o["b"]);
        b.size = o["size"].toString();
        b.flush = o["flush"].toBool(false);
        b.postKind = BeamPostKind(std::clamp(o["postKind"].toInt(0), 0, int(kLastBeamPostKind)));
        const double len = distance(b.a, b.b);
        for (const QJsonValue &d : o["posts"].toArray())
            if (const double at = d.toDouble(-1); at >= 0 && at <= len)
                b.posts.push_back(at);
        if (project.level(b.level) && len > 1)
            project.floorBeams.push_back(b);
    }
    project.roofPlanes.clear();
    for (const QJsonValue &v : json.value("roofPlanes").toArray()) {
        const QJsonObject o = v.toObject();
        CustomRoofPlane c;
        c.id = project.nextId();  // fresh ids: nothing refers to a roof plane by id across saves
        c.level = idFrom(o["level"]);
        for (const QJsonValue &pt : o["outline"].toArray())
            c.outline.push_back(pointFromJson(pt));
        c.baseEdge = o["baseEdge"].toInt(0);
        c.pitch = std::clamp(o["pitch"].toDouble(6.0), 0.0, 24.0);
        c.baseHeight = std::max(0.0, o["baseHeight"].toDouble(0.0));
        if (c.outline.size() >= 3 && project.level(c.level)) {
            c.baseEdge = std::clamp(c.baseEdge, 0, int(c.outline.size()) - 1);
            project.roofPlanes.push_back(c);
        }
    }
    project.details.clear();
    for (const QJsonValue &v : json.value("details").toArray())
        if (!v.toString().isEmpty() && !project.details.contains(v.toString()))
            project.details << v.toString();
    project.detailNote = json.value("detailNote").toString();
    {
        const QJsonArray cut = json.value("sectionCut").toArray();
        project.sectionCutSet = cut.size() == 2;
        if (project.sectionCutSet) {
            project.sectionCutA = pointFromJson(cut[0]);
            project.sectionCutB = pointFromJson(cut[1]);
        }
    }
    project.layout = json.value("layout").isObject() ? layoutFromJson(json.value("layout").toObject()) : LayoutSettings{};
    project.otherLayouts.clear();
    for (const QJsonValue &v : json.value("otherLayouts").toArray())
        project.otherLayouts.push_back(layoutFromJson(v.toObject()));
    project.layerSets.clear();
    for (const QJsonValue &v : json.value("layerSets").toArray()) {
        const QJsonObject o = v.toObject();
        std::vector<Id> hidden;
        for (const QJsonValue &h : o["hidden"].toArray())
            hidden.push_back(idFrom(h));
        if (!o["name"].toString().trimmed().isEmpty())
            project.layerSets[o["name"].toString()] = hidden;
    }
    project.viewLayerSets.clear();
    {
        const QJsonObject views = json.value("viewLayerSets").toObject();
        for (auto it = views.begin(); it != views.end(); ++it)
            project.viewLayerSets[it.key()] = it.value().toString();
    }
    project.planDims = PlanDimensionSettings{};
    if (const QJsonObject o = json.value("planDims").toObject(); !o.isEmpty()) {
        project.planDims.on = o["on"].toBool(true);
        project.planDims.openings = o["openings"].toBool(true);
        project.planDims.walls = o["walls"].toBool(true);
        project.planDims.overall = o["overall"].toBool(true);
        project.planDims.face = o["face"].toString() == QLatin1String("finish") ? DimensionFace::Finish : DimensionFace::Framing;
    }
    project.savedSpots.clear();
    for (const QJsonValue &v : json.value("savedSpots").toArray()) {
        const QJsonObject o = v.toObject();
        SavedSpot spot;
        spot.name = o.value("name").toString();
        if (o.contains("zoom")) {
            spot.plan = true;
            spot.level = idFrom(o.value("level"));
            spot.show = o.value("show").toString();
            spot.centre = pointFromJson(o.value("centre"));
            spot.zoom = o.value("zoom").toDouble();
        }
        if (const QJsonArray cam = o.value("camera").toArray(); cam.size() == 6)
            for (const QJsonValue &c : cam)
                spot.camera.push_back(c.toDouble());
        if (!spot.name.isEmpty() && (spot.plan || !spot.camera.empty()))
            project.savedSpots.push_back(spot);
    }
    project.storyPole = StoryPoleSettings{};
    if (const QJsonObject o = json.value("storyPole").toObject(); !o.isEmpty()) {
        StoryPoleSettings &sp = project.storyPole;
        sp.show = o["show"].toBool(sp.show);
        sp.footing = o["footing"].toBool(sp.footing);
        sp.grade = o["grade"].toBool(sp.grade);
        sp.foundation = o["foundation"].toBool(sp.foundation);
        sp.subfloor = o["subfloor"].toBool(sp.subfloor);
        sp.floors = o["floors"].toBool(sp.floors);
        sp.heads = o["heads"].toBool(sp.heads);
        sp.plates = o["plates"].toBool(sp.plates);
        sp.ceilings = o["ceilings"].toBool(sp.ceilings);
        sp.ridge = o["ridge"].toBool(sp.ridge);
        sp.points = o["points"].toBool(sp.points);
    }
    project.info = projectInfoFromJson(json.value("info").toObject());
    project.contract = contractDataFromJson(json.value("contract").toObject());
    project.planSet = PlanSetSettings{};
    if (const QJsonObject o = json.value("planSet").toObject(); !o.isEmpty()) {
        PlanSetSettings &ps = project.planSet;
        ps.paper = paperFromKey(o.value("paper").toString());
        const std::pair<const char *, QString *> fields[] = {
            {"company", &ps.company}, {"designer", &ps.designer}, {"contact", &ps.contact},
            {"projectName", &ps.projectName}, {"client", &ps.client}, {"address", &ps.address},
            {"revision", &ps.revision}, {"date", &ps.date}, {"generalNotes", &ps.generalNotes}, {"status", &ps.status}};
        for (const auto &[key, value] : fields)
            *value = o.value(QLatin1String(key)).toString();
        ps.keyPlan = o.value("keyPlan").toBool(true);
        ps.stampBox = o.value("stampBox").toBool(true);
        if (const QJsonArray cam = o.value("coverCamera").toArray(); cam.size() == 6)
            for (const QJsonValue &v : cam)
                ps.coverCamera.push_back(v.toDouble());
        for (const QJsonValue &v : o.value("sheets").toArray()) {
            const QJsonObject so = v.toObject();
            PlanSheet sh;
            sh.kind = sheetKindFromKey(so.value("kind").toString());
            sh.level = so.contains("level") ? idFrom(so["level"]) : 0;
            sh.include = so.value("include").toBool(true);
            sh.scale = so.value("scale").toInt(-1);
            sh.title = so.value("title").toString();
            sh.layerSet = so.value("layerSet").toString();
            ps.sheets.push_back(sh);
        }
    }
    return true;
}

bool saveProject(const Project &project, const QString &path, QString *error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, QStringLiteral("Could not write to %1: %2").arg(path, file.errorString()));
        return false;
    }
    file.write(QJsonDocument(toJson(project)).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        setError(error, QStringLiteral("Could not save %1: %2").arg(path, file.errorString()));
        return false;
    }
    return true;
}

bool loadProject(const QString &path, Project &project, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(error, QStringLiteral("Could not open %1: %2").arg(path, file.errorString()));
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (doc.isNull()) {
        setError(error, QStringLiteral("The file is damaged: %1").arg(parseError.errorString()));
        return false;
    }
    return fromJson(doc.object(), project, error);
}

} // namespace hewn
