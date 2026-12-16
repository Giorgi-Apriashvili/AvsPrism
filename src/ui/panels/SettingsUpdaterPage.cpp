#include "ui/panels/SettingsDialog.h"
#include "version.h"

#include <QCheckBox>
#include <QDesktopServices>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <format>

namespace avsprism::ui {

QWidget* SettingsDialog::buildUpdatesPage() {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* page = new QWidget(scroll);
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(22, 18, 22, 18);
    lay->setSpacing(12);
    scroll->setWidget(page);

    install_mode_ = engine::Updater::detectInstallMode();

    // Header card with app icon, title, version, and install mode
    auto* card = new QFrame(page);
    card->setObjectName(QStringLiteral("SettingsCard"));
    auto* card_lay = new QHBoxLayout(card);
    card_lay->setContentsMargins(16, 14, 16, 14);
    card_lay->setSpacing(14);

    auto* icon_lbl = new QLabel(card);
    icon_lbl->setPixmap(ThemeManager::makeAppIcon().pixmap(48, 48));
    icon_lbl->setStyleSheet(QStringLiteral("border: none; background: transparent;"));
    card_lay->addWidget(icon_lbl);

    auto* info_col = new QVBoxLayout();
    info_col->setSpacing(3);
    auto* name_lbl = new QLabel(
        QStringLiteral("<b>AvsPrism</b>  v%1").arg(QString::fromLatin1(kVersionString)), card);
    name_lbl->setStyleSheet(QStringLiteral("font-size: 14px; border: none; background: transparent;"));
    const QString mode_str = (install_mode_ == engine::InstallMode::Installer)
                                 ? QStringLiteral("Installed (Inno Setup — silent in-place updates)")
                                 : QStringLiteral("Portable ZIP (automatic verified archive swap)");
    auto* mode_lbl = new QLabel(QStringLiteral("Install mode: %1").arg(mode_str), card);
    mode_lbl->setProperty("role", "muted");
    mode_lbl->setWordWrap(true);
    mode_lbl->setStyleSheet(QStringLiteral("border: none; background: transparent;"));
    auto* repo_lbl = new QLabel(
        QStringLiteral("Modern C++23 AviSynth+ Studio • GitHub Releases with SHA-256 verification"),
        card);
    repo_lbl->setProperty("role", "muted");
    repo_lbl->setWordWrap(true);
    repo_lbl->setStyleSheet(QStringLiteral("border: none; background: transparent;"));
    info_col->addWidget(name_lbl);
    info_col->addWidget(mode_lbl);
    info_col->addWidget(repo_lbl);
    card_lay->addLayout(info_col, 1);
    lay->addWidget(card);

    auto* sec = new QLabel(QStringLiteral("AUTOMATIC UPDATES"), page);
    sec->setProperty("role", "section");
    lay->addWidget(sec);

    upd_auto_check_ = new QCheckBox(
        QStringLiteral("Automatically check GitHub Releases for updates on startup"), page);
    lay->addWidget(upd_auto_check_);

    upd_status_label_ = new QLabel(
        QStringLiteral("Click \"Check for Updates\" to query github.com/Giorgi-Apriashvili/AvsPrism."),
        page);
    upd_status_label_->setWordWrap(true);
    lay->addWidget(upd_status_label_);

    upd_progress_ = new QProgressBar(page);
    upd_progress_->setRange(0, 100);
    upd_progress_->setValue(0);
    upd_progress_->setFixedHeight(8);
    upd_progress_->setTextVisible(false);
    upd_progress_->hide();
    lay->addWidget(upd_progress_);

    auto* btn_row = new QHBoxLayout();
    btn_row->setSpacing(8);
    upd_check_btn_ = new QPushButton(QStringLiteral("Check for Updates"), page);
    upd_install_btn_ = new QPushButton(QStringLiteral("Download && Install"), page);
    upd_install_btn_->setProperty("accent", true);
    upd_install_btn_->hide();
    upd_notes_btn_ = new QPushButton(QStringLiteral("What's New..."), page);
    auto* github_btn = new QPushButton(QStringLiteral("GitHub Repository"), page);

    btn_row->addWidget(upd_check_btn_);
    btn_row->addWidget(upd_install_btn_);
    btn_row->addWidget(upd_notes_btn_);
    btn_row->addStretch(1);
    btn_row->addWidget(github_btn);
    lay->addLayout(btn_row);

    connect(upd_check_btn_, &QPushButton::clicked, this, &SettingsDialog::startUpdateCheck);
    connect(upd_install_btn_, &QPushButton::clicked, this, &SettingsDialog::startUpdateDownload);
    connect(upd_notes_btn_, &QPushButton::clicked, this, [this]() {
        const std::string html = latest_release_.has_value() ? latest_release_->html_url : "";
        QDesktopServices::openUrl(QUrl(QString::fromStdString(engine::Updater::releaseNotesUrl(html))));
    });
    connect(github_btn, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QString::fromUtf8(engine::kUpdateRepoUrl.data(),
                                                         static_cast<int>(engine::kUpdateRepoUrl.size()))));
    });

    lay->addStretch(1);
    return scroll;
}

void SettingsDialog::cancelUpdateWorker() {
    update_stop_.request_stop();
    if (update_worker_.joinable()) {
        update_worker_.join();
    }
}

void SettingsDialog::startUpdateCheck() {
    cancelUpdateWorker();
    latest_release_.reset();
    update_stop_ = std::stop_source{};
    upd_check_btn_->setEnabled(false);
    upd_install_btn_->hide();
    upd_progress_->setRange(0, 0);
    upd_progress_->show();
    upd_status_label_->setText(QStringLiteral("Checking GitHub Releases for the latest version..."));

    auto token = update_stop_.get_token();
    update_worker_ = std::jthread([this, token]() {
        auto res = engine::Updater::fetchLatestRelease({}, token);
        if (token.stop_requested()) return;
        QMetaObject::invokeMethod(
            this,
            [this, res = std::move(res)]() mutable {
                upd_check_btn_->setEnabled(true);
                upd_progress_->hide();
                upd_progress_->setRange(0, 100);
                if (!res.has_value()) {
                    upd_status_label_->setText(
                        QStringLiteral("Update check failed: %1").arg(QString::fromStdString(res.error())));
                    return;
                }
                const auto cur = engine::Updater::parseVersion(kVersionString).value_or(engine::SemVer{});
                latest_release_ = std::move(*res);
                if (latest_release_->version > cur) {
                    upd_status_label_->setText(
                        QStringLiteral("Update available: %1 (installed: v%2). Ready to download and verify SHA-256.")
                            .arg(QString::fromStdString(latest_release_->tag),
                                 QString::fromLatin1(kVersionString)));
                    upd_install_btn_->setText(
                        QStringLiteral("Download && Install %1")
                            .arg(QString::fromStdString(latest_release_->tag)));
                    upd_install_btn_->setEnabled(true);
                    upd_install_btn_->show();
                } else {
                    upd_status_label_->setText(
                        QStringLiteral("You are up to date (v%1 — latest release: %2).")
                            .arg(QString::fromLatin1(kVersionString),
                                 QString::fromStdString(latest_release_->tag)));
                }
            },
            Qt::QueuedConnection);
    });
}

void SettingsDialog::startUpdateDownload() {
    if (!latest_release_.has_value()) {
        return;
    }
    cancelUpdateWorker();
    update_stop_ = std::stop_source{};
    upd_check_btn_->setEnabled(false);
    upd_install_btn_->setEnabled(false);
    upd_progress_->setRange(0, 100);
    upd_progress_->setValue(0);
    upd_progress_->show();
    upd_status_label_->setText(QStringLiteral("Downloading update and verifying SHA-256 checksum..."));

    const engine::ReleaseInfo rel = *latest_release_;
    const engine::InstallMode mode = install_mode_;
    auto token = update_stop_.get_token();
    update_worker_ = std::jthread([this, rel, mode, token]() {
        auto on_prog = [this, token](std::uint64_t got, std::uint64_t total) {
            if (token.stop_requested()) return;
            const int pct =
                (total > 0) ? static_cast<int>(std::min<std::uint64_t>(100, (got * 100) / total)) : 0;
            QMetaObject::invokeMethod(
                this,
                [this, pct, got, total]() {
                    if (total > 0) {
                        upd_progress_->setRange(0, 100);
                        upd_progress_->setValue(pct);
                        upd_status_label_->setText(
                            QString::fromStdString(std::format(
                                "Downloading update... {:.1f} / {:.1f} MB ({}%)",
                                static_cast<double>(got) / (1024.0 * 1024.0),
                                static_cast<double>(total) / (1024.0 * 1024.0), pct)));
                    } else {
                        upd_progress_->setRange(0, 0);
                    }
                },
                Qt::QueuedConnection);
        };
        auto verified = engine::Updater::downloadAndVerify(rel, mode, on_prog, token);
        if (token.stop_requested()) return;
        QMetaObject::invokeMethod(
            this,
            [this, verified = std::move(verified)]() mutable {
                upd_progress_->hide();
                if (!verified.has_value()) {
                    upd_check_btn_->setEnabled(true);
                    upd_install_btn_->setEnabled(true);
                    upd_status_label_->setText(
                        QStringLiteral("Update failed: %1").arg(QString::fromStdString(verified.error())));
                    return;
                }
                emit aboutToLaunchUpdate(currentSettings());
                const auto launched = engine::Updater::launchVerifiedUpdate(*verified);
                if (!launched.has_value()) {
                    upd_check_btn_->setEnabled(true);
                    upd_install_btn_->setEnabled(true);
                    upd_status_label_->setText(
                        QStringLiteral("Launch failed: %1").arg(QString::fromStdString(launched.error())));
                    return;
                }
                upd_status_label_->setText(QStringLiteral(
                    "Verified SHA-256! Installing update \u2014 AvsPrism will restart automatically..."));
                emit restartForUpdateRequested();
                accept();
            },
            Qt::QueuedConnection);
    });
}

void SettingsDialog::triggerUpdateRestartFlushForTest() {
    emit aboutToLaunchUpdate(currentSettings());
    emit restartForUpdateRequested();
    accept();
}

}  // namespace avsprism::ui
