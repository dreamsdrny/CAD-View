#pragma once
#include "SearchController.h"
#include "engineering/PanelModePlanner.h"
#include <QWidget>
#include <QVector>

class QTableWidget;class QPushButton;class QLabel;
namespace cad::ui {
// Refactor item 1: the 排版方案比较 page as an independent widget. Owns the result
// table, the fast/heavy SearchControllers and candidate storage; the dialog only
// coordinates (pre-checks, preview rendering, applying to SET).
class ModeComparisonSection : public QWidget {
    Q_OBJECT
public:
    explicit ModeComparisonSection(QWidget* parent=nullptr);
    void start(const Entity& source,const engineering::panel::Options& process,const engineering::fpc::Material& material,
               const engineering::panel::NestSettings& settings,engineering::panel::LayoutStrategy selected,bool portfolio);
    void invalidate();
    void cancel();
    void wait();
    bool busy()const;
    void setMaterialSummary(const QString& text);
    QVector<engineering::panel::ModeCandidate> candidates()const{return candidates_;}
signals:
    void status(QString text);
    void busyChanged(bool busy);
    void settingsRequested();
    void previewRequested(engineering::panel::ModeCandidate candidate);
    void applyRequested(engineering::panel::ModeCandidate candidate);
private:
    void populate();
    void launchHeavy();
    QTableWidget* table_=nullptr;
    QPushButton* apply_=nullptr;
    QLabel* summary_=nullptr;
    QPushButton* settingsBtn_=nullptr;
    SearchController<engineering::panel::ModeComparison> fast_,heavy_;
    QVector<engineering::panel::ModeCandidate> candidates_;
    Entity source_;engineering::panel::Options process_;engineering::fpc::Material material_;
    engineering::panel::NestSettings nestSettings_;bool portfolio_=false;bool heavyPending_=false;
};
}