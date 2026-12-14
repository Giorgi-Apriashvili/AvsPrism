#include "ui/panels/ResizeCalculatorDialog.h"
#include "ui/Win11Dwm.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <tuple>

namespace avsprism::ui {

void ResizeCalculatorDialog::showParPresetMenu(QWidget* anchor, QSpinBox* num_spin,
                                               QSpinBox* den_spin, bool allow_d2v) {
    QMenu menu(this);
    for (const auto& preset : engine::standardParPresets()) {
        connect(menu.addAction(QString::fromUtf8(preset.name.data(),
                                                 static_cast<qsizetype>(preset.name.size()))),
                &QAction::triggered, this, [num_spin, den_spin, p = preset.par]() {
                    const QSignalBlocker b(num_spin);
                    num_spin->setValue(p.num);
                    den_spin->setValue(p.den);
                });
    }
    menu.addSeparator();
    auto* dar_menu = menu.addMenu(QStringLiteral("Compute from Display Aspect Ratio"));
    for (const auto& [lbl, dn, dd] : std::initializer_list<std::tuple<const char*, int, int>>{
             {"4:3 (1.333)", 4, 3},
             {"16:9 (1.778)", 16, 9},
             {"1.85:1 Flat", 185, 100},
             {"2.35:1 Scope", 235, 100},
             {"2.39:1 DCI Scope", 239, 100}}) {
        connect(dar_menu->addAction(QString::fromUtf8(lbl)), &QAction::triggered, this,
                [this, num_spin, den_spin, dn, dd]() {
                    const auto p =
                        engine::computeParFromDar(in_w_spin_->value(), in_h_spin_->value(), dn, dd);
                    const QSignalBlocker b(num_spin);
                    num_spin->setValue(p.num);
                    den_spin->setValue(p.den);
                });
    }
    if (allow_d2v) {
        menu.addSeparator();
        connect(menu.addAction(QStringLiteral("Compute from .d2v file...")), &QAction::triggered,
                this, [this]() {
                    const QString path = QFileDialog::getOpenFileName(
                        this, QStringLiteral("Open DGIndex Project (.d2v)"), QString(),
                        QStringLiteral("DGIndex Project (*.d2v);;All Files (*)"));
                    if (path.isEmpty()) return;
                    std::ifstream in(std::filesystem::path(path.toStdWString()), std::ios::binary);
                    if (!in) return;
                    std::ostringstream ss;
                    ss << in.rdbuf();
                    if (const auto info = engine::parseD2vAspectInfo(ss.str()); info.has_value()) {
                        setInputResolution(info->width, info->height, info->par);
                    }
                });
    }
    menu.exec(anchor->mapToGlobal(QPoint(0, anchor->height())));
}

void ResizeCalculatorDialog::openConfigureDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Configure options"));
    dlg.setMinimumWidth(404);
    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(10);

    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(8);

    auto* tpar_n = new QSpinBox(&dlg);
    tpar_n->setRange(1, 10000);
    tpar_n->setValue(config_.target_par_num);
    tpar_n->setFixedWidth(78);
    auto* tpar_d = new QSpinBox(&dlg);
    tpar_d->setRange(1, 10000);
    tpar_d->setValue(config_.target_par_den);
    tpar_d->setFixedWidth(78);
    auto* tpar_btn = new QToolButton(&dlg);
    tpar_btn->setText(QStringLiteral("\u2026"));
    tpar_btn->setProperty("compact", true);
    tpar_btn->setFixedSize(32, 26);
    tpar_btn->setStyleSheet(QStringLiteral("QToolButton { padding: 0px; }"));
    connect(tpar_btn, &QToolButton::clicked, &dlg, [this, tpar_btn, tpar_n, tpar_d]() {
        showParPresetMenu(tpar_btn, tpar_n, tpar_d, /*allow_d2v=*/false);
    });

    auto* blk_w = new QSpinBox(&dlg);
    blk_w->setRange(1, 256);
    blk_w->setValue(config_.block_w);
    blk_w->setFixedWidth(78);
    auto* blk_h = new QSpinBox(&dlg);
    blk_h->setRange(1, 256);
    blk_h->setValue(config_.block_h);
    blk_h->setFixedWidth(78);

    auto* min_p = new QSpinBox(&dlg);
    min_p->setRange(1, 1000);
    min_p->setSuffix(QStringLiteral("%"));
    min_p->setValue(config_.min_percent);
    min_p->setFixedWidth(78);
    auto* max_p = new QSpinBox(&dlg);
    max_p->setRange(1, 1000);
    max_p->setSuffix(QStringLiteral("%"));
    max_p->setValue(config_.max_percent);
    max_p->setFixedWidth(78);

    auto* max_err = new QDoubleSpinBox(&dlg);
    max_err->setRange(0.0, 50.0);
    max_err->setDecimals(2);
    max_err->setSingleStep(0.05);
    max_err->setSuffix(QStringLiteral("%"));
    max_err->setValue(config_.max_ar_error_pct);
    max_err->setFixedWidth(88);

    auto* tpl_combo = new QComboBox(&dlg);
    tpl_combo->setEditable(true);
    for (const auto& t : engine::standardResizeTemplates()) {
        tpl_combo->addItem(QString::fromStdString(t));
    }
    tpl_combo->setCurrentText(QString::fromStdString(config_.resize_template));

    grid->addWidget(new QLabel(QStringLiteral("Target pixel aspect ratio:"), &dlg), 0, 0);
    grid->addWidget(tpar_n, 0, 1);
    grid->addWidget(new QLabel(QStringLiteral(":"), &dlg), 0, 2);
    grid->addWidget(tpar_d, 0, 3);
    grid->addWidget(tpar_btn, 0, 4);

    grid->addWidget(new QLabel(QStringLiteral("Resize block constraints:"), &dlg), 1, 0);
    grid->addWidget(blk_w, 1, 1);
    grid->addWidget(new QLabel(QStringLiteral("\u00D7"), &dlg), 1, 2);
    grid->addWidget(blk_h, 1, 3);

    grid->addWidget(new QLabel(QStringLiteral("Resize percent ranges:"), &dlg), 2, 0);
    grid->addWidget(min_p, 2, 1);
    grid->addWidget(new QLabel(QStringLiteral("\u2013"), &dlg), 2, 2);
    grid->addWidget(max_p, 2, 3);

    grid->addWidget(new QLabel(QStringLiteral("Max search aspect ratio error:"), &dlg), 3, 0);
    grid->addWidget(max_err, 3, 1, 1, 2);

    grid->addWidget(new QLabel(QStringLiteral("AviSynth resize:"), &dlg), 4, 0);
    grid->addWidget(tpl_combo, 4, 1, 1, 4);
    lay->addLayout(grid);

    auto* btns = new QHBoxLayout();
    btns->addStretch(1);
    auto* ok_btn = new QPushButton(QStringLiteral("OK"), &dlg);
    ok_btn->setDefault(true);
    ok_btn->setMinimumWidth(78);
    auto* cancel = new QPushButton(QStringLiteral("Cancel"), &dlg);
    cancel->setMinimumWidth(78);
    btns->addWidget(ok_btn);
    btns->addWidget(cancel);
    lay->addLayout(btns);

    connect(ok_btn, &QPushButton::clicked, &dlg, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    dlg.ensurePolished();
    applyWin11WindowChrome(&dlg, theme_ == AppTheme::Dark);

    if (dlg.exec() == QDialog::Accepted) {
        engine::ResizeCalcConfig updated;
        updated.target_par_num = tpar_n->value();
        updated.target_par_den = tpar_d->value();
        updated.block_w = blk_w->value();
        updated.block_h = blk_h->value();
        updated.min_percent = min_p->value();
        updated.max_percent = std::max(min_p->value(), max_p->value());
        updated.max_ar_error_pct = max_err->value();
        updated.resize_template = tpl_combo->currentText().trimmed().toStdString();
        if (updated.resize_template.empty()) {
            updated.resize_template = "LanczosResize(%width%, %height%)";
        }
        setConfig(updated);
        emit configChanged(updated);
    }
}

}  // namespace avsprism::ui
