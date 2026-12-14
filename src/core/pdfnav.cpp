#include "pdfnav.h"

#include <QFile>
#include <QObject>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>
#include <cctype>

namespace hewn {

QString pdfSheetUri(const QString &sheetNumber)
{
    return QStringLiteral("hewn-sheet:") + QString::fromLatin1(QUrl::toPercentEncoding(sheetNumber.trimmed()));
}

QString sheetFromPdfUri(const QString &uri)
{
    static const QString prefix = QStringLiteral("hewn-sheet:");
    if (!uri.startsWith(prefix))
        return {};
    return QUrl::fromPercentEncoding(uri.mid(prefix.size()).toLatin1());
}

namespace {

// A PDF as QPdfWriter writes it: classic cross-reference tables (an update
// may add more, chained by /Prev), plain dictionaries for the catalog, pages
// and annotations.
struct PdfFile {
    QByteArray data;
    std::map<int, qint64> offsets;  // each object's newest place
    QString trailer;                // the newest trailer's dictionary
    qint64 startxref = -1;
    int size = 0;

    bool load(const QString &path, QString *error)
    {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            if (error)
                *error = f.errorString();
            return false;
        }
        data = f.readAll();
        const qint64 sx = data.lastIndexOf("startxref");
        if (sx < 0)
            return fail(error);
        qint64 pos = sx + 9;
        bool ok = false;
        startxref = token(pos).toLongLong(&ok);
        if (!ok)
            return fail(error);
        // Newest first: an object already found keeps its newer place.
        qint64 at = startxref;
        for (int guard = 0; at >= 0 && guard < 64; ++guard) {
            qint64 p = at;
            if (token(p) != "xref")
                return fail(error);  // a cross-reference stream: not written by QPdfWriter
            for (;;) {
                const qint64 save = p;
                const QByteArray t = token(p);
                if (t == "trailer")
                    break;
                bool okStart = false, okCount = false;
                const int first = t.toInt(&okStart);
                const int count = token(p).toInt(&okCount);
                if (!okStart || !okCount || p >= data.size() || save == p)
                    return fail(error);
                for (int i = 0; i < count; ++i) {
                    const qint64 off = token(p).toLongLong();
                    token(p);  // generation
                    const QByteArray kind = token(p);
                    if (kind == "n" && !offsets.count(first + i))
                        offsets[first + i] = off;
                }
            }
            const qint64 end = data.indexOf("startxref", p);
            const QString dict = QString::fromLatin1(data.mid(p, end < 0 ? -1 : end - p));
            if (trailer.isEmpty())
                trailer = dict;
            static const QRegularExpression prevRe(QStringLiteral("/Prev\\s+(\\d+)"));
            const auto m = prevRe.match(dict);
            at = m.hasMatch() ? m.captured(1).toLongLong() : -1;
        }
        static const QRegularExpression sizeRe(QStringLiteral("/Size\\s+(\\d+)"));
        size = sizeRe.match(trailer).captured(1).toInt();
        if (size <= 0 || trailer.isEmpty())
            return fail(error);
        for (const auto &[n, off] : offsets)
            size = std::max(size, n + 1);
        return true;
    }
    static bool fail(QString *error)
    {
        if (error)
            *error = QObject::tr("The PDF isn't laid out the way HewnHome writes it.");
        return false;
    }
    QByteArray token(qint64 &p) const
    {
        while (p < data.size() && std::isspace(static_cast<unsigned char>(data[p])))
            ++p;
        const qint64 s = p;
        while (p < data.size() && !std::isspace(static_cast<unsigned char>(data[p])))
            ++p;
        return data.mid(s, p - s);
    }
    // The object's dictionary or array (before any stream).
    QString object(int n) const
    {
        const auto it = offsets.find(n);
        if (it == offsets.end())
            return {};
        const qint64 o = data.indexOf("obj", it->second);
        if (o < 0)
            return {};
        qint64 end = data.indexOf("endobj", o + 3);
        const qint64 stream = data.indexOf("stream", o + 3);
        if (stream >= 0 && (end < 0 || stream < end))
            end = stream;
        return QString::fromLatin1(data.mid(o + 3, end < 0 ? -1 : end - o - 3)).trimmed();
    }
    int ref(const QString &dict, const QString &key) const
    {
        const QRegularExpression re(QStringLiteral("/%1\\s+(\\d+)\\s+\\d+\\s+R").arg(key));
        const auto m = re.match(dict);
        return m.hasMatch() ? m.captured(1).toInt() : 0;
    }
    static std::vector<int> refs(const QString &text)
    {
        static const QRegularExpression re(QStringLiteral("(\\d+)\\s+\\d+\\s+R"));
        std::vector<int> out;
        for (auto it = re.globalMatch(text); it.hasNext();)
            out.push_back(it.next().captured(1).toInt());
        return out;
    }
    void pages(int n, std::vector<int> &out, int depth = 0) const
    {
        const QString o = object(n);
        static const QRegularExpression kidsRe(QStringLiteral("/Kids\\s*\\[([^\\]]*)\\]"));
        const auto m = kidsRe.match(o);
        if (!m.hasMatch()) {
            out.push_back(n);
            return;
        }
        if (depth > 32)
            return;
        for (int k : refs(m.captured(1)))
            pages(k, out, depth + 1);
    }
    // The page's height (points), for turning top-left rectangles into PDF space.
    double pageHeight(int n) const
    {
        static const QRegularExpression boxRe(QStringLiteral("/MediaBox\\s*\\[\\s*([-\\d.]+)\\s+([-\\d.]+)\\s+([-\\d.]+)\\s+([-\\d.]+)\\s*\\]"));
        for (int guard = 0, at = n; at && guard < 32; ++guard) {
            const QString o = object(at);
            const auto m = boxRe.match(o);
            if (m.hasMatch())
                return m.captured(4).toDouble() - m.captured(2).toDouble();
            at = ref(o, QStringLiteral("Parent"));
        }
        return 792;
    }
    // The page's annotations: the object holding the array (0 if inline or none) and the refs.
    std::pair<int, std::vector<int>> annots(int page) const
    {
        const QString o = object(page);
        if (const int arr = ref(o, QStringLiteral("Annots")))
            return {arr, refs(object(arr))};
        static const QRegularExpression inlineRe(QStringLiteral("/Annots\\s*\\[([^\\]]*)\\]"));
        const auto m = inlineRe.match(o);
        return {0, m.hasMatch() ? refs(m.captured(1)) : std::vector<int>{}};
    }
};

QString unescapePdfString(const QString &s)
{
    QString out;
    for (int i = 0; i < s.size(); ++i) {
        if (s[i] == QLatin1Char('\\') && i + 1 < s.size()) {
            const QChar c = s[++i];
            out += c == QLatin1Char('n') ? QChar('\n') : c == QLatin1Char('r') ? QChar('\r') : c == QLatin1Char('t') ? QChar('\t') : c;
        } else {
            out += s[i];
        }
    }
    return out;
}

QString uriOf(const QString &annot)
{
    static const QRegularExpression re(QStringLiteral("/URI\\s*\\(((?:[^()\\\\]|\\\\.)*)\\)"));
    const auto m = re.match(annot);
    return m.hasMatch() ? unescapePdfString(m.captured(1)) : QString();
}

QByteArray hexText(const QString &s)
{
    QByteArray utf16;
    utf16.append(char(0xFE)).append(char(0xFF));
    for (QChar c : s)
        utf16.append(char(c.unicode() >> 8)).append(char(c.unicode() & 0xFF));
    return "<" + utf16.toHex().toUpper() + ">";
}

QString fromHexText(const QString &hex)
{
    const QByteArray b = QByteArray::fromHex(hex.toLatin1());
    if (b.size() >= 2 && uchar(b[0]) == 0xFE && uchar(b[1]) == 0xFF) {
        QString s;
        for (int i = 2; i + 1 < b.size(); i += 2)
            s += QChar(ushort((uchar(b[i]) << 8) | uchar(b[i + 1])));
        return s;
    }
    return QString::fromLatin1(b);
}

QString num(double v) { return QString::number(v, 'f', 3); }

// The dictionary with `key`'s entry (a reference, name or flat array) taken out.
QString withoutKey(QString dict, const QString &key)
{
    const QRegularExpression re(QStringLiteral("/%1\\s*(\\d+\\s+\\d+\\s+R|/\\w+|\\[[^\\]]*\\])").arg(key));
    return dict.remove(re);
}

// `entries` added before the dictionary's closing >>.
QString withEntries(const QString &dict, const QString &entries)
{
    const int end = dict.lastIndexOf(QStringLiteral(">>"));
    if (end < 0)
        return dict;
    return dict.left(end) + entries + QLatin1Char('\n') + dict.mid(end);
}

} // namespace

bool addPdfNavigation(const QString &path, const std::vector<PdfBookmark> &bookmarks, const std::vector<PdfLink> &links,
                      const std::map<QString, int> &sheetPages, QString *error)
{
    PdfFile pdf;
    if (!pdf.load(path, error))
        return false;
    const int root = pdf.ref(pdf.trailer, QStringLiteral("Root"));
    const QString catalog = pdf.object(root);
    const int pagesRoot = pdf.ref(catalog, QStringLiteral("Pages"));
    if (!root || !pagesRoot)
        return PdfFile::fail(error);
    std::vector<int> pages;
    pdf.pages(pagesRoot, pages);
    if (pages.empty())
        return PdfFile::fail(error);

    std::map<int, QString> objects;  // new and changed objects
    int next = pdf.size;
    auto dest = [&](int page) { return QStringLiteral("[%1 0 R /Fit]").arg(pages[size_t(std::clamp(page, 0, int(pages.size()) - 1))]); };

    // Each page's links: the sheet links Qt wrote as web links, then the new ones.
    std::map<int, std::vector<PdfLink>> byPage;
    for (const PdfLink &l : links)
        if (l.page >= 0 && l.page < int(pages.size()) && l.target >= 0 && l.target < int(pages.size()))
            byPage[l.page].push_back(l);
    for (int i = 0; i < int(pages.size()); ++i) {
        const int page = pages[size_t(i)];
        auto [arrayObj, refs] = pdf.annots(page);
        for (int a : refs) {
            const QString annot = pdf.object(a);
            const QString uri = uriOf(annot);
            if (!uri.startsWith(QLatin1String("hewn-sheet:")))
                continue;
            static const QRegularExpression rectRe(QStringLiteral("/Rect\\s*\\[[^\\]]*\\]"));
            const QString rect = rectRe.match(annot).captured(0);
            const auto target = sheetPages.find(sheetFromPdfUri(uri));
            objects[a] = QStringLiteral("<<\n/Type /Annot\n/Subtype /Link\n%1\n/Border [0 0 0]\n%2>>")
                             .arg(rect, target == sheetPages.end() ? QString() : QStringLiteral("/Dest %1\n").arg(dest(target->second)));
        }
        const auto add = byPage.find(i);
        if (add == byPage.end())
            continue;
        const double h = pdf.pageHeight(page);
        for (const PdfLink &l : add->second) {
            const QRectF r = l.rect.normalized();
            const int n = next++;
            objects[n] = QStringLiteral("<<\n/Type /Annot\n/Subtype /Link\n/Rect [%1 %2 %3 %4]\n/Border [0 0 0]\n/Dest %5\n>>")
                             .arg(num(r.left()), num(h - r.bottom()), num(r.right()), num(h - r.top()), dest(l.target));
            refs.push_back(n);
        }
        QStringList list;
        for (int a : refs)
            list << QStringLiteral("%1 0 R").arg(a);
        const QString array = QStringLiteral("[ %1 ]").arg(list.join(QLatin1Char(' ')));
        if (arrayObj)
            objects[arrayObj] = array;
        else
            objects[page] = withEntries(withoutKey(pdf.object(page), QStringLiteral("Annots")), QStringLiteral("/Annots ") + array);
    }

    // Bookmarks: one outline item a sheet, in order.
    QString newCatalog = withoutKey(withoutKey(catalog, QStringLiteral("Outlines")), QStringLiteral("PageMode"));
    if (!bookmarks.empty()) {
        const int outlines = next++;
        const int first = next;
        next += int(bookmarks.size());
        for (int i = 0; i < int(bookmarks.size()); ++i) {
            QString item = QStringLiteral("<<\n/Title %1\n/Parent %2 0 R\n/Dest %3\n")
                               .arg(QString::fromLatin1(hexText(bookmarks[size_t(i)].title)))
                               .arg(outlines)
                               .arg(dest(bookmarks[size_t(i)].page));
            if (i > 0)
                item += QStringLiteral("/Prev %1 0 R\n").arg(first + i - 1);
            if (i + 1 < int(bookmarks.size()))
                item += QStringLiteral("/Next %1 0 R\n").arg(first + i + 1);
            objects[first + i] = item + QStringLiteral(">>");
        }
        objects[outlines] = QStringLiteral("<<\n/Type /Outlines\n/First %1 0 R\n/Last %2 0 R\n/Count %3\n>>")
                                .arg(first)
                                .arg(first + int(bookmarks.size()) - 1)
                                .arg(bookmarks.size());
        newCatalog = withEntries(newCatalog, QStringLiteral("/Outlines %1 0 R\n/PageMode /UseOutlines").arg(outlines));
    }
    objects[root] = newCatalog;

    // The update: the objects, their cross-reference table and a trailer pointing back.
    QByteArray tail = pdf.data.endsWith('\n') ? QByteArray() : QByteArray("\n");
    std::map<int, qint64> placed;
    for (const auto &[n, body] : objects) {
        placed[n] = pdf.data.size() + tail.size();
        tail += QByteArray::number(n) + " 0 obj\n" + body.toLatin1() + "\nendobj\n";
    }
    const qint64 xref = pdf.data.size() + tail.size();
    tail += "xref\n";
    for (const auto &[n, off] : placed)
        tail += QByteArray::number(n) + " 1\n" + QByteArray::number(off).rightJustified(10, '0') + " 00000 n \n";
    QString extra;
    if (const int info = pdf.ref(pdf.trailer, QStringLiteral("Info")))
        extra += QStringLiteral("/Info %1 0 R\n").arg(info);
    static const QRegularExpression idRe(QStringLiteral("/ID\\s*\\[[^\\]]*\\]"));
    if (const auto m = idRe.match(pdf.trailer); m.hasMatch())
        extra += m.captured(0) + QLatin1Char('\n');
    tail += QStringLiteral("trailer\n<<\n/Size %1\n/Root %2 0 R\n/Prev %3\n%4>>\nstartxref\n%5\n%%EOF\n")
                .arg(std::max(next, pdf.size))
                .arg(root)
                .arg(pdf.startxref)
                .arg(extra)
                .arg(xref)
                .toLatin1();
    QFile f(path);
    if (!f.open(QIODevice::Append) || f.write(tail) != tail.size()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

bool readPdfNavigation(const QString &path, PdfNavigation *out)
{
    PdfFile pdf;
    if (!pdf.load(path, nullptr))
        return false;
    const QString catalog = pdf.object(pdf.ref(pdf.trailer, QStringLiteral("Root")));
    std::vector<int> pages;
    pdf.pages(pdf.ref(catalog, QStringLiteral("Pages")), pages);
    auto pageIndex = [&](const QString &dict) {
        static const QRegularExpression destRe(QStringLiteral("/Dest\\s*\\[\\s*(\\d+)\\s+\\d+\\s+R"));
        const auto m = destRe.match(dict);
        if (!m.hasMatch())
            return -1;
        const auto it = std::find(pages.begin(), pages.end(), m.captured(1).toInt());
        return it == pages.end() ? -1 : int(it - pages.begin());
    };
    PdfNavigation nav;
    nav.pages = int(pages.size());
    if (const int outlines = pdf.ref(catalog, QStringLiteral("Outlines"))) {
        int item = pdf.ref(pdf.object(outlines), QStringLiteral("First"));
        for (int guard = 0; item && guard < 10000; ++guard) {
            const QString o = pdf.object(item);
            static const QRegularExpression titleRe(QStringLiteral("/Title\\s*<([0-9A-Fa-f]*)>"));
            nav.bookmarks.push_back(fromHexText(titleRe.match(o).captured(1)));
            nav.bookmarkPages.push_back(pageIndex(o));
            item = pdf.ref(o, QStringLiteral("Next"));
        }
    }
    for (int page : pages) {
        std::vector<int> jumps;
        std::vector<QString> uris;
        for (int a : pdf.annots(page).second) {
            const QString o = pdf.object(a);
            if (const int t = pageIndex(o); t >= 0)
                jumps.push_back(t);
            else if (const QString u = uriOf(o); !u.isEmpty())
                uris.push_back(u);
        }
        nav.jumps.push_back(jumps);
        nav.uris.push_back(uris);
    }
    *out = nav;
    return true;
}

} // namespace hewn
