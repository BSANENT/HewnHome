#include "pdflayers.h"

#include <QFile>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <vector>

namespace {
int g_layer = -1;
}

QStringList pdfLayerNames()
{
    return {QObject::tr("Title block and drawings"), QObject::tr("Room colours and floor patterns"), QObject::tr("Walls, doors and windows"),
            QObject::tr("Fixtures and cabinets"), QObject::tr("Furniture"), QObject::tr("Electrical"), QObject::tr("Dimensions"),
            QObject::tr("Room names and notes")};
}

int currentPdfLayer() { return g_layer; }
PdfLayerScope::PdfLayerScope(int layer) : m_was(g_layer) { g_layer = layer; }
PdfLayerScope::~PdfLayerScope() { g_layer = m_was; }

PdfLayer pdfLayerForCadLayer(const QString &l, bool text)
{
    if (l == QLatin1String("A-AREA-IDEN"))
        return text ? PdfLayer::Notes : PdfLayer::Floors;
    if (l == QLatin1String("A-FLOR-PATT"))
        return PdfLayer::Floors;
    if (l == QLatin1String("A-ANNO-DIMS"))
        return PdfLayer::Dimensions;
    if (l == QLatin1String("A-ANNO-NOTE") || l == QLatin1String("A-ANNO-SYMB"))
        return PdfLayer::Notes;
    if (l == QLatin1String("I-FURN"))
        return PdfLayer::Furniture;
    if (l.startsWith(QLatin1String("E-")))
        return PdfLayer::Electrical;
    if (l == QLatin1String("A-FLOR-CASE") || l.startsWith(QLatin1String("P-")) || l.startsWith(QLatin1String("Q-")))
        return PdfLayer::Fixtures;
    return text ? PdfLayer::Notes : PdfLayer::Walls;
}

// ------------------------------------------------------------------ merging

namespace {

struct PdfObject {
    QByteArray dict;    // the object's value, a dictionary or anything else, as written
    QByteArray stream;  // its stream's bytes, still encoded; empty for none
    bool hasStream = false;
};

// The end of the value starting at `i`: a dictionary or array balanced with its
// strings skipped, or a plain token run up to "stream" or "endobj".
int valueEnd(const QByteArray &d, int i)
{
    int depth = 0;
    for (int k = i; k < d.size(); ++k) {
        const char c = d[k];
        if (c == '(') {
            int paren = 1;
            for (++k; k < d.size() && paren > 0; ++k) {
                if (d[k] == '\\')
                    ++k;
                else if (d[k] == '(')
                    ++paren;
                else if (d[k] == ')')
                    --paren;
            }
            --k;
        } else if (c == '<' && k + 1 < d.size() && d[k + 1] == '<') {
            ++depth, ++k;
        } else if (c == '>' && k + 1 < d.size() && d[k + 1] == '>') {
            --depth, ++k;
            if (depth == 0)
                return k + 1;
        } else if (c == '[') {
            ++depth;
        } else if (c == ']') {
            if (--depth == 0)
                return k + 1;
        } else if (depth == 0 && (d.mid(k, 6) == "stream" || d.mid(k, 6) == "endobj")) {
            return k;
        }
    }
    return int(d.size());
}

struct Parsed {
    QMap<int, PdfObject> objects;
    QByteArray trailer;
};

bool parsePdf(const QByteArray &d, Parsed &out, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    const int sx = int(d.lastIndexOf("startxref"));
    if (sx < 0)
        return fail(QObject::tr("The PDF has no cross-reference table."));
    const int xref = QByteArray(d.mid(sx + 9).trimmed()).split('\n').value(0).trimmed().toInt();
    if (d.mid(xref, 4) != "xref")
        return fail(QObject::tr("The PDF's cross-reference table is not where it says."));
    // Subsections: "first count" then count lines of "offset gen n|f".
    QMap<int, int> offsets;
    int pos = xref + 4;
    const int trailerAt = int(d.indexOf("trailer", pos));
    const QList<QByteArray> lines = d.mid(pos, trailerAt - pos).split('\n');
    int next = -1, left = 0;
    for (QByteArray line : lines) {
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        const QList<QByteArray> parts = line.split(' ');
        if (left == 0 && parts.size() == 2) {
            next = parts[0].toInt(), left = parts[1].toInt();
            continue;
        }
        if (parts.size() >= 3 && left > 0) {
            if (parts[2] == "n")
                offsets[next] = parts[0].toInt();
            ++next, --left;
        }
    }
    out.trailer = d.mid(trailerAt + 7, valueEnd(d, int(d.indexOf("<<", trailerAt))) - trailerAt - 7);
    // The objects: values first, then streams once every /Length can be looked up.
    QMap<int, int> streamStarts;
    for (auto it = offsets.begin(); it != offsets.end(); ++it) {
        const int at = it.value();
        const int objKw = int(d.indexOf("obj", at));
        if (objKw < 0)
            return fail(QObject::tr("The PDF is damaged."));
        int i = objKw + 3;
        while (i < d.size() && QChar(d[i]).isSpace())
            ++i;
        const int end = valueEnd(d, i);
        PdfObject o;
        o.dict = d.mid(i, end - i).trimmed();
        int k = end;
        while (k < d.size() && QChar(d[k]).isSpace())
            ++k;
        if (d.mid(k, 6) == "stream") {
            k += 6;
            if (d[k] == '\r')
                ++k;
            if (d[k] == '\n')
                ++k;
            o.hasStream = true;
            streamStarts[it.key()] = k;
        }
        out.objects[it.key()] = o;
    }
    static const QRegularExpression lengthRe(QStringLiteral("/Length\\s+(\\d+)(\\s+0\\s+R)?"));
    for (auto it = streamStarts.begin(); it != streamStarts.end(); ++it) {
        PdfObject &o = out.objects[it.key()];
        const auto m = lengthRe.match(QString::fromLatin1(o.dict));
        if (!m.hasMatch())
            return fail(QObject::tr("A stream in the PDF has no length."));
        int len = m.captured(1).toInt();
        if (!m.captured(2).isEmpty())
            len = out.objects.value(len).dict.trimmed().toInt();
        o.stream = d.mid(it.value(), len);
    }
    return true;
}

// `/Key value` from a dictionary, as written ("12 0 R", "[0 0 612 792]").
QByteArray entry(const QByteArray &dict, const QByteArray &key)
{
    const QByteArray k = "/" + key;
    int at = 0;
    while ((at = int(dict.indexOf(k, at))) >= 0) {
        const int after = at + int(k.size());
        if (after < dict.size() && (QChar(dict[after]).isLetterOrNumber()))
            at = after;
        else
            break;
    }
    if (at < 0)
        return {};
    int i = at + int(k.size());
    while (i < dict.size() && QChar(dict[i]).isSpace())
        ++i;
    if (dict.mid(i, 2) == "<<" || dict[i] == '[')
        return dict.mid(i, valueEnd(dict, i) - i);
    // A reference, a number or a name.
    static const QRegularExpression ref(QStringLiteral("^(\\d+\\s+\\d+\\s+R|/[^\\s/<>\\[\\]()]+|[-+.\\d]+|true|false)"));
    const auto m = ref.match(QString::fromLatin1(dict.mid(i, 64)));
    return m.hasMatch() ? m.captured(1).toLatin1() : QByteArray();
}

int refNumber(const QByteArray &ref) { return ref.trimmed().split(' ').value(0).toInt(); }

// The pages in order, from the page tree.
void collectPages(const Parsed &p, int node, std::vector<int> &pages, int guard = 0)
{
    if (guard > 64 || !p.objects.contains(node))
        return;
    const QByteArray &d = p.objects[node].dict;
    if (entry(d, "Type") == "/Page") {
        pages.push_back(node);
        return;
    }
    QByteArray kids = entry(d, "Kids");
    kids = kids.mid(1, kids.size() - 2);
    static const QRegularExpression r(QStringLiteral("(\\d+)\\s+\\d+\\s+R"));
    for (auto it = r.globalMatch(QString::fromLatin1(kids)); it.hasNext();)
        collectPages(p, it.next().captured(1).toInt(), pages, guard + 1);
}

QByteArray pdfString(const QString &s)
{
    // UTF-16 with a byte order mark, escaped, as Qt writes titles.
    QByteArray out = "(\xfe\xff";
    for (QChar c : s) {
        const char hi = char(c.unicode() >> 8), lo = char(c.unicode() & 0xff);
        for (char b : {hi, lo}) {
            if (b == '(' || b == ')' || b == '\\')
                out += '\\';
            out += b;
        }
    }
    return out + ")";
}

} // namespace

bool mergePdfLayers(const QString &layered, const QString &outPath, const QStringList &names, QString *error)
{
    QFile in(layered);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QObject::tr("Could not read %1.").arg(layered);
        return false;
    }
    const QByteArray d = in.readAll();
    in.close();
    Parsed p;
    if (!parsePdf(d, p, error))
        return false;
    const int root = refNumber(entry(p.trailer, "Root"));
    const QByteArray info = entry(p.trailer, "Info");
    if (!p.objects.contains(root)) {
        if (error)
            *error = QObject::tr("The PDF has no catalog.");
        return false;
    }
    const int pagesRoot = refNumber(entry(p.objects[root].dict, "Pages"));
    std::vector<int> pages;
    collectPages(p, pagesRoot, pages);
    const int k = int(names.size());
    if (k <= 0 || pages.empty() || pages.size() % size_t(k) != 0) {
        if (error)
            *error = QObject::tr("The layered PDF has %1 pages, not a whole number of sheets.").arg(pages.size());
        return false;
    }
    int nextNumber = p.objects.isEmpty() ? 1 : p.objects.lastKey() + 1;
    QMap<int, PdfObject> out;
    // Everything but the catalog, the page tree and the pages is kept as it is.
    std::vector<int> pageTree{pagesRoot};
    for (auto it = p.objects.begin(); it != p.objects.end(); ++it)
        if (it.key() != root && std::find(pages.begin(), pages.end(), it.key()) == pages.end() &&
            entry(it.value().dict, "Type") != "/Pages")
            out[it.key()] = it.value();
    // The layers.
    std::vector<int> ocgs;
    for (const QString &name : names) {
        const int n = nextNumber++;
        out[n].dict = "<<\n/Type /OCG\n/Name " + pdfString(name) + "\n>>";
        ocgs.push_back(n);
    }
    const int newPagesRoot = nextNumber++;
    std::vector<int> newPages;
    for (size_t sheet = 0; sheet * size_t(k) < pages.size(); ++sheet) {
        QByteArray xobjects, properties, content;
        QByteArray mediaBox, annots;
        for (int layer = 0; layer < k; ++layer) {
            const PdfObject &page = p.objects[pages[sheet * size_t(k) + size_t(layer)]];
            if (mediaBox.isEmpty())
                mediaBox = entry(page.dict, "MediaBox");
            // Links (the sheet index's) are drawn with the first layer: its copy is kept, once.
            if (layer == 0)
                annots = entry(page.dict, "Annots");
            const QByteArray contents = entry(page.dict, "Contents");
            if (contents.isEmpty() || contents.startsWith('['))
                continue;  // Qt writes one content stream a page
            const PdfObject &stream = p.objects[refNumber(contents)];
            QByteArray resources = entry(page.dict, "Resources");
            // Each layer's page becomes a form drawn on the sheet's page.
            const int form = nextNumber++;
            const QByteArray filter = entry(stream.dict, "Filter");
            PdfObject f;
            f.dict = "<<\n/Type /XObject\n/Subtype /Form\n/BBox " + entry(page.dict, "MediaBox") + "\n/Resources " + resources +
                     (filter.isEmpty() ? QByteArray() : "\n/Filter " + filter) + "\n/Length " + QByteArray::number(stream.stream.size()) + "\n>>";
            f.stream = stream.stream;
            f.hasStream = true;
            out[form] = f;
            const QByteArray x = "/L" + QByteArray::number(layer), oc = "/OC" + QByteArray::number(layer);
            xobjects += x + " " + QByteArray::number(form) + " 0 R ";
            properties += oc + " " + QByteArray::number(ocgs[size_t(layer)]) + " 0 R ";
            content += "/OC " + oc + " BDC q " + x + " Do Q EMC\n";
        }
        const int contentObj = nextNumber++;
        out[contentObj].dict = "<<\n/Length " + QByteArray::number(content.size()) + "\n>>";
        out[contentObj].stream = content;
        out[contentObj].hasStream = true;
        const int pageObj = nextNumber++;
        out[pageObj].dict = "<<\n/Type /Page\n/Parent " + QByteArray::number(newPagesRoot) + " 0 R\n/MediaBox " + mediaBox +
                            "\n/Resources << /XObject << " + xobjects + ">> /Properties << " + properties + ">> >>\n/Contents " +
                            QByteArray::number(contentObj) + " 0 R" + (annots.isEmpty() ? QByteArray() : "\n/Annots " + annots) + "\n>>";
        newPages.push_back(pageObj);
    }
    QByteArray kids;
    for (int n : newPages)
        kids += QByteArray::number(n) + " 0 R ";
    out[newPagesRoot].dict = "<<\n/Type /Pages\n/Kids [" + kids + "]\n/Count " + QByteArray::number(newPages.size()) + "\n>>";
    QByteArray layerList;
    for (int n : ocgs)
        layerList += QByteArray::number(n) + " 0 R ";
    // The catalog: the layers listed and all on, with the viewer's layer panel open.
    out[root].dict = "<<\n/Type /Catalog\n/Pages " + QByteArray::number(newPagesRoot) + " 0 R\n/PageMode /UseOC\n/OCProperties << /OCGs [" +
                     layerList + "] /D << /Name (Layers) /Order [" + layerList + "] /ON [" + layerList + "] /OFF [] >> >>\n>>";

    // Written out with a fresh cross-reference table.
    QByteArray pdf = "%PDF-1.5\n%\xe2\xe3\xcf\xd3\n";
    const int size = out.lastKey() + 1;
    std::vector<qint64> at(size_t(size), -1);
    for (auto it = out.begin(); it != out.end(); ++it) {
        at[size_t(it.key())] = pdf.size();
        pdf += QByteArray::number(it.key()) + " 0 obj\n" + it.value().dict + "\n";
        if (it.value().hasStream)
            pdf += "stream\n" + it.value().stream + "\nendstream\n";
        pdf += "endobj\n";
    }
    const qint64 xref = pdf.size();
    pdf += "xref\n0 " + QByteArray::number(size) + "\n";
    for (int n = 0; n < size; ++n) {
        if (at[size_t(n)] < 0)
            pdf += n == 0 ? "0000000000 65535 f \n" : "0000000000 00000 f \n";
        else
            pdf += QByteArray::number(at[size_t(n)]).rightJustified(10, '0') + " 00000 n \n";
    }
    pdf += "trailer\n<<\n/Size " + QByteArray::number(size) + (info.isEmpty() ? QByteArray() : "\n/Info " + info) + "\n/Root " +
           QByteArray::number(root) + " 0 R\n>>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";
    QSaveFile file(outPath);
    if (!file.open(QIODevice::WriteOnly) || file.write(pdf) != pdf.size() || !file.commit()) {
        if (error)
            *error = QObject::tr("Could not write %1.").arg(outPath);
        return false;
    }
    return true;
}
