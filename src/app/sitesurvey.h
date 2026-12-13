#pragma once
// Site survey tools: importing a surveyor's point file (CSV or DXF), looking up
// ground elevations for the lot from the USGS 3D Elevation Program by address,
// and the grades and benchmark dialog with a suggested finished floor.
class Document;
class QWidget;

bool importSurveyFile(Document *doc, QWidget *parent);
bool lookupUsgsElevations(Document *doc, QWidget *parent);
bool editSiteGrades(Document *doc, QWidget *parent);
bool clearSurvey(Document *doc, QWidget *parent);
