#pragma once
class Document;
class QWidget;
// Asks what to put in, then lays out the active floor's electrical plan.
bool runElectricalDialog(Document *doc, QWidget *parent);
