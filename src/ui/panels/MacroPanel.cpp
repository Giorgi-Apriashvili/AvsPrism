#include "ui/panels/MacroPanel.h"
#include "ui/ThemeManager.h"

#include <QComboBox>
#include <QFont>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace avsprism::ui {

namespace {

struct BuiltinMacro {
    const char* name;
    const char* code;
};

constexpr BuiltinMacro kBuiltinMacros[] = {
    {"Inspect Clip & Frame Properties",
     "local ci = avsp.get_clip_info()\n"
     "if not ci then print('No active clip') return end\n"
     "print(string.format('Clip: %dx%d %s @ %.3f fps (%d frames)',\n"
     "    ci.width, ci.height, ci.format, ci.fps, ci.num_frames))\n"
     "print('Frame:', avsp.get_frame(), 'Matrix:', avsp.get_frame_prop('_Matrix'),\n"
     "      'Range:', avsp.get_frame_prop('_ColorRange'), 'Transfer:', avsp.get_frame_prop('_Transfer'))\n"},
    {"Append Prefetch(4) if Missing",
     "local txt = avsp.get_text()\n"
     "if not txt:lower():find('prefetch') then\n"
     "    avsp.set_text(txt .. '\\nPrefetch(4)\\n')\n"
     "    avsp.reload()\n"
     "    print('Appended Prefetch(4) and reloaded clip.')\n"
     "else\n"
     "    print('Prefetch already present in script.')\n"
     "end\n"},
    {"Bookmark Every 10 Seconds",
     "local ci = avsp.get_clip_info()\n"
     "if not ci or ci.fps <= 0 then print('No clip') return end\n"
     "local step = math.max(1, math.floor(ci.fps * 10 + 0.5))\n"
     "local count = 0\n"
     "for f = 0, ci.num_frames - 1, step do\n"
     "    avsp.toggle_bookmark(f, string.format('Mark %d', count + 1))\n"
     "    count = count + 1\n"
     "end\n"
     "print('Toggled', count, 'bookmarks.')\n"},
};

}  // namespace

MacroPanel::MacroPanel(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    auto* tabs = new QTabWidget(this);
    root->addWidget(tabs);

    // --- Tab 1: Lua 5.4 Macros ---
    auto* lua_tab = new QWidget(this);
    auto* lua_lay = new QVBoxLayout(lua_tab);
    lua_lay->setContentsMargins(6, 6, 6, 6);
    lua_lay->setSpacing(6);

    auto* lua_bar = new QHBoxLayout();
    macro_presets_ = new QComboBox(lua_tab);
    for (const auto& m : kBuiltinMacros) {
        macro_presets_->addItem(QString::fromUtf8(m.name));
    }
    auto* run_macro_btn = new QPushButton(QStringLiteral("Run"), lua_tab);
    run_macro_btn->setProperty("accent", true);
    run_macro_btn->setProperty("compact", true);
    run_macro_btn->setToolTip(QStringLiteral("Run Lua 5.4 Macro"));
    lua_bar->addWidget(macro_presets_, 1);
    lua_bar->addWidget(run_macro_btn);
    lua_lay->addLayout(lua_bar);

    macro_editor_ = new QPlainTextEdit(lua_tab);
    macro_editor_->setFont(ThemeManager::makeMonoFont(9.0));
    macro_editor_->setPlainText(QString::fromUtf8(kBuiltinMacros[0].code));
    lua_lay->addWidget(macro_editor_, 2);

    macro_output_ = new QPlainTextEdit(lua_tab);
    macro_output_->setReadOnly(true);
    macro_output_->setFont(ThemeManager::makeMonoFont(9.0));
    macro_output_->setMaximumHeight(110);
    macro_output_->setPlaceholderText(QStringLiteral("Lua macro output..."));
    lua_lay->addWidget(macro_output_, 1);

    connect(macro_presets_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx >= 0 && idx < static_cast<int>(std::size(kBuiltinMacros))) {
            macro_editor_->setPlainText(QString::fromUtf8(kBuiltinMacros[idx].code));
        }
    });
    connect(run_macro_btn, &QPushButton::clicked, this, &MacroPanel::runCurrentMacro);
    tabs->addTab(lua_tab, QStringLiteral("Lua 5.4 Macros"));

    // --- Tab 2: CLI Encoder / Tool Runner ---
    auto* cli_tab = new QWidget(this);
    auto* cli_lay = new QVBoxLayout(cli_tab);
    cli_lay->setContentsMargins(6, 6, 6, 6);
    cli_lay->setSpacing(6);

    auto* cli_bar = new QHBoxLayout();
    cli_presets_ = new QComboBox(cli_tab);
    const auto presets = scripting::defaultCliToolPresets();
    for (const auto& p : presets) {
        cli_presets_->addItem(QString::fromStdString(p.name),
                              QString::fromStdString(p.command_template));
    }
    cli_run_btn_ = new QPushButton(QStringLiteral("Run"), cli_tab);
    cli_run_btn_->setProperty("accent", true);
    cli_run_btn_->setProperty("compact", true);
    cli_stop_btn_ = new QPushButton(QStringLiteral("Stop"), cli_tab);
    cli_stop_btn_->setProperty("compact", true);
    cli_stop_btn_->setEnabled(false);
    cli_bar->addWidget(cli_presets_, 1);
    cli_bar->addWidget(cli_run_btn_);
    cli_bar->addWidget(cli_stop_btn_);
    cli_lay->addLayout(cli_bar);

    cli_command_ = new QLineEdit(cli_tab);
    cli_command_->setFont(ThemeManager::makeMonoFont(9.0));
    if (!presets.empty()) {
        cli_command_->setText(QString::fromStdString(presets[0].command_template));
    }
    cli_lay->addWidget(cli_command_);

    cli_output_ = new QPlainTextEdit(cli_tab);
    cli_output_->setReadOnly(true);
    cli_output_->setFont(ThemeManager::makeMonoFont(9.0));
    cli_output_->setPlaceholderText(QStringLiteral("Encoder stdout / stderr log..."));
    cli_lay->addWidget(cli_output_, 1);

    connect(cli_presets_, &QComboBox::currentIndexChanged, this, [this](int) {
        cli_command_->setText(cli_presets_->currentData().toString());
    });
    connect(cli_run_btn_, &QPushButton::clicked, this, &MacroPanel::runCurrentCliTool);
    connect(cli_stop_btn_, &QPushButton::clicked, this, [this]() { cli_runner_.cancel(); });
    tabs->addTab(cli_tab, QStringLiteral("CLI Encoder"));
}

MacroPanel::~MacroPanel() {
    cli_runner_.cancel();
    cli_runner_.wait();
}

void MacroPanel::runCurrentMacro() {
    const QByteArray u8 = macro_editor_->toPlainText().toUtf8();
    const auto res = lua_host_.runMacro(
        std::string_view(u8.constData(), static_cast<std::size_t>(u8.size())), macro_callbacks_);
    QString out = QString::fromUtf8(res.output_log);
    if (!res.success) {
        if (!out.isEmpty() && !out.endsWith(QLatin1Char('\n'))) {
            out += QLatin1Char('\n');
        }
        out += QStringLiteral("[Error] %1").arg(QString::fromUtf8(res.error_message));
    } else if (out.isEmpty()) {
        out = QStringLiteral("[OK] Macro finished.");
    }
    macro_output_->setPlainText(out);
}

void MacroPanel::runCurrentCliTool() {
    scripting::CliToolVariables vars;
    if (cli_vars_provider_) {
        vars = cli_vars_provider_();
    }
    if (vars.script_path.empty()) {
        cli_output_->setPlainText(
            QStringLiteral("Save the active script to disk before launching an external encoder."));
        return;
    }

    const QByteArray tmpl = cli_command_->text().toUtf8();
    const std::string cmd = scripting::expandCliCommandTemplate(
        std::string_view(tmpl.constData(), static_cast<std::size_t>(tmpl.size())), vars);

    cli_output_->setPlainText(QStringLiteral("> %1\n\n").arg(QString::fromUtf8(cmd)));
    cli_run_btn_->setEnabled(false);
    cli_stop_btn_->setEnabled(true);
    emit cliToolBusyChanged(true, QStringLiteral("Running %1...").arg(cli_presets_->currentText()));

    auto start_res = cli_runner_.start(
        cmd, vars.script_path.parent_path(),
        [this](std::string_view chunk) {
            QString text = QString::fromUtf8(chunk.data(), static_cast<qsizetype>(chunk.size()));
            QMetaObject::invokeMethod(
                this, [this, text = std::move(text)]() { cli_output_->insertPlainText(text); },
                Qt::QueuedConnection);
        },
        [this](int exit_code, bool cancelled) {
            QMetaObject::invokeMethod(
                this,
                [this, exit_code, cancelled]() {
                    cli_run_btn_->setEnabled(true);
                    cli_stop_btn_->setEnabled(false);
                    emit cliToolBusyChanged(false, QString());
                    cli_output_->appendPlainText(
                        cancelled ? QStringLiteral("\n[Cancelled]")
                                  : QStringLiteral("\n[Exited with code %1]").arg(exit_code));
                },
                Qt::QueuedConnection);
        });

    if (!start_res.has_value()) {
        cli_run_btn_->setEnabled(true);
        cli_stop_btn_->setEnabled(false);
        emit cliToolBusyChanged(false, QString());
        cli_output_->appendPlainText(
            QStringLiteral("[Failed] %1").arg(QString::fromUtf8(start_res.error())));
    }
}

}  // namespace avsprism::ui
