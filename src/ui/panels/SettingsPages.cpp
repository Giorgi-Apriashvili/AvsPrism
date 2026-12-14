#include "ui/panels/SettingsDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>

namespace avsprism::ui {

namespace {

QWidget* wrapScrollPage(QWidget* parent, QVBoxLayout*& out_layout) {
    auto* scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* inner = new QWidget(scroll);
    out_layout = new QVBoxLayout(inner);
    out_layout->setContentsMargins(24, 14, 24, 16);
    out_layout->setSpacing(6);
    scroll->setWidget(inner);
    return scroll;
}

void addSection(QVBoxLayout* lay, const QString& title, QWidget* parent) {
    auto* lbl = new QLabel(title.toUpper(), parent);
    lbl->setProperty("role", "section");
    lbl->setContentsMargins(0, lay->count() > 0 ? 10 : 0, 0, 2);
    lay->addWidget(lbl);
}

QFormLayout* addForm(QVBoxLayout* lay) {
    auto* form = new QFormLayout();
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(6);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    lay->addLayout(form);
    return form;
}

void addAlignedRow(QFormLayout* form, const QString& label_text, QWidget* field, QWidget* parent) {
    auto* lbl = new QLabel(label_text, parent);
    lbl->setMinimumWidth(198);
    field->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    form->addRow(lbl, field);
}

}  // namespace

QWidget* SettingsDialog::buildAutocompletePage() {
    QVBoxLayout* lay = nullptr;
    QWidget* page = wrapScrollPage(this, lay);

    addSection(lay, QStringLiteral("IntelliSense & Calltips"), page);
    ac_enabled_ =
        new QCheckBox(QStringLiteral("Enable automatic completion popup while typing"), page);
    lay->addWidget(ac_enabled_);

    auto* form = addForm(lay);
    ac_min_chars_ = new QSpinBox(page);
    ac_min_chars_->setRange(1, 6);
    addAlignedRow(form, QStringLiteral("Minimum prefix length:"), ac_min_chars_, page);

    ac_calltips_ = new QCheckBox(QStringLiteral("Show parameter signature calltips"), page);
    ac_insert_parens_ =
        new QCheckBox(QStringLiteral("Insert parentheses () after function completions"), page);
    ac_accept_tab_ = new QCheckBox(QStringLiteral("Accept highlighted completion with Tab"), page);
    ac_accept_enter_ =
        new QCheckBox(QStringLiteral("Accept highlighted completion with Enter"), page);
    lay->addWidget(ac_calltips_);
    lay->addWidget(ac_insert_parens_);
    lay->addWidget(ac_accept_tab_);
    lay->addWidget(ac_accept_enter_);
    lay->addStretch(1);
    return page;
}

QWidget* SettingsDialog::buildSlidersPage() {
    QVBoxLayout* lay = nullptr;
    QWidget* page = wrapScrollPage(this, lay);

    addSection(lay, QStringLiteral("AvsPmod User Sliders"), page);
    sl_drag_update_ =
        new QCheckBox(QStringLiteral("Update video preview while dragging sliders"), page);
    lay->addWidget(sl_drag_update_);

    auto* form = addForm(lay);
    sl_debounce_ms_ = new QSpinBox(page);
    sl_debounce_ms_->setRange(0, 1000);
    sl_debounce_ms_->setSingleStep(10);
    sl_debounce_ms_->setSuffix(QStringLiteral(" ms"));
    addAlignedRow(form, QStringLiteral("Compile debounce delay:"), sl_debounce_ms_, page);

    sl_auto_open_ = new QCheckBox(
        QStringLiteral("Automatically open Sliders drawer when a script contains slider tags"),
        page);
    lay->addWidget(sl_auto_open_);
    lay->addStretch(1);
    return page;
}

QWidget* SettingsDialog::buildPathsPage() {
    QVBoxLayout* lay = nullptr;
    QWidget* page = wrapScrollPage(this, lay);

    addSection(lay, QStringLiteral("AviSynth+ & Plugins"), page);
    auto makeBrowseRow = [&](QLineEdit*& edit, const QString& placeholder, bool is_dir,
                             const QString& filter) {
        auto* row_w = new QWidget(page);
        auto* row = new QHBoxLayout(row_w);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(6);
        edit = new QLineEdit(row_w);
        edit->setPlaceholderText(placeholder);
        edit->setClearButtonEnabled(true);
        auto* btn = new QPushButton(QStringLiteral("Browse..."), row_w);
        connect(btn, &QPushButton::clicked, this, [this, edit, is_dir, filter]() {
            const QString chosen =
                is_dir ? QFileDialog::getExistingDirectory(this, QStringLiteral("Select Folder"),
                                                           edit->text())
                       : QFileDialog::getOpenFileName(this, QStringLiteral("Select File"),
                                                      edit->text(), filter);
            if (!chosen.isEmpty()) edit->setText(chosen);
        });
        row->addWidget(edit, 1);
        row->addWidget(btn);
        return row_w;
    };

    auto* pform = addForm(lay);
    addAlignedRow(pform, QStringLiteral("AviSynth.dll path *:"),
                  makeBrowseRow(path_avs_dll_, QStringLiteral("Auto-detect system AviSynth.dll"),
                                false, QStringLiteral("DLL Files (*.dll);;All Files (*)")),
                  page);
    addAlignedRow(pform, QStringLiteral("AvsPmod FilterDB:"),
                  makeBrowseRow(path_filter_db_, QStringLiteral("Optional filterdb.dat / .txt"),
                                false, QStringLiteral("FilterDB (*.dat *.txt);;All Files (*)")),
                  page);

    auto* note =
        new QLabel(QStringLiteral("* Changing AviSynth.dll requires restarting AvsPrism."), page);
    note->setProperty("role", "muted");
    lay->addWidget(note);

    auto* dir_lbl = new QLabel(QStringLiteral("Extra plugin autoload directories:"), page);
    lay->addWidget(dir_lbl);
    auto* dir_row = new QHBoxLayout();
    path_autoload_list_ = new QListWidget(page);
    path_autoload_list_->setMaximumHeight(92);
    auto* dir_btns = new QVBoxLayout();
    auto* add_dir = new QPushButton(QStringLiteral("Add..."), page);
    auto* rem_dir = new QPushButton(QStringLiteral("Remove"), page);
    connect(add_dir, &QPushButton::clicked, this, [this]() {
        const QString d =
            QFileDialog::getExistingDirectory(this, QStringLiteral("Add Plugin Folder"));
        if (!d.isEmpty()) path_autoload_list_->addItem(d);
    });
    connect(rem_dir, &QPushButton::clicked, this, [this]() {
        delete path_autoload_list_->takeItem(path_autoload_list_->currentRow());
    });
    dir_btns->addWidget(add_dir);
    dir_btns->addWidget(rem_dir);
    dir_btns->addStretch(1);
    dir_row->addWidget(path_autoload_list_, 1);
    dir_row->addLayout(dir_btns);
    lay->addLayout(dir_row);

    addSection(lay, QStringLiteral("Plugin Isolation (Crash Protection)"), page);
    auto* iform = addForm(lay);
    path_isolation_mode_ = new QComboBox(page);
    path_isolation_mode_->addItem(QStringLiteral("In-Process (Zero-Copy + SEH Containment)"),
                                  static_cast<int>(engine::PluginIsolationMode::InProcess));
    path_isolation_mode_->addItem(
        QStringLiteral("Out-of-Process Worker (AvsPrismWorker.exe — Full Crash Isolation)"),
        static_cast<int>(engine::PluginIsolationMode::OutOfProcess));
    addAlignedRow(iform, QStringLiteral("Default plugin execution:"), path_isolation_mode_, page);

    path_auto_respawn_ = new QCheckBox(
        QStringLiteral("Automatically respawn isolated worker after a fatal plugin crash"), page);
    lay->addWidget(path_auto_respawn_);

    addSection(lay, QStringLiteral("Export & Session"), page);
    auto* sform = addForm(lay);
    addAlignedRow(
        sform, QStringLiteral("Quick Save folder:"),
        makeBrowseRow(path_quick_save_, QStringLiteral("Same folder as script (or Pictures)"), true,
                      {}),
        page);
    path_restore_session_ =
        new QCheckBox(QStringLiteral("Restore open tabs and session on startup"), page);
    lay->addWidget(path_restore_session_);
    auto* aform = addForm(lay);
    path_autosave_sec_ = new QSpinBox(page);
    path_autosave_sec_->setRange(5, 600);
    path_autosave_sec_->setSingleStep(5);
    path_autosave_sec_->setSuffix(QStringLiteral(" sec"));
    addAlignedRow(aform, QStringLiteral("Session autosave interval:"), path_autosave_sec_, page);
    lay->addStretch(1);
    return page;
}

}  // namespace avsprism::ui
