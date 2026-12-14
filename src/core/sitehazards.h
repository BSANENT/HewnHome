#pragma once
// Design loads by the site's location: the address is placed with the US
// Census geocoder, the seismic design category comes from the USGS design
// maps service (ASCE 7-16, site class D, as the 2021 IRC uses), and wind
// speed, ground snow load and climate zone come from values bundled here for
// each state (the usual value away from the coast and mountains), with a note
// where the state has hurricane coasts or mountain case-study areas. Plain
// model code: the app does the network requests and hands the replies in.
#include "model.h"

#include <QByteArray>
#include <QString>
#include <QUrl>
#include <vector>

namespace hewn {

struct GeoMatch {
    bool ok = false;
    double lat = 0, lon = 0;
    QString state;    // two-letter abbreviation, "CO"
    QString matched;  // the address as the geocoder matched it
};
// The one-line address the lookup uses: site address, then city, state and ZIP.
QString siteAddressLine(const Project &project);
QUrl censusGeocodeUrl(const QString &address);
GeoMatch parseCensusGeocode(const QByteArray &json);

struct SeismicResult {
    bool ok = false;
    double ss = 0, s1 = 0, sds = 0, sd1 = 0;
};
QUrl usgsSeismicUrl(double lat, double lon);
SeismicResult parseUsgsSeismic(const QByteArray &json);
// IRC Table R301.2.2.1.1: the seismic design category from SDS. "A", "B", "C", "D0", "D1", "D2" or "E".
QString ircSeismicCategory(double sds);

struct StateDesignValues {
    const char *abbr;
    const char *name;
    int wind;             // ultimate design wind speed, mph (ASCE 7-16, risk category II), inland
    int snow;             // ground snow load, psf, the usual value at low elevation
    const char *climate;  // IECC climate zone, most of the state
    bool hurricaneCoast;  // higher wind speeds along the coast
    bool mountainSnow;    // case-study snow areas in the mountains
};
const StateDesignValues *stateDesignValues(const QString &abbr);

// One value to put in Project Info, with where it came from.
struct LoadSuggestion {
    QString key;     // the InfoField key: "snowLoad", "windSpeed", "seismicCategory", "climateZone"
    QString label;   // "Ground snow load"
    QString value;   // "30 psf"
    QString source;  // "USGS design maps, SDS = 0.41 (site class D)"
    bool estimate = false;  // a state-wide value to confirm with the building department
};
std::vector<LoadSuggestion> suggestDesignLoads(const GeoMatch &where, const SeismicResult &seismic);
// Puts the chosen suggestions into the project's info.
void applyLoadSuggestions(Project &project, const std::vector<LoadSuggestion> &chosen);

} // namespace hewn
