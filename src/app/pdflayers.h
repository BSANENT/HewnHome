#pragma once
// PDF layers (optional content): a contractor can turn the dimensions, the
// electrical, the furniture and so on off and on in their PDF viewer. Each
// sheet is printed once per layer, and the pages are then folded into one
// page a sheet with each layer as optional content.
#include <QString>
#include <QStringList>

class QGraphicsItem;

enum class PdfLayer { Sheet, Floors, Walls, Fixtures, Furniture, Electrical, Dimensions, Notes };
constexpr int kPdfLayerCount = 8;

// The layers' names as the PDF viewer lists them, in drawing order.
QStringList pdfLayerNames();
// The layer being printed, or -1 when everything is (the usual).
int currentPdfLayer();
// Prints only one layer while it lives.
class PdfLayerScope {
public:
    explicit PdfLayerScope(int layer);
    ~PdfLayerScope();
    PdfLayerScope(const PdfLayerScope &) = delete;
    PdfLayerScope &operator=(const PdfLayerScope &) = delete;

private:
    int m_was;
};

// The layer a plan's item prints on, from its CAD layer (see dxfexport).
PdfLayer pdfLayerForCadLayer(const QString &cadLayer, bool text);

// `layered` holds each sheet as `names.size()` pages in a row, one per layer in
// that order (as Qt's PDF writer writes them). Writes `out` with one page a sheet,
// the layers drawn in order, each one optional content the viewer can turn off.
// Links on the first layer's page (the sheet index) are kept on the sheet's page.
bool mergePdfLayers(const QString &layered, const QString &out, const QStringList &names, QString *error);
