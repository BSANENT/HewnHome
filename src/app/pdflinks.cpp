#include "pdflinks.h"

#include <QPainter>
#include <QRegularExpression>

namespace pdflinks {

namespace {
struct State {
    bool on = false;
    int page = 0;
    std::vector<Link> links;
};
State &state()
{
    static State s;
    return s;
}
} // namespace

void start()
{
    state() = State{};
    state().on = true;
}

void setPage(int page) { state().page = page; }

bool active() { return state().on; }

void add(const QPainter &painter, const QRectF &rect, const QString &sheet)
{
    if (!state().on || sheet.isEmpty() || rect.isEmpty())
        return;
    state().links.push_back({state().page, painter.deviceTransform().mapRect(rect), sheet});
}

std::vector<Link> finish()
{
    std::vector<Link> out = std::move(state().links);
    state() = State{};
    return out;
}

QString sheetInCallout(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("\\bsee\\s+[\\w.]+/([A-Z]{1,3}-?\\d+[a-z]?)"), QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(text);
    return m.hasMatch() ? m.captured(1) : QString();
}

} // namespace pdflinks
