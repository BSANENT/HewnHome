#pragma once
// Reading a photo, scan or PDF page so it can be traced (see trace.h).
#include <QByteArray>
#include <QImage>
#include <QString>

class QWidget;

struct LoadedSketch {
    QImage image;
    double dotsPerInch = 0;  // known for a PDF page, 0 for a photo
};

// The file-dialog filter for what can be traced.
QString sketchFileFilter();

// Loads an image (turned upright from camera data) or asks which page of a
// PDF to use. Large images are shrunk. Returns a null image and sets
// `error` on failure; returns a null image with no error if cancelled.
LoadedSketch loadSketch(const QString &path, QWidget *parent, QString *error);

// PNG for line drawings, JPEG for photos, whichever is smaller.
QByteArray encodeSketch(const QImage &image);
