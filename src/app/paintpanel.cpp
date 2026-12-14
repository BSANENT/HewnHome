#include "paintpanel.h"

#include "catalog.h"
#include "finishes.h"
#include "icons.h"
#include "theme.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QColorDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpressionValidator>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

using namespace hewn;

namespace {

constexpr int kColumns = 8;
constexpr int kMaxRecent = 16;

QColor qcolour(unsigned rgb) { return QColor(int((rgb >> 16) & 0xff), int((rgb >> 8) & 0xff), int(rgb & 0xff)); }
QString hexOf(unsigned rgb) { return QStringLiteral("#%1").arg(rgb & 0xffffff, 6, 16, QLatin1Char('0')); }

// One colour chip. Ringed in the accent colour when it is the colour in use.
class Swatch : public QAbstractButton {
public:
    Swatch(unsigned rgb, const QString &name, QWidget *parent) : QAbstractButton(parent), m_rgb(rgb), m_name(name)
    {
        setFixedSize(26, 26);
        setCursor(Qt::PointingHandCursor);
        setToolTip(QStringLiteral("%1  %2").arg(name, hexOf(rgb)));
        setAccessibleName(name);
        setProperty("colourName", name);
        setProperty("rgb", rgb);
    }
    unsigned rgb() const { return m_rgb; }
    const QString &name() const { return m_name; }
    void setCurrent(bool on)
    {
        if (on != m_current) {
            m_current = on;
            update();
        }
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(3, 3, -3, -3);
        p.setPen(QPen(QColor(0, 0, 0, 110), 1));
        p.setBrush(qcolour(m_rgb));
        p.drawRoundedRect(r, 4, 4);
        if (m_current || underMouse()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(m_current ? theme().accent : theme().mutedText, m_current ? 2.2 : 1.4));
            p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 6, 6);
        }
    }
    void enterEvent(QEnterEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }

private:
    unsigned m_rgb;
    QString m_name;
    bool m_current = false;
};

// The big chip at the top: the colour in use, or a dashed empty chip.
class Chip : public QWidget {
public:
    explicit Chip(QWidget *parent) : QWidget(parent) { setFixedSize(46, 46); }
    void setColour(std::optional<unsigned> rgb)
    {
        m_rgb = rgb;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
        if (m_rgb) {
            p.setPen(QPen(theme().borderStrong, 1));
            p.setBrush(qcolour(*m_rgb));
        } else {
            p.setPen(QPen(theme().mutedText, 1.2, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
        }
        p.drawRoundedRect(r, 8, 8);
    }

private:
    std::optional<unsigned> m_rgb;
};

QLabel *sectionTitle(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text.toUpper(), parent);
    QFont f = l->font();
    f.setPointSizeF(f.pointSizeF() * 0.82);
    f.setBold(true);
    f.setLetterSpacing(QFont::PercentageSpacing, 108);
    l->setFont(f);
    l->setStyleSheet(QStringLiteral("color: %1; padding-top: 6px;").arg(theme().mutedText.name()));
    return l;
}

} // namespace

PaintPanel::PaintPanel(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("paintPanel"));
    for (const QVariant &v : QSettings().value(QStringLiteral("paint/recent")).toList())
        m_recent.push_back(v.toUInt());

    auto *column = new QVBoxLayout(this);
    column->setContentsMargins(8, 8, 8, 8);
    column->setSpacing(6);

    // The colour in use: chip, name and hex.
    auto *header = new QHBoxLayout;
    header->setSpacing(10);
    auto *chip = new Chip(this);
    m_chip = chip;
    header->addWidget(chip);
    auto *nameColumn = new QVBoxLayout;
    nameColumn->setSpacing(2);
    m_name = new QLabel(this);
    m_name->setObjectName(QStringLiteral("paintColourName"));
    QFont bold = m_name->font();
    bold.setBold(true);
    bold.setPointSizeF(bold.pointSizeF() * 1.08);
    m_name->setFont(bold);
    nameColumn->addWidget(m_name);
    m_hex = new QLineEdit(this);
    m_hex->setObjectName(QStringLiteral("paintHex"));
    m_hex->setPlaceholderText(QStringLiteral("#rrggbb"));
    m_hex->setMaximumWidth(96);
    m_hex->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("#?[0-9a-fA-F]{0,6}")), m_hex));
    m_hex->setToolTip(tr("Type a colour code, like #2f3e55, and press Return"));
    nameColumn->addWidget(m_hex);
    header->addLayout(nameColumn, 1);
    column->addLayout(header);

    // Paint, eyedropper and the full colour wheel.
    auto *tools = new QHBoxLayout;
    tools->setSpacing(4);
    m_paint = new QToolButton(this);
    m_paint->setObjectName(QStringLiteral("paintToggle"));
    m_paint->setText(tr("Paint"));
    m_paint->setIcon(toolIcon(QStringLiteral("finishes")));
    m_paint->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_paint->setCheckable(true);
    m_paint->setToolTip(tr("Click siding, trim, the roof, a wall or a floor in 3D or on an elevation to paint it. Esc stops."));
    tools->addWidget(m_paint);
    m_dropper = new QToolButton(this);
    m_dropper->setObjectName(QStringLiteral("paintEyedropper"));
    m_dropper->setText(tr("Pick up"));
    m_dropper->setIcon(toolIcon(QStringLiteral("eyedropper")));
    m_dropper->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_dropper->setToolTip(tr("Eyedropper: click anything in 3D to use its colour"));
    tools->addWidget(m_dropper);
    auto *more = new QToolButton(this);
    more->setObjectName(QStringLiteral("paintMore"));
    more->setText(tr("More colours…"));
    more->setToolTip(tr("Any colour: a colour wheel, RGB and HSV, or a screen picker"));
    tools->addWidget(more);
    tools->addStretch(1);
    column->addLayout(tools);

    m_wholeRoom = new QCheckBox(tr("Inside walls: paint the whole room"), this);
    m_wholeRoom->setObjectName(QStringLiteral("paintWholeRoom"));
    m_wholeRoom->setToolTip(tr("On: a click on an inside wall paints every wall of that room. "
                               "Off: just the wall you click, for an accent wall."));
    m_wholeRoom->setChecked(QSettings().value(QStringLiteral("paint/wholeRoom"), true).toBool());
    column->addWidget(m_wholeRoom);

    m_filter = new QLineEdit(this);
    m_filter->setObjectName(QStringLiteral("paintFilter"));
    m_filter->setPlaceholderText(tr("Find a colour (navy, sage, white…)"));
    m_filter->setClearButtonEnabled(true);
    column->addWidget(m_filter);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_sections = new QWidget(scroll);
    m_sectionsLayout = new QVBoxLayout(m_sections);
    m_sectionsLayout->setContentsMargins(0, 0, 0, 0);
    m_sectionsLayout->setSpacing(2);
    scroll->setWidget(m_sections);
    column->addWidget(scroll, 1);

    auto *hint = new QLabel(tr("Pick a colour, then click the house. Right-click a part in 3D for more choices. "
                               "Screen colours are close matches; check a real sample before ordering."),
                            this);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: %1;").arg(theme().mutedText.name()));
    column->addWidget(hint);

    setMinimumWidth(kColumns * 28 + 24);

    connect(m_paint, &QToolButton::toggled, this, &PaintPanel::paintToggled);
    connect(m_dropper, &QToolButton::clicked, this, &PaintPanel::eyedropperRequested);
    connect(more, &QToolButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_colour ? qcolour(*m_colour) : QColor(Qt::white), this, tr("Pick a colour"));
        if (c.isValid())
            emit colourPicked(unsigned(c.rgb() & 0xffffff));
    });
    connect(m_hex, &QLineEdit::returnPressed, this, [this] {
        QString t = m_hex->text().trimmed();
        if (!t.startsWith(QLatin1Char('#')))
            t.prepend(QLatin1Char('#'));
        if (t.size() != 7)
            return;
        bool ok = false;
        const unsigned rgb = t.mid(1).toUInt(&ok, 16);
        if (ok)
            emit colourPicked(rgb);
    });
    connect(m_wholeRoom, &QCheckBox::toggled, this,
            [](bool on) { QSettings().setValue(QStringLiteral("paint/wholeRoom"), on); });
    connect(m_filter, &QLineEdit::textChanged, this, &PaintPanel::applyFilter);

    rebuild();
    updateHeader();
}

QString PaintPanel::colourName(unsigned rgb, const ExteriorFinish *finish)
{
    if (finish) {
        for (const QString &id : {finish->sidingProduct, finish->roofProduct})
            if (const CatalogProduct *p = catalogProduct(id); p && !productColorName(p, rgb).isEmpty())
                return productColorName(p, rgb);
    }
    const QString known = knownColorName(rgb);
    if (!known.isEmpty())
        return known;
    for (const CatalogProduct &p : catalogProducts())
        for (const CatalogColor &c : p.colors)
            if (c.rgb == rgb)
                return c.name;
    return tr("Custom colour");
}

void PaintPanel::setColour(std::optional<unsigned> rgb)
{
    m_colour = rgb;
    updateHeader();
}

void PaintPanel::setFinish(const ExteriorFinish &finish)
{
    const bool same = finish.sidingColor == m_finish.sidingColor && finish.trimColor == m_finish.trimColor &&
                      finish.roofColor == m_finish.roofColor && finish.partColors == m_finish.partColors &&
                      finish.sidingProduct == m_finish.sidingProduct && finish.roofProduct == m_finish.roofProduct &&
                      !m_built.empty();
    m_finish = finish;
    if (!same) {
        rebuild();
        updateHeader();
    }
}

void PaintPanel::setPainting(bool on)
{
    QSignalBlocker block(m_paint);
    m_paint->setChecked(on);
}

bool PaintPanel::wholeRoom() const { return m_wholeRoom->isChecked(); }

void PaintPanel::setShowRoomChoice(bool show) { m_wholeRoom->setVisible(show); }

void PaintPanel::addRecent(unsigned rgb)
{
    if (!m_recent.empty() && m_recent.front() == rgb)
        return;
    std::erase(m_recent, rgb);
    m_recent.insert(m_recent.begin(), rgb);
    if (m_recent.size() > size_t(kMaxRecent))
        m_recent.resize(size_t(kMaxRecent));
    QVariantList saved;
    for (unsigned c : m_recent)
        saved << c;
    QSettings().setValue(QStringLiteral("paint/recent"), saved);
    rebuild();
    updateHeader();
}

void PaintPanel::updateHeader()
{
    static_cast<Chip *>(m_chip)->setColour(m_colour);
    if (m_colour) {
        m_name->setText(colourName(*m_colour, &m_finish));
        if (!m_hex->hasFocus())
            m_hex->setText(hexOf(*m_colour));
    } else {
        m_name->setText(tr("Pick a colour"));
        m_hex->clear();
    }
    for (const Section &s : m_built)
        for (QWidget *w : s.swatches)
            static_cast<Swatch *>(w)->setCurrent(m_colour && static_cast<Swatch *>(w)->rgb() == *m_colour);
}

void PaintPanel::addSection(const QString &title, const std::vector<std::pair<QString, unsigned>> &colours)
{
    if (colours.empty())
        return;
    Section s;
    s.title = sectionTitle(title, m_sections);
    s.grid = new QWidget(m_sections);
    auto *grid = new QGridLayout(s.grid);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(2);
    grid->setVerticalSpacing(2);
    grid->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    for (const auto &[name, rgb] : colours) {
        auto *sw = new Swatch(rgb, name, s.grid);
        const unsigned c = rgb;
        connect(sw, &QAbstractButton::clicked, this, [this, c] { emit colourPicked(c); });
        s.swatches.push_back(sw);
    }
    m_sectionsLayout->addWidget(s.title);
    m_sectionsLayout->addWidget(s.grid);
    m_built.push_back(s);
}

void PaintPanel::rebuild()
{
    for (const Section &s : m_built) {
        delete s.title;
        delete s.grid;
    }
    m_built.clear();
    while (QLayoutItem *item = m_sectionsLayout->takeAt(0))
        delete item;

    using List = std::vector<std::pair<QString, unsigned>>;
    List recent;
    for (unsigned c : m_recent)
        recent.push_back({colourName(c, &m_finish), c});
    addSection(tr("Recent"), recent);

    // What the house wears now, so a colour can be carried from one part to another.
    List house;
    auto addHouse = [&](const QString &part, unsigned rgb) {
        for (const auto &h : house)
            if (h.second == rgb)
                return;
        house.push_back({QStringLiteral("%1: %2").arg(part, colourName(rgb, &m_finish)), rgb});
    };
    addHouse(tr("Siding"), m_finish.sidingColor);
    addHouse(tr("Trim"), m_finish.trimColor ? m_finish.trimColor : m_finish.sidingColor);
    addHouse(tr("Roof"), m_finish.roofColor);
    for (const auto &[key, rgb] : m_finish.partColors)
        addHouse(key.left(1).toUpper() + key.mid(1), rgb);
    addSection(tr("In this house"), house);

    auto fromProduct = [&](const QString &id, const std::vector<ColorChoice> &generic, QString *title) {
        List out;
        if (const CatalogProduct *p = catalogProduct(id); p && !p->colors.empty()) {
            *title = p->displayName();
            for (const CatalogColor &c : p->colors)
                out.push_back({c.name, c.rgb});
        } else {
            for (const ColorChoice &c : generic)
                if (c.rgb)
                    out.push_back({c.name, c.rgb});
        }
        return out;
    };
    QString sidingTitle = tr("Siding"), roofTitle = tr("Roofing");
    const List siding = fromProduct(m_finish.sidingProduct, sidingColors(), &sidingTitle);
    if (sidingTitle != tr("Siding"))
        sidingTitle = tr("Siding: %1").arg(sidingTitle);
    addSection(sidingTitle, siding);
    List trim;
    for (const ColorChoice &c : trimColors())
        if (c.rgb)
            trim.push_back({c.name, c.rgb});
    addSection(tr("Trim"), trim);
    const List roof = fromProduct(m_finish.roofProduct, roofColors(), &roofTitle);
    if (roofTitle != tr("Roofing"))
        roofTitle = tr("Roofing: %1").arg(roofTitle);
    addSection(roofTitle, roof);
    List walls;
    for (const ColorChoice &c : wallPaintColors())
        walls.push_back({c.name, c.rgb});
    addSection(tr("Inside walls"), walls);
    for (const ColorFamily &f : paintFamilies()) {
        List l;
        for (const ColorChoice &c : f.colors)
            l.push_back({c.name, c.rgb});
        addSection(f.name, l);
    }
    m_sectionsLayout->addStretch(1);
    applyFilter();
}

void PaintPanel::applyFilter()
{
    const QString text = m_filter->text().trimmed();
    for (const Section &s : m_built) {
        auto *grid = static_cast<QGridLayout *>(s.grid->layout());
        while (grid->count())
            grid->takeAt(0);
        int n = 0;
        for (QWidget *w : s.swatches) {
            const auto *sw = static_cast<Swatch *>(w);
            const bool show = text.isEmpty() || sw->name().contains(text, Qt::CaseInsensitive) ||
                              hexOf(sw->rgb()).contains(text, Qt::CaseInsensitive) ||
                              s.title->text().contains(text, Qt::CaseInsensitive);
            w->setVisible(show);
            if (show) {
                grid->addWidget(w, n / kColumns, n % kColumns);
                ++n;
            }
        }
        s.title->setVisible(n > 0);
        s.grid->setVisible(n > 0);
    }
}
