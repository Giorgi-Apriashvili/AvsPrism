#pragma once

#include "scripting/CliToolRunner.h"
#include "scripting/LuaMacroHost.h"

#include <QWidget>

#include <functional>

class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

namespace avsprism::ui {

class MacroPanel final : public QWidget {
    Q_OBJECT

public:
    using CliVarsProvider = std::function<scripting::CliToolVariables()>;

    explicit MacroPanel(QWidget* parent = nullptr);
    ~MacroPanel() override;

    void setMacroCallbacks(scripting::MacroHostCallbacks callbacks) {
        macro_callbacks_ = std::move(callbacks);
    }
    void setCliVariablesProvider(CliVarsProvider provider) {
        cli_vars_provider_ = std::move(provider);
    }
    void cancelCliTool() { cli_runner_.cancel(); }

signals:
    void cliToolBusyChanged(bool running, const QString& label);

private:
    void runCurrentMacro();
    void runCurrentCliTool();

    scripting::LuaMacroHost lua_host_;
    scripting::MacroHostCallbacks macro_callbacks_;
    scripting::CliToolRunner cli_runner_;
    CliVarsProvider cli_vars_provider_;

    QComboBox* macro_presets_ = nullptr;
    QPlainTextEdit* macro_editor_ = nullptr;
    QPlainTextEdit* macro_output_ = nullptr;

    QComboBox* cli_presets_ = nullptr;
    QLineEdit* cli_command_ = nullptr;
    QPushButton* cli_run_btn_ = nullptr;
    QPushButton* cli_stop_btn_ = nullptr;
    QPlainTextEdit* cli_output_ = nullptr;
};

}  // namespace avsprism::ui
