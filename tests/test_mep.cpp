// Heating and cooling loads, and the plumbing riser and DWV diagrams.
#include "contractdata.h"
#include "manualj.h"
#include "mep.h"
#include "model.h"
#include "templates.h"
#include "units.h"

#include <QTest>

using namespace hewn;

class TestMep : public QObject {
    Q_OBJECT
private slots:
    void loadsFollowTheClimate()
    {
        Project p = buildTemplate(StarterTemplate::Ranch);
        p.info.climateZone = QStringLiteral("5A");
        const LoadReport cold = manualJ(p);
        p.info.climateZone = QStringLiteral("2A");
        const LoadReport hot = manualJ(p);
        QVERIFY(!cold.empty());
        QVERIFY(cold.heating > hot.heating * 1.5);
        QVERIFY(hot.cooling() > cold.cooling());
        QVERIFY(hot.coolingLatent > cold.coolingLatent);  // humid south
        // A new, tight 1,568 sq ft ranch: well under the old rule of thumb of a ton per 550 sq ft.
        QVERIFY(cold.heating > 15000 && cold.heating < 45000);
        QVERIFY(hot.coolingTons >= 1.5 && hot.coolingTons <= 3.0);
        QCOMPARE(cold.design.heatingOutdoor, 4.0);
        // Design temperatures set by hand win.
        p.contract.energy.heatingDesignF = -20;
        const LoadReport colder = manualJ(p);
        QVERIFY(!colder.design.fromZone);
        QVERIFY(colder.heating > hot.heating * 2);
    }
    void envelopeMatters()
    {
        Project p = buildTemplate(StarterTemplate::Ranch);
        const LoadReport base = manualJ(p);
        p.contract.energy.ach50 = 7;
        QVERIFY(manualJ(p).heating > base.heating);
        p.contract.energy.ach50 = 3;
        p.contract.energy.windowSHGC = 0.6;
        QVERIFY(manualJ(p).coolingSensible > base.coolingSensible);
        p.contract.energy.windowSHGC = 0.25;
        p.contract.energy.ceilingR = 19;
        QVERIFY(manualJ(p).heating > base.heating);
    }
    void roomsGetTheirAir()
    {
        Project p = buildTemplate(StarterTemplate::TwoStory);
        const LoadReport r = manualJ(p);
        double sum = 0, heat = 0;
        for (const RoomLoad &l : r.rooms) {
            sum += l.cfm;
            heat += l.heating;
            QVERIFY(l.heating >= 0 && l.coolingSensible >= 0);
        }
        QVERIFY(std::abs(sum - r.blowerCfm) < 1);
        QVERIFY(std::abs(heat - r.heating) < 1);
        // The heating and cooling plan puts in the registers the loads call for.
        int wanted = 0, placed = 0;
        for (const RoomLoad &l : r.rooms)
            wanted += l.registers;
        for (const Level &l : p.levels())
            for (const Mark &m : hvacPlan(p, l.id).marks)
                placed += m.kind == MarkKind::Supply;
        QCOMPARE(placed, wanted);
        const HvacSizing s = hvacSizing(p);
        QVERIFY(s.fromLoads);
        QCOMPARE(s.coolingTons, r.coolingTons);
        QCOMPARE(s.heatingBtu, r.heatingBtu);
        // Garages and porches get nothing.
        QVERIFY(manualJ(buildTemplate(StarterTemplate::Garage)).empty());
    }
    void designTemperaturesAreSaved()
    {
        ContractData c;
        c.energy.heatingDesignF = -7;
        c.energy.coolingDesignF = 97;
        const ContractData back = contractDataFromJson(contractDataToJson(c));
        QCOMPARE(back.energy.heatingDesignF, -7.0);
        QCOMPARE(back.energy.coolingDesignF, 97.0);
        QCOMPARE(contractDataFromJson(contractDataToJson(ContractData{})).energy.heatingDesignF, EnergySettings::kNoDesignTemp);
    }
};

QTEST_MAIN(TestMep)
#include "test_mep.moc"
