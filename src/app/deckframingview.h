#pragma once
// The deck framing plan (deckplan.h): ledger, rim, joists, blocking, beams,
// posts on footings, stairs and guards of one deck, dimensioned, with its
// framing notes; one sheet per deck in the plan set, and the deck builder
// dialog that edits a deck with that plan as a live preview.
#include "deckplan.h"
#include "units.h"

#include <QDialog>
#include <QRectF>
#include <QWidget>

class Document;
class QPainter;

// The plan's extent in model mm (x right, y up): the deck, its stairs, landings, footings and a strip of the house.
QRectF deckFramingBounds(const hewn::Deck &deck, const hewn::DeckPlan &plan);
// Size of the drawing at k points per mm, dimensions included.
QSizeF deckFramingSize(const hewn::Deck &deck, const hewn::DeckPlan &plan, double k);
// Draws the plan with its top-left corner at `topLeft`.
void paintDeckFraming(QPainter &painter, QPointF topLeft, const hewn::Project &project, const hewn::Deck &deck,
                      const hewn::DeckPlan &plan, double k);

// One plan set sheet: the framing plan at a standard scale, the schedule and the notes.
void paintDeckFramingSheet(QPainter &painter, const QRectF &printable, const hewn::Project &project, const hewn::Deck &deck,
                           const QString &title, const QString &sheet);

// The deck builder: joists, beams, posts, boards, railing and stairs of one deck,
// with the framing plan updating as they change. OK applies them as one undo step.
class DeckBuilderDialog : public QDialog {
    Q_OBJECT
public:
    DeckBuilderDialog(Document *doc, hewn::Id deck, QWidget *parent = nullptr);
    void accept() override;

private:
    void changed();
    void rebuildStairs();
    hewn::Deck &deck();

    Document *m_doc;
    hewn::Id m_id;
    hewn::Project m_work;
    hewn::Deck m_deck;
    QWidget *m_preview = nullptr;
    class QLabel *m_summary = nullptr;
    class QLabel *m_problems = nullptr;
    class QVBoxLayout *m_stairBox = nullptr;
};
