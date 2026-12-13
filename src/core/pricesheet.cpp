#include "pricesheet.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamReader>

#include <zlib.h>

#include <algorithm>
#include <cmath>

namespace hewn {

// ---------------------------------------------------------------- reading

QStringList PriceSheet::headers() const
{
    QStringList out;
    const int n = columnCount();
    for (int c = 0; c < n; ++c) {
        QString name;
        if (headerRow >= 0 && headerRow < int(rows.size()) && c < rows[size_t(headerRow)].size())
            name = rows[size_t(headerRow)][c].trimmed();
        QString letter;
        for (int k = c + 1; k > 0; k = (k - 1) / 26)
            letter.prepend(QChar(QLatin1Char('A').unicode() + (k - 1) % 26));
        out << (name.isEmpty() ? QStringLiteral("Column %1").arg(letter) : name);
    }
    return out;
}

int PriceSheet::columnCount() const
{
    int n = 0;
    for (const QStringList &r : rows)
        n = std::max(n, int(r.size()));
    return n;
}

PriceSheet parseDelimited(const QString &input)
{
    PriceSheet sheet;
    QString text = input;
    if (text.startsWith(QChar(0xFEFF)))
        text.remove(0, 1);
    // The delimiter the first lines use most, outside quotes.
    QChar delim = QLatin1Char(',');
    {
        int counts[3] = {0, 0, 0};
        const QChar cands[3] = {QLatin1Char(','), QLatin1Char(';'), QLatin1Char('\t')};
        bool quoted = false;
        int lines = 0;
        for (QChar ch : text) {
            if (ch == QLatin1Char('"'))
                quoted = !quoted;
            else if (!quoted && ch == QLatin1Char('\n') && ++lines > 20)
                break;
            for (int k = 0; k < 3; ++k)
                if (!quoted && ch == cands[k])
                    ++counts[k];
        }
        const int best = int(std::max_element(counts, counts + 3) - counts);
        if (counts[best] > 0)
            delim = cands[best];
    }
    QStringList row;
    QString field;
    bool quoted = false;
    auto endRow = [&] {
        row << field;
        field.clear();
        if (!(row.size() == 1 && row.front().trimmed().isEmpty()))
            sheet.rows.push_back(row);
        row.clear();
    };
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar ch = text[i];
        if (quoted) {
            if (ch == QLatin1Char('"')) {
                if (i + 1 < text.size() && text[i + 1] == QLatin1Char('"')) {
                    field += ch;
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                field += ch;
            }
        } else if (ch == QLatin1Char('"') && field.trimmed().isEmpty()) {
            field.clear();
            quoted = true;
        } else if (ch == delim) {
            row << field;
            field.clear();
        } else if (ch == QLatin1Char('\n')) {
            endRow();
        } else if (ch != QLatin1Char('\r')) {
            field += ch;
        }
    }
    if (!field.isEmpty() || !row.isEmpty())
        endRow();
    if (sheet.rows.empty())
        sheet.error = QStringLiteral("The file has no rows.");
    return sheet;
}

namespace {

quint32 le32(const QByteArray &d, qsizetype at) { return quint32(quint8(d[at])) | quint32(quint8(d[at + 1])) << 8 | quint32(quint8(d[at + 2])) << 16 | quint32(quint8(d[at + 3])) << 24; }
quint16 le16(const QByteArray &d, qsizetype at) { return quint16(quint8(d[at]) | quint8(d[at + 1]) << 8); }

// The files in a zip archive, by name, inflated. Only stored and deflated entries.
std::map<QString, QByteArray> unzip(const QByteArray &zip, const QStringList &wanted, QString *error)
{
    std::map<QString, QByteArray> out;
    // The end of central directory record, searched for from the end.
    qsizetype eocd = -1;
    for (qsizetype i = zip.size() - 22; i >= std::max<qsizetype>(0, zip.size() - 22 - 65535); --i)
        if (le32(zip, i) == 0x06054b50) {
            eocd = i;
            break;
        }
    if (eocd < 0) {
        *error = QStringLiteral("This is not an Excel workbook (.xlsx).");
        return out;
    }
    const int entries = le16(zip, eocd + 10);
    qsizetype at = le32(zip, eocd + 16);
    for (int n = 0; n < entries && at + 46 <= zip.size() && le32(zip, at) == 0x02014b50; ++n) {
        const int method = le16(zip, at + 10);
        const quint32 csize = le32(zip, at + 20), usize = le32(zip, at + 24);
        const int nameLen = le16(zip, at + 28), extraLen = le16(zip, at + 30), commentLen = le16(zip, at + 32);
        const qsizetype local = le32(zip, at + 42);
        const QString name = QString::fromUtf8(zip.mid(at + 46, nameLen));
        at += 46 + nameLen + extraLen + commentLen;
        if (!wanted.contains(name) || local + 30 > zip.size() || le32(zip, local) != 0x04034b50)
            continue;
        const qsizetype data = local + 30 + le16(zip, local + 26) + le16(zip, local + 28);
        if (data + qsizetype(csize) > zip.size() || usize > 200u * 1024 * 1024)
            continue;
        if (method == 0) {
            out[name] = zip.mid(data, csize);
        } else if (method == 8) {
            QByteArray buf(qsizetype(usize), Qt::Uninitialized);
            z_stream s{};
            s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(zip.constData() + data));
            s.avail_in = csize;
            s.next_out = reinterpret_cast<Bytef *>(buf.data());
            s.avail_out = usize;
            if (inflateInit2(&s, -MAX_WBITS) == Z_OK) {
                const int r = inflate(&s, Z_FINISH);
                inflateEnd(&s);
                if (r == Z_STREAM_END)
                    out[name] = buf.left(qsizetype(s.total_out));
            }
        }
    }
    return out;
}

int columnIndex(QStringView ref)
{
    int c = 0;
    for (QChar ch : ref) {
        if (!ch.isLetter())
            break;
        c = c * 26 + (ch.toUpper().unicode() - 'A' + 1);
    }
    return c - 1;
}

} // namespace

PriceSheet parseXlsx(const QByteArray &data)
{
    PriceSheet sheet;
    // Find the first worksheet through the workbook and its relationships.
    QString error;
    auto files = unzip(data, {QStringLiteral("xl/workbook.xml"), QStringLiteral("xl/_rels/workbook.xml.rels"), QStringLiteral("xl/sharedStrings.xml")}, &error);
    if (!error.isEmpty()) {
        sheet.error = error;
        return sheet;
    }
    QString rid, target = QStringLiteral("xl/worksheets/sheet1.xml");
    {
        QXmlStreamReader x(files[QStringLiteral("xl/workbook.xml")]);
        while (!x.atEnd() && rid.isEmpty())
            if (x.readNext() == QXmlStreamReader::StartElement && x.name() == QLatin1String("sheet"))
                for (const QXmlStreamAttribute &a : x.attributes())
                    if (a.name() == QLatin1String("id"))
                        rid = a.value().toString();
    }
    if (!rid.isEmpty()) {
        QXmlStreamReader x(files[QStringLiteral("xl/_rels/workbook.xml.rels")]);
        while (!x.atEnd())
            if (x.readNext() == QXmlStreamReader::StartElement && x.name() == QLatin1String("Relationship") &&
                x.attributes().value(QLatin1String("Id")) == rid) {
                QString t = x.attributes().value(QLatin1String("Target")).toString();
                target = t.startsWith(QLatin1Char('/')) ? t.mid(1) : QStringLiteral("xl/") + t;
                break;
            }
    }
    QStringList shared;
    {
        QXmlStreamReader x(files[QStringLiteral("xl/sharedStrings.xml")]);
        QString current;
        bool inSi = false;
        while (!x.atEnd()) {
            const auto tok = x.readNext();
            if (tok == QXmlStreamReader::StartElement && x.name() == QLatin1String("si")) {
                inSi = true;
                current.clear();
            } else if (tok == QXmlStreamReader::StartElement && inSi && x.name() == QLatin1String("t")) {
                current += x.readElementText();
            } else if (tok == QXmlStreamReader::EndElement && x.name() == QLatin1String("si")) {
                inSi = false;
                shared << current;
            }
        }
    }
    const auto sheetFiles = unzip(data, {target}, &error);
    const auto it = sheetFiles.find(target);
    if (it == sheetFiles.end()) {
        sheet.error = QStringLiteral("Could not find the first worksheet in the workbook.");
        return sheet;
    }
    QXmlStreamReader x(it->second);
    QStringList row;
    int col = 0;
    QString type, value;
    bool inCell = false;
    while (!x.atEnd()) {
        const auto tok = x.readNext();
        if (tok == QXmlStreamReader::StartElement) {
            if (x.name() == QLatin1String("row")) {
                row.clear();
                col = 0;
            } else if (x.name() == QLatin1String("c")) {
                inCell = true;
                type = x.attributes().value(QLatin1String("t")).toString();
                const QStringView ref = x.attributes().value(QLatin1String("r"));
                col = ref.isEmpty() ? int(row.size()) : columnIndex(ref);
                value.clear();
            } else if (inCell && (x.name() == QLatin1String("v") || x.name() == QLatin1String("t"))) {
                value += x.readElementText();
            }
        } else if (tok == QXmlStreamReader::EndElement) {
            if (x.name() == QLatin1String("c")) {
                inCell = false;
                if (type == QLatin1String("s")) {
                    const int k = value.toInt();
                    value = k >= 0 && k < shared.size() ? shared[k] : QString();
                } else if (type.isEmpty() || type == QLatin1String("n")) {
                    bool ok = false;
                    const double v = value.toDouble(&ok);
                    if (ok)
                        value = QString::number(v, 'g', 12);
                }
                if (col >= 0 && col < 1000) {
                    while (row.size() <= col)
                        row << QString();
                    row[col] = value;
                }
            } else if (x.name() == QLatin1String("row")) {
                if (std::any_of(row.begin(), row.end(), [](const QString &s) { return !s.trimmed().isEmpty(); }))
                    sheet.rows.push_back(row);
            }
        }
    }
    if (x.hasError())
        sheet.error = QStringLiteral("The worksheet could not be read: %1").arg(x.errorString());
    else if (sheet.rows.empty())
        sheet.error = QStringLiteral("The first worksheet is empty.");
    return sheet;
}

PriceSheet readPriceSheet(const QString &path)
{
    PriceSheet sheet;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        sheet.error = QStringLiteral("Could not open %1.").arg(path);
        return sheet;
    }
    const QByteArray data = f.readAll();
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("xls")) {
        sheet.error = QStringLiteral("Old Excel files (.xls) can't be read. Open it in Excel or Numbers and save it as .xlsx or CSV.");
        return sheet;
    }
    sheet = suffix == QLatin1String("xlsx") || data.startsWith("PK\x03\x04") ? parseXlsx(data) : parseDelimited(QString::fromUtf8(data));
    sheet.name = QFileInfo(path).fileName();
    return sheet;
}

// ---------------------------------------------------------------- columns

double parsePrice(const QString &input)
{
    static const QRegularExpression number(QStringLiteral("-?\\d[\\d,]*(?:\\.\\d+)?|-?\\.\\d+"));
    const auto m = number.match(input);
    if (!m.hasMatch())
        return 0.0;
    QString s = m.captured(0);
    s.remove(QLatin1Char(','));
    return std::max(0.0, s.toDouble());
}

PriceColumns guessPriceColumns(PriceSheet &sheet)
{
    PriceColumns c;
    auto score = [](const QString &cell, std::initializer_list<const char *> words) {
        const QString s = cell.trimmed().toLower();
        for (const char *w : words)
            if (s == QLatin1String(w) || s.startsWith(QLatin1String(w)) || s.contains(QLatin1String(w)))
                return true;
        return false;
    };
    // The header row: the first of the top rows with a description-like and a price-like name.
    sheet.headerRow = -1;
    for (int r = 0; r < std::min<int>(15, int(sheet.rows.size())) && sheet.headerRow < 0; ++r) {
        const QStringList &row = sheet.rows[size_t(r)];
        PriceColumns h;
        for (int k = 0; k < row.size(); ++k) {
            const QString &cell = row[k];
            if (h.sku < 0 && score(cell, {"sku", "item #", "item no", "item number", "part", "product #", "product code", "code", "upc"}))
                h.sku = k;
            else if (h.description < 0 && score(cell, {"desc", "item", "product", "name", "material"}))
                h.description = k;
            else if (h.price < 0 && score(cell, {"price", "cost", "each", "amount", "rate", "net"}))
                h.price = k;
            else if (h.unit < 0 && score(cell, {"uom", "unit", "u/m", "per", "um"}))
                h.unit = k;
        }
        if (h.description >= 0 && h.price >= 0) {
            sheet.headerRow = r;
            c = h;
        }
    }
    if (c.valid())
        return c;
    // No names: the longest text column is the description, the first mostly-money column the price.
    const int cols = sheet.columnCount();
    std::vector<double> textLen(size_t(cols), 0), numeric(size_t(cols), 0);
    for (const QStringList &row : sheet.rows)
        for (int k = 0; k < row.size(); ++k) {
            const QString s = row[k].trimmed();
            static const QRegularExpression money(QStringLiteral("^\\$?\\s*\\d[\\d,]*(\\.\\d+)?$"));
            if (money.match(s).hasMatch())
                numeric[size_t(k)] += s.contains(QLatin1Char('.')) || s.contains(QLatin1Char('$')) ? 1.0 : 0.3;
            else
                textLen[size_t(k)] += s.size();
        }
    for (int k = 0; k < cols; ++k) {
        if (c.description < 0 || textLen[size_t(k)] > textLen[size_t(c.description)])
            c.description = k;
    }
    for (int k = 0; k < cols; ++k)
        if (k != c.description && numeric[size_t(k)] > 0 && (c.price < 0 || numeric[size_t(k)] > numeric[size_t(c.price)]))
            c.price = k;
    if (c.description == c.price)
        c.price = -1;
    return c;
}

// ---------------------------------------------------------------- units

PriceBasis priceBasis(const QString &unit, const QString &description)
{
    const QString u = unit.trimmed().toUpper().remove(QLatin1Char('.')).remove(QLatin1Char('/'));
    if (u == QLatin1String("MBF") || u == QLatin1String("M") || u == QLatin1String("MBM") || u == QLatin1String("PER MBF"))
        return PriceBasis::PerThousandBoardFeet;
    if (u == QLatin1String("LF") || u == QLatin1String("FT") || u == QLatin1String("LIN FT") || u == QLatin1String("FOOT") ||
        u == QLatin1String("PER FT") || u == QLatin1String("PER LF") || u == QLatin1String("LINEAR FT"))
        return PriceBasis::PerFoot;
    if (u == QLatin1String("C") || u == QLatin1String("CWT") || u == QLatin1String("PER 100") || u == QLatin1String("100"))
        return PriceBasis::PerHundred;
    const QString d = description.toUpper();
    if (d.contains(QLatin1String("/MBF")) || d.contains(QLatin1String("PER MBF")))
        return PriceBasis::PerThousandBoardFeet;
    if (d.contains(QLatin1String("/LF")) || d.contains(QLatin1String("PER LF")) || d.contains(QLatin1String("/FT")))
        return PriceBasis::PerFoot;
    return PriceBasis::Each;
}

namespace {

// Nominal size and length in feet of a lumber item ("2x6 x 16' plates", "2x4 studs, 92 5/8\" precut (8' walls)").
bool lumberSize(const QString &item, double *t, double *w, double *feet)
{
    static const QRegularExpression size(QStringLiteral("^(\\d+)x(\\d+)\\b"));
    const auto m = size.match(item);
    if (m.hasMatch()) {
        *t = m.captured(1).toDouble();
        *w = m.captured(2).toDouble();
    }
    static const QRegularExpression precut(QStringLiteral("(\\d+) (\\d+)/(\\d+)\" precut"));
    static const QRegularExpression sized(QStringLiteral("^\\d+x\\d+ x (\\d+)'"));
    static const QRegularExpression trailing(QStringLiteral(", (\\d+)'(?: lengths)?$"));
    if (auto p = precut.match(item); p.hasMatch())
        *feet = (p.captured(1).toDouble() + p.captured(2).toDouble() / p.captured(3).toDouble()) / 12.0;
    else if (auto s = sized.match(item); s.hasMatch())
        *feet = s.captured(1).toDouble();
    else if (auto e = trailing.match(item); e.hasMatch())
        *feet = e.captured(1).toDouble();
    else
        return false;
    return true;
}

QString money(double v) { return QStringLiteral("$") + QString::number(v, 'f', 2); }

} // namespace

double convertPrice(double price, PriceBasis basis, const MaterialLine &item, QString *how)
{
    if (how)
        how->clear();
    const QString unit = item.unit;
    const bool byFoot = unit == QLatin1String("lin ft");
    double t = 0, w = 0, feet = 0;
    const bool sized = lumberSize(item.item, &t, &w, &feet);
    switch (basis) {
    case PriceBasis::Each:
        return price;
    case PriceBasis::PerHundred:
        if (how)
            *how = QStringLiteral("%1 per 100").arg(money(price));
        return price / 100.0;
    case PriceBasis::PerFoot:
        if (byFoot)
            return price;
        if (sized && feet > 0) {
            if (how)
                *how = QStringLiteral("%1/lin ft x %2'").arg(money(price), QString::number(feet, 'g', 4));
            return price * feet;
        }
        return 0.0;
    case PriceBasis::PerThousandBoardFeet:
        if (t > 0 && w > 0) {
            const double bfPerFoot = t * w / 12.0;
            const double bf = byFoot ? bfPerFoot : bfPerFoot * feet;
            if (bf <= 0)
                return 0.0;
            if (how)
                *how = QStringLiteral("%1/MBF x %2 bd ft").arg(money(price), QString::number(bf, 'f', 2));
            return price * bf / 1000.0;
        }
        return 0.0;
    }
    return price;
}

// ---------------------------------------------------------------- matching

namespace {

struct Token {
    QString text;
    enum Kind { Word, Number, Size, Length } kind = Word;
    double weight() const { return kind == Word ? 1.0 : kind == Number ? 2.0 : 3.0; }
};

std::vector<Token> tokens(QString s, bool item)
{
    s = s.toLower();
    if (item)
        s.remove(QRegularExpression(QStringLiteral("\\([^)]*\\)")));  // "(8' walls)", "(First floor)"
    s.replace(QChar(0x00D7), QLatin1Char('x'));
    s.replace(QStringLiteral("″"), QStringLiteral("\""));
    s.replace(QStringLiteral("′"), QStringLiteral("'"));
    // "92 5/8" and "92-5/8" are one length; "2 x 4" is "2x4".
    static const QRegularExpression mixed(QStringLiteral("(\\d+)[ -](\\d+/\\d+)"));
    s.replace(mixed, QStringLiteral("\\1-\\2"));
    // "9' x 100'" (a roll, a sheet of mesh) is a size, as a supplier writes it: 9X100.
    static const QRegularExpression feetByFeet(QStringLiteral("(\\d+)'\\s*x\\s*(\\d+)'"));
    s.replace(feetByFeet, QStringLiteral("\\1x\\2"));
    static const QRegularExpression times(QStringLiteral("(\\d)\\s*x\\s*(?=\\d)"));
    s.replace(times, QStringLiteral("\\1x"));
    // "2x4-92-5/8": a size, then a cut length.
    static const QRegularExpression sizeThenCut(QStringLiteral("(\\d+x\\d+)-(\\d+-\\d+/\\d+)"));
    s.replace(sizeThenCut, QStringLiteral("\\1 \\2"));
    static const QRegularExpression feet(QStringLiteral("(\\d+)\\s*(?:'|ft\\b|feet\\b|foot\\b)"));
    s.replace(feet, QStringLiteral("\\1ft "));
    static const QRegularExpression inch(QStringLiteral("(\\d)\\s*(?:\"|in\\b|inch\\b)"));
    s.replace(inch, QStringLiteral("\\1 "));
    static const QRegularExpression split(QStringLiteral("[^a-z0-9/#.\\-]+"));
    static const QSet<QString> stop{QStringLiteral("x"),    QStringLiteral("and"),  QStringLiteral("the"), QStringLiteral("with"),
                                    QStringLiteral("of"),   QStringLiteral("for"),  QStringLiteral("a"),   QStringLiteral("ea"),
                                    QStringLiteral("each"), QStringLiteral("pcs"),  QStringLiteral("pc"),  QStringLiteral("per"),
                                    QStringLiteral("lf"),   QStringLiteral("in"),   QStringLiteral("to"),  QStringLiteral("or"),
                                    QStringLiteral("-")};
    static const std::pair<const char *, const char *> synonyms[] = {
        {"pt", "treated"}, {"pressure", "treated"}, {"ptd", "treated"}, {"gyp", "drywall"}, {"sheetrock", "drywall"},
        {"gypsum", "drywall"}, {"wallboard", "drywall"}, {"shingle", "shingles"}, {"arch", "architectural"}, {"dimensional", "architectural"},
        {"bdl", "bundles"}, {"bundle", "bundles"}, {"sht", "sheet"}, {"sheets", "sheet"}, {"bags", "bag"}, {"plates", "plate"},
        {"studs", "stud"}, {"wrap", "wrap"}, {"tyvek", "wrap"}, {"batt", "batts"}, {"cmpd", "compound"}, {"jt", "joint"},
    };
    static const QRegularExpression sizeRe(QStringLiteral("^(\\d+(?:-?\\d+/\\d+)?|\\d+/\\d+)x(\\d+)(?:x(\\d+)(ft)?)?(?:-(\\d+)(ft)?)?$"));
    static const QRegularExpression numRe(QStringLiteral("^\\d+(?:\\.\\d+)?$|^\\d+-\\d+/\\d+$|^\\d+/\\d+$"));
    std::vector<Token> out;
    for (QString w : s.split(split, Qt::SkipEmptyParts)) {
        while (w.endsWith(QLatin1Char('-')) || w.endsWith(QLatin1Char('.')))
            w.chop(1);
        while (w.startsWith(QLatin1Char('-')))
            w.remove(0, 1);
        if (w.isEmpty() || stop.contains(w))
            continue;
        if (auto m = sizeRe.match(w); m.hasMatch()) {
            const QString a = m.captured(1), b = m.captured(2), c = m.captured(3), d = m.captured(5);
            if (a.contains(QLatin1Char('/')) && !c.isEmpty()) {
                // 1/2x4x8: a thickness and a sheet size
                out.push_back({a, Token::Number});
                out.push_back({b + QLatin1Char('x') + c, Token::Size});
            } else {
                out.push_back({a + QLatin1Char('x') + b, Token::Size});
                const QString len = !c.isEmpty() ? c : d;
                if (!len.isEmpty()) {
                    const int n = len.toInt();
                    out.push_back(n >= 6 && n <= 30 ? Token{len + QStringLiteral("ft"), Token::Length} : Token{len, Token::Number});
                }
            }
            continue;
        }
        if (w.endsWith(QLatin1String("ft")) && numRe.match(w.chopped(2)).hasMatch()) {
            out.push_back({w, Token::Length});
            continue;
        }
        if (numRe.match(w).hasMatch()) {
            out.push_back({w, w.contains(QLatin1Char('-')) ? Token::Length : Token::Number});
            continue;
        }
        for (const auto &[from, to] : synonyms)
            if (w == QLatin1String(from))
                w = QLatin1String(to);
        if (w.size() > 3 && w.endsWith(QLatin1Char('s')) && !w.endsWith(QLatin1String("ss")))
            w.chop(1);
        if (w.size() >= 2 || w.startsWith(QLatin1Char('#')))
            out.push_back({w, Token::Word});
    }
    return out;
}

bool hasKind(const std::vector<Token> &t, Token::Kind k)
{
    return std::any_of(t.begin(), t.end(), [&](const Token &x) { return x.kind == k; });
}

bool shareKind(const std::vector<Token> &a, const std::vector<Token> &b, Token::Kind k)
{
    for (const Token &x : a)
        if (x.kind == k)
            for (const Token &y : b)
                if (y.kind == k && y.text == x.text)
                    return true;
    return false;
}

} // namespace

double priceMatchScore(const QString &supplier, const QString &item)
{
    const std::vector<Token> s = tokens(supplier, false), i = tokens(item, true);
    if (s.empty() || i.empty())
        return 0.0;
    // Sizes and lengths must agree when both say one.
    for (Token::Kind k : {Token::Size, Token::Length})
        if (hasKind(s, k) && hasKind(i, k) && !shareKind(s, i, k))
            return 0.0;
    double have = 0, total = 0;
    QSet<QString> seen;
    for (const Token &t : i) {
        if (seen.contains(t.text))
            continue;
        seen.insert(t.text);
        total += t.weight();
        if (std::any_of(s.begin(), s.end(), [&](const Token &x) { return x.text == t.text; }))
            have += t.weight();
    }
    double score = total > 0 ? have / total : 0.0;
    // Treated and untreated lumber are different items.
    auto treated = [](const std::vector<Token> &t) {
        return std::any_of(t.begin(), t.end(), [](const Token &x) { return x.text == QLatin1String("treated"); });
    };
    if (treated(s) != treated(i))
        score *= 0.5;
    // A size on the item that the row does not have is a poor sign.
    if (hasKind(i, Token::Size) && !hasKind(s, Token::Size))
        score *= 0.5;
    // Rows that say much more than the item are less likely the same thing.
    double extra = 0;
    for (const Token &t : s)
        if (!seen.contains(t.text))
            extra += t.weight();
    score *= total / (total + 0.25 * extra);
    return std::clamp(score, 0.0, 1.0);
}

QString priceSheetKey(const PriceMatch &m)
{
    return m.sku.trimmed().isEmpty() ? m.description.trimmed().toLower() : QStringLiteral("sku:") + m.sku.trimmed().toLower();
}

void setMatchItem(PriceMatch &m, const QString &item, const std::vector<MaterialLine> &items)
{
    m.item = item;
    m.unitPrice = 0;
    m.conversion.clear();
    const auto it = std::find_if(items.begin(), items.end(), [&](const MaterialLine &l) { return l.item == item; });
    if (it == items.end())
        return;
    m.unitPrice = convertPrice(m.sheetPrice, priceBasis(m.unit, m.description), *it, &m.conversion);
}

std::vector<PriceMatch> matchPriceSheet(const PriceSheet &sheet, const PriceColumns &c, const std::vector<MaterialLine> &items,
                                        const std::map<QString, QString> &remembered)
{
    std::vector<PriceMatch> out;
    if (!c.valid())
        return out;
    // Items listed once each (the materials list can repeat a name across categories).
    std::vector<MaterialLine> unique;
    for (const MaterialLine &l : items)
        if (std::none_of(unique.begin(), unique.end(), [&](const MaterialLine &u) { return u.item == l.item; }))
            unique.push_back(l);
    auto cell = [](const QStringList &row, int k) { return k >= 0 && k < row.size() ? row[k].trimmed() : QString(); };
    for (int r = sheet.headerRow + 1; r < int(sheet.rows.size()); ++r) {
        const QStringList &row = sheet.rows[size_t(r)];
        PriceMatch m;
        m.row = r;
        m.description = cell(row, c.description);
        m.sku = cell(row, c.sku);
        m.unit = cell(row, c.unit);
        m.sheetPrice = parsePrice(cell(row, c.price));
        if (m.description.isEmpty() || m.sheetPrice <= 0)
            continue;
        if (auto it = remembered.find(priceSheetKey(m)); it != remembered.end() &&
            std::any_of(unique.begin(), unique.end(), [&](const MaterialLine &l) { return l.item == it->second; })) {
            m.remembered = true;
            m.score = 1.0;
            setMatchItem(m, it->second, unique);
        } else {
            const MaterialLine *best = nullptr;
            for (const MaterialLine &l : unique) {
                const double s = priceMatchScore(m.description, l.item);
                if (s > m.score) {
                    m.score = s;
                    best = &l;
                }
            }
            if (best && m.score >= kPriceMatchThreshold)
                setMatchItem(m, best->item, unique);
        }
        out.push_back(std::move(m));
    }
    // One row per item: the remembered one, else the closest.
    for (PriceMatch &m : out) {
        if (m.item.isEmpty() || m.unitPrice <= 0)
            continue;
        const bool beaten = std::any_of(out.begin(), out.end(), [&](const PriceMatch &o) {
            return &o != &m && o.item == m.item && o.unitPrice > 0 &&
                   (o.remembered > m.remembered || (o.remembered == m.remembered && (o.score > m.score || (o.score == m.score && o.row < m.row))));
        });
        m.use = !beaten;
    }
    return out;
}

std::map<QString, double> matchedPrices(const std::vector<PriceMatch> &matches)
{
    std::map<QString, double> out;
    for (const PriceMatch &m : matches)
        if (m.use && !m.item.isEmpty() && m.unitPrice > 0)
            out[m.item] = std::round(m.unitPrice * 100.0) / 100.0;
    return out;
}

} // namespace hewn
