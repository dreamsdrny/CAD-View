#pragma once
#include "AiClient.h"
#include <QWidget>
#include <functional>

class QComboBox;class QLineEdit;class QTextEdit;class QPushButton;
namespace cad::ai {
// Dockable multi-provider AI assistant. Emits commandRequested for tool calls; the
// host (MainWindow) decides how to preview / confirm / execute them, keeping the AI
// layer free of UI-command coupling.
class AiAssistant : public QWidget {
    Q_OBJECT
public:
    explicit AiAssistant(QWidget* parent=nullptr);
    void setContextProvider(std::function<QString()> fn){context_=std::move(fn);}
    void setCommandExecutor(std::function<void(const QString&)> fn){exec_=std::move(fn);}
signals:
    void commandRequested(QString command);
private:
    void send();
    void loadSettings();void saveSettings();
    QComboBox* provider_=nullptr;QLineEdit* model_=nullptr;QLineEdit* key_=nullptr;QLineEdit* base_=nullptr;
    QTextEdit* transcript_=nullptr;QLineEdit* input_=nullptr;QPushButton* send_=nullptr;
    AiClient client_;
    std::function<QString()> context_;
    std::function<void(const QString&)> exec_;
};
}