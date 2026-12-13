// Prints the truss order for the roof test cases: trussdump [filter]
#include "roofcases.h"
#include "trussorder.h"

#include <cstdio>

using namespace hewn;

int main(int argc, char **argv)
{
    const QString filter = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();
    for (RoofCase c : roofCases()) {
        if (!c.name.contains(filter))
            continue;
        c.project.roof.framing = RoofFraming::Trusses;
        const TrussOrder o = trussOrder(c.project);
        printf("=== %s (%d trusses) %s\n", qPrintable(c.name), o.total(), qPrintable(o.problem));
        for (const TrussRow &r : o.rows)
            printf("%-5s %-14s x%-3d ply%d span %-12s pitch %4.1f/%4.1f heel %-8s oh %-6s/%-6s h %-10s flat %-8s %s\n", qPrintable(r.mark),
                   qPrintable(trussTypeName(r.type)), r.quantity, r.plies, qPrintable(units::formatLength(r.span, units::System::Imperial, 16)),
                   r.pitchLeft, r.pitchRight, qPrintable(units::formatLength(r.heel, units::System::Imperial, 16)),
                   qPrintable(units::formatLength(r.overhangLeft)), qPrintable(units::formatLength(r.overhangRight)),
                   qPrintable(units::formatLength(r.height)), qPrintable(units::formatLength(r.flatTop)), qPrintable(r.notes));
    }
    return 0;
}
