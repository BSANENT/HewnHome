#include "sketchimport.h"

#include <QBuffer>
#include <QFileInfo>
#include <QImageReader>
#include <QInputDialog>
#include <QObject>
#include <QPainter>
#ifdef HEWN_HAVE_PDF
#include <QPdfDocument>
#endif

namespace {
constexpr int kMaxSide = 4000;  // pixels: plenty to trace by, small enough to keep files light

QImage shrink(QImage image)
{
    if (std::max(image.width(), image.height()) > kMaxSide)
        image = image.scaled(kMaxSide, kMaxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return image;
}
} // namespace

QString sketchFileFilter()
{
#ifdef HEWN_HAVE_PDF
    return QObject::tr("Sketches (*.png *.jpg *.jpeg *.heic *.tif *.tiff *.bmp *.gif *.webp *.pdf)");
#else
    return QObject::tr("Sketches (*.png *.jpg *.jpeg *.heic *.tif *.tiff *.bmp *.gif *.webp)");
#endif
}

LoadedSketch loadSketch(const QString &path, QWidget *parent, QString *error)
{
    LoadedSketch out;
    if (QFileInfo(path).suffix().compare(QLatin1String("pdf"), Qt::CaseInsensitive) == 0) {
#ifdef HEWN_HAVE_PDF
        QPdfDocument pdf;
        pdf.load(path);
        if (pdf.status() != QPdfDocument::Status::Ready || pdf.pageCount() < 1) {
            *error = QObject::tr("This PDF couldn't be opened. If it has a password, save a copy without one.");
            return out;
        }
        int page = 0;
        if (pdf.pageCount() > 1) {
            bool ok = false;
            page = QInputDialog::getInt(parent, QObject::tr("Trace a sketch"),
                                        QObject::tr("This PDF has %1 pages. Which page is the floor plan?").arg(pdf.pageCount()),
                                        1, 1, pdf.pageCount(), 1, &ok) - 1;
            if (!ok)
                return out;
        }
        const QSizeF points = pdf.pagePointSize(page);
        double dpi = 150;
        dpi = std::min(dpi, kMaxSide * 72.0 / std::max(points.width(), points.height()));
        const QSize size = (points * dpi / 72.0).toSize();
        QImage page_ = pdf.render(page, size);
        // PDF pages render with a clear background; sketches are drawn on white paper.
        QImage paper(page_.size(), QImage::Format_RGB32);
        paper.fill(Qt::white);
        QPainter(&paper).drawImage(0, 0, page_);
        out.image = paper;
        out.dotsPerInch = dpi;
        return out;
#else
        *error = QObject::tr("This copy of HewnHome can't read PDFs. Export the page as a PNG or JPEG and trace that.");
        return out;
#endif
    }
    QImageReader reader(path);
    reader.setAutoTransform(true);  // phone photos come in sideways otherwise
    const QImage image = reader.read();
    if (image.isNull()) {
        *error = QObject::tr("This picture couldn't be read (%1). Try saving it as PNG or JPEG.").arg(reader.errorString());
        return out;
    }
    out.image = shrink(image.convertToFormat(image.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32));
    return out;
}

QByteArray encodeSketch(const QImage &image)
{
    QByteArray png, jpeg;
    {
        QBuffer b(&png);
        b.open(QIODevice::WriteOnly);
        image.save(&b, "PNG");
    }
    if (!image.hasAlphaChannel()) {
        QBuffer b(&jpeg);
        b.open(QIODevice::WriteOnly);
        image.save(&b, "JPEG", 85);
    }
    // PNG keeps pencil lines crisp; take it unless JPEG is much smaller (a photo).
    return !jpeg.isEmpty() && jpeg.size() * 2 < png.size() ? jpeg : png;
}
