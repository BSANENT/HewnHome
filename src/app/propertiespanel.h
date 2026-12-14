#pragma once
#include "model.h"

#include <QWidget>
#include <functional>

class Document;
class PlanScene;
class QFormLayout;
class QLineEdit;

// Shows and edits the selected wall, room, door or window in plain language.
// Every change is one undo step.
class PropertiesPanel : public QWidget {
    Q_OBJECT
public:
    PropertiesPanel(Document *doc, PlanScene *scene, QWidget *parent = nullptr);

public slots:
    void scheduleRefresh();

private:
    void refresh();
    void showWall(const hewn::Wall &w);
    // Remodel: new, existing or to be removed.
    void phaseField(hewn::Phase current, bool canRemove, const std::function<void(hewn::Project &, hewn::Phase)> &apply);
    void showRoom(const hewn::Room &r);
    void showOpening(const hewn::Opening &o);
    void showStair(const hewn::Stair &s);
    void showCurve(const hewn::Wall &wall);
    void showFixture(const hewn::Fixture &f);
    void showAnnotation(const hewn::Annotation &annotation);
    void showDeck(const hewn::Deck &deck);
    void showFoundationBeam(const hewn::FoundationBeam &beam);
    void showFloorBeam(const hewn::FloorBeam &beam);
    void showFoundationPost(const hewn::FoundationPost &post);
    void showLandscape(const hewn::LandscapeItem &item);
    void showMessage(const QString &text);
    // More than one thing selected (propertiesmulti.cpp): change them all at once.
    void showMany(const std::vector<hewn::Id> &ids);
    void selectOnlyIds(const std::vector<hewn::Id> &ids);
    QLineEdit *multiLengthField(const QString &label, const std::vector<hewn::Id> &ids,
                                const std::function<double(const hewn::Project &, hewn::Id)> &value, const QString &undoText,
                                const std::function<void(hewn::Project &, hewn::Id, double)> &apply, double minimum = 1.0);

    // A text box for a length. `apply` changes the model; it is wrapped in an undo step.
    QLineEdit *lengthField(const QString &label, double mm, const QString &undoText,
                           std::function<void(hewn::Project &, double)> apply, double minimum = 1.0);
    void edit(const QString &undoText, const std::function<void(hewn::Project &)> &change);

    Document *m_doc;
    PlanScene *m_scene;
    QWidget *m_form = nullptr;
    QFormLayout *m_layout = nullptr;
    bool m_refreshQueued = false;
};
