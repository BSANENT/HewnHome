#pragma once
// The truss order: what to send the truss maker for a quote. Every line of
// trusses on the roof, sorted into marks by type and shape: commons, gable
// ends (dropped for lookouts), hip girders and step-downs, corner and end
// jacks, monos and valley sets, with span, pitches, heel and overhangs.
#include "model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

struct TrussRow {
    enum class Type { Common, GableEnd, Girder, StepDown, Mono, CornerJack, EndJack, Valley, Attic };
    Type type = Type::Common;
    QString mark;          // "T1", "GE1", "G1", "H1", "M1", "CJ1", "EJ1", "V1", "A1"
    int quantity = 0;
    int plies = 1;
    double span = 0;       // outside of bearing to outside of bearing (valley sets: base length)
    double pitchLeft = 0;  // rise in 12; 0 where the truss has no slope on that side
    double pitchRight = 0;
    double heel = 0;       // top of plate to top of top chord, at the outside of the wall
    double overhangLeft = 0, overhangRight = 0;  // horizontal, beyond the outside of the wall
    double height = 0;     // overall, top of plate to the peak (or the flat top)
    double flatTop = 0;    // step-downs and girders: length of the flat top chord
    QString notes;
};
QString trussTypeName(TrussRow::Type type);

struct TrussOrder {
    bool valid = false;
    QString problem;            // why there is nothing to order, in plain words
    std::vector<TrussRow> rows;
    double spacing = 0;         // on centre
    double wallTop = 0;         // bearing height above the floor
    double hipSetback = 0;      // hip girder setback from the end wall
    QStringList header;         // job, address, roof: "Label: value"
    QStringList notes;          // loads and what the truss maker designs
    int total() const;
};

TrussOrder trussOrder(const Project &project);

// Spreadsheet the truss maker can read, and a printable page.
QString trussOrderCsv(const TrussOrder &order, units::System system);
QString trussOrderHtml(const TrussOrder &order, const QString &title, units::System system);

} // namespace hewn
