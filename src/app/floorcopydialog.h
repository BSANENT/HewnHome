#pragma once
// Floors > Copy this floor up…: start the next storey from the floor being
// drawn on, picking what comes with it. One undo step.
class Document;
class QWidget;

bool copyFloorUpDialog(Document *doc, QWidget *parent);
