#include "ui/panels/ExtensionTemplatesDialog.h"
#include "ui/Win11Dwm.h"

#include <QFontMetricsF>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>

namespace avsprism::ui {

namespace {

QString displayLabelForExtension(const std::string& ext) {
    if (ext == "*") {
        return QStringLiteral("* (default)");
    }
    return QString::fromStdString(ext);
}

QString badgeTextForExtension(const std::string& ext) {
    if (ext.empty()) {
        return QStringLiteral("None");
    }
    if (ext == "*") {
        return QStringLiteral("Fallback (*)");
    }
    return QStringLiteral(".%1").arg(QString::fromStdString(ext));
}

}  // namespace

ExtensionTemplatesDialog::ExtensionTemplatesDialog(const engine::ExtensionTemplateSet& initial,
                                                   AppTheme theme, QWidget* parent)
    : QDialog(parent), templates_(initial), theme_(theme) {
    setWindowTitle(QStringLiteral("Extension-Based Templates"));
    setWindowIcon(ThemeManager::makeAppIcon());
    resize(700, 540);
    setMinimumSize(600, 450);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 12);
    root->setSpacing(10);

    auto* split = new QHBoxLayout();
    split->setSpacing(12);

    // Left column: File extension list + Insert/Delete controls
    auto* left_col = new QVBoxLayout();
    left_col->setSpacing(6);

    auto* ext_hdr = new QLabel(QStringLiteral("FILE EXTENSION"), this);
    ext_hdr->setProperty("role", "section");
    left_col->addWidget(ext_hdr);

    ext_list_ = new QListWidget(this);
    ext_list_->setObjectName(QStringLiteral("ExtensionTemplateList"));
    ext_list_->setFixedWidth(176);
    ext_list_->setUniformItemSizes(true);
    left_col->addWidget(ext_list_, 1);

    new_ext_edit_ = new QLineEdit(this);
    new_ext_edit_->setFixedWidth(176);
    new_ext_edit_->setPlaceholderText(QStringLiteral("Add ext (e.g. hevc, *)"));
    new_ext_edit_->setClearButtonEnabled(true);
    left_col->addWidget(new_ext_edit_);

    auto* left_btns = new QHBoxLayout();
    left_btns->setSpacing(6);
    add_btn_ = new QPushButton(QStringLiteral("Insert"), this);
    delete_btn_ = new QPushButton(QStringLiteral("Delete"), this);
    left_btns->addWidget(add_btn_, 1);
    left_btns->addWidget(delete_btn_, 1);
    left_col->addLayout(left_btns);

    split->addLayout(left_col, 0);

    // Right column: Template editor + Live expansion preview
    auto* right_col = new QVBoxLayout();
    right_col->setSpacing(6);

    auto* tmpl_hdr_row = new QHBoxLayout();
    tmpl_hdr_row->setContentsMargins(0, 0, 0, 0);
    auto* tmpl_hdr = new QLabel(QStringLiteral("TEMPLATE"), this);
    tmpl_hdr->setProperty("role", "section");
    active_ext_badge_ = new QLabel(QStringLiteral(".mkv"), this);
    active_ext_badge_->setAlignment(Qt::AlignCenter);
    tmpl_hdr_row->addWidget(tmpl_hdr);
    tmpl_hdr_row->addStretch(1);
    tmpl_hdr_row->addWidget(active_ext_badge_);
    right_col->addLayout(tmpl_hdr_row);

    template_edit_ = new QPlainTextEdit(this);
    template_edit_->setObjectName(QStringLiteral("ExtensionTemplateEditor"));
    const QFont mono = ThemeManager::makeMonoFont(9.5);
    template_edit_->setFont(mono);
    template_edit_->setLineWrapMode(QPlainTextEdit::NoWrap);
    template_edit_->setTabStopDistance(QFontMetricsF(mono).horizontalAdvance(QLatin1Char(' ')) * 4.0);
    template_edit_->setPlaceholderText(QStringLiteral("DirectShowSource(***)"));
    right_col->addWidget(template_edit_, 1);

    preview_card_ = new QFrame(this);
    preview_card_->setObjectName(QStringLiteral("TemplatePreviewCard"));
    auto* prev_lay = new QVBoxLayout(preview_card_);
    prev_lay->setContentsMargins(10, 8, 10, 8);
    prev_lay->setSpacing(4);
    preview_title_ = new QLabel(QStringLiteral("LIVE PREVIEW"), preview_card_);
    preview_title_->setProperty("role", "section");
    preview_label_ = new QLabel(preview_card_);
    preview_label_->setFont(ThemeManager::makeMonoFont(8.5));
    preview_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    preview_label_->setWordWrap(true);
    prev_lay->addWidget(preview_title_);
    prev_lay->addWidget(preview_label_);
    right_col->addWidget(preview_card_);

    split->addLayout(right_col, 1);
    root->addLayout(split, 1);

    // Syntax help card (matching AvsPmod's template reference)
    help_card_ = new QFrame(this);
    help_card_->setObjectName(QStringLiteral("TemplateHelpCard"));
    auto* help_lay = new QVBoxLayout(help_card_);
    help_lay->setContentsMargins(12, 9, 12, 9);
    help_lay->setSpacing(2);
    help_label_ = new QLabel(help_card_);
    help_label_->setWordWrap(true);
    help_label_->setTextFormat(Qt::RichText);
    help_lay->addWidget(help_label_);
    root->addWidget(help_card_);

    // Fixed-height status note slot (prevents layout jitter)
    status_label_ = new QLabel(this);
    status_label_->setFixedHeight(status_label_->fontMetrics().height() + 4);
    {
        QSizePolicy sp = status_label_->sizePolicy();
        sp.setRetainSizeWhenHidden(true);
        status_label_->setSizePolicy(sp);
    }
    status_label_->hide();
    root->addWidget(status_label_);

    // Footer buttons
    auto* footer = new QHBoxLayout();
    footer->setSpacing(8);
    defaults_btn_ = new QPushButton(QStringLiteral("Restore Defaults"), this);
    auto* ok_btn = new QPushButton(QStringLiteral("OK"), this);
    ok_btn->setProperty("accent", true);
    ok_btn->setDefault(true);
    auto* cancel_btn = new QPushButton(QStringLiteral("Cancel"), this);
    footer->addWidget(defaults_btn_);
    footer->addStretch(1);
    footer->addWidget(ok_btn);
    footer->addWidget(cancel_btn);
    root->addLayout(footer);

    connect(ext_list_, &QListWidget::currentRowChanged, this,
            &ExtensionTemplatesDialog::onSelectedExtensionChanged);
    connect(template_edit_, &QPlainTextEdit::textChanged, this,
            &ExtensionTemplatesDialog::onTemplateTextEdited);
    connect(add_btn_, &QPushButton::clicked, this, [this]() {
        const QString text = new_ext_edit_->text().trimmed();
        if (text.isEmpty()) {
            setStatusNote(QStringLiteral("Enter an extension above (for example: hevc, m4v, or *)."),
                          /*is_error=*/true);
            new_ext_edit_->setFocus();
            return;
        }
        if (addExtension(text)) {
            new_ext_edit_->clear();
            template_edit_->setFocus();
        }
    });
    connect(new_ext_edit_, &QLineEdit::returnPressed, add_btn_, &QPushButton::click);
    connect(delete_btn_, &QPushButton::clicked, this,
            &ExtensionTemplatesDialog::deleteSelectedExtension);
    connect(defaults_btn_, &QPushButton::clicked, this, &ExtensionTemplatesDialog::restoreDefaults);
    connect(ok_btn, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel_btn, &QPushButton::clicked, this, &QDialog::reject);

    rebuildExtensionList(QStringLiteral("mkv"));
    applyTheme(theme_);
    ensurePolished();
}

void ExtensionTemplatesDialog::rebuildExtensionList(const QString& select_ext) {
    const QSignalBlocker blocker(ext_list_);
    ext_list_->clear();
    templates_.sortEntries();

    int target_row = 0;
    const std::string wanted = engine::ExtensionTemplateSet::normalizeExtension(select_ext.toStdString());
    for (int i = 0; i < static_cast<int>(templates_.entries.size()); ++i) {
        const auto& e = templates_.entries[static_cast<std::size_t>(i)];
        auto* item = new QListWidgetItem(displayLabelForExtension(e.extension), ext_list_);
        item->setData(Qt::UserRole, QString::fromStdString(e.extension));
        if (!wanted.empty() && e.extension == wanted) {
            target_row = i;
        }
    }

    if (ext_list_->count() > 0) {
        ext_list_->setCurrentRow(std::clamp(target_row, 0, ext_list_->count() - 1));
        onSelectedExtensionChanged(ext_list_->currentRow());
    } else {
        active_ext_.clear();
        syncing_editor_ = true;
        template_edit_->clear();
        template_edit_->setEnabled(false);
        syncing_editor_ = false;
        delete_btn_->setEnabled(false);
        active_ext_badge_->setText(badgeTextForExtension(active_ext_));
        updateLivePreview();
    }
}

void ExtensionTemplatesDialog::onSelectedExtensionChanged(int row) {
    if (row < 0 || row >= ext_list_->count()) {
        active_ext_.clear();
        syncing_editor_ = true;
        template_edit_->clear();
        template_edit_->setEnabled(false);
        syncing_editor_ = false;
        delete_btn_->setEnabled(false);
        active_ext_badge_->setText(badgeTextForExtension(active_ext_));
        updateLivePreview();
        return;
    }

    const QString key = ext_list_->item(row)->data(Qt::UserRole).toString();
    active_ext_ = key.toStdString();
    const auto* entry = templates_.findForExtension(active_ext_);

    syncing_editor_ = true;
    template_edit_->setEnabled(true);
    template_edit_->setPlainText(entry != nullptr ? QString::fromUtf8(entry->tmpl) : QString());
    syncing_editor_ = false;

    delete_btn_->setEnabled(true);
    active_ext_badge_->setText(badgeTextForExtension(active_ext_));
    updateLivePreview();
}

void ExtensionTemplatesDialog::onTemplateTextEdited() {
    if (syncing_editor_ || active_ext_.empty()) {
        return;
    }
    const QByteArray utf8 = template_edit_->toPlainText().toUtf8();
    (void)templates_.setTemplate(
        active_ext_, std::string(utf8.constData(), static_cast<std::size_t>(utf8.size())));
    updateLivePreview();
}

void ExtensionTemplatesDialog::updateLivePreview() {
    if (active_ext_.empty()) {
        preview_title_->setText(QStringLiteral("LIVE PREVIEW"));
        preview_label_->setText(QStringLiteral("(select or insert an extension)"));
        return;
    }
    const std::string sample_ext = (active_ext_ == "*") ? "media" : active_ext_;
    const std::filesystem::path sample_path(L"C:\\Videos\\sample." +
                                            std::wstring(sample_ext.begin(), sample_ext.end()));
    const QByteArray utf8 = template_edit_->toPlainText().toUtf8();
    const auto res = engine::expandExtensionTemplate(
        std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())),
        engine::TemplateExpandOptions{
            .file_path = sample_path,
            .script_dir = std::filesystem::path(L"C:\\Videos"),
            .search_filesystem = false,
        });

    preview_title_->setText(
        QStringLiteral("LIVE PREVIEW  (dropping sample.%1)").arg(QString::fromStdString(sample_ext)));
    const QString expanded = QString::fromUtf8(res.expanded_text).trimmed();
    preview_label_->setText(expanded.isEmpty() ? QStringLiteral("(empty template)") : expanded);
}

bool ExtensionTemplatesDialog::selectExtension(const QString& ext) {
    const std::string norm = engine::ExtensionTemplateSet::normalizeExtension(ext.toStdString());
    if (norm.empty()) {
        return false;
    }
    for (int i = 0; i < ext_list_->count(); ++i) {
        if (ext_list_->item(i)->data(Qt::UserRole).toString().toStdString() == norm) {
            ext_list_->setCurrentRow(i);
            return true;
        }
    }
    return false;
}

bool ExtensionTemplatesDialog::addExtension(const QString& ext) {
    const std::string norm = engine::ExtensionTemplateSet::normalizeExtension(ext.toStdString());
    if (norm.empty()) {
        setStatusNote(QStringLiteral("Invalid extension '%1'.").arg(ext), /*is_error=*/true);
        return false;
    }
    if (templates_.findForExtension(norm) != nullptr) {
        selectExtension(QString::fromStdString(norm));
        setStatusNote(QStringLiteral("Selected existing template for .%1.")
                          .arg(QString::fromStdString(norm)));
        return true;
    }
    (void)templates_.setTemplate(norm, "DirectShowSource(***)");
    rebuildExtensionList(QString::fromStdString(norm));
    setStatusNote(QStringLiteral("Added extension template for %1.")
                      .arg(badgeTextForExtension(norm)));
    return true;
}

void ExtensionTemplatesDialog::deleteSelectedExtension() {
    if (active_ext_.empty()) {
        return;
    }
    const int cur_row = ext_list_->currentRow();
    const std::string removed = active_ext_;
    if (!templates_.removeExtension(removed)) {
        return;
    }
    QString next_key;
    if (!templates_.entries.empty()) {
        const int next_idx =
            std::clamp(cur_row, 0, static_cast<int>(templates_.entries.size()) - 1);
        next_key = QString::fromStdString(
            templates_.entries[static_cast<std::size_t>(next_idx)].extension);
    }
    rebuildExtensionList(next_key);
    setStatusNote(QStringLiteral("Removed template for %1.").arg(badgeTextForExtension(removed)));
}

void ExtensionTemplatesDialog::restoreDefaults() {
    templates_ = engine::ExtensionTemplateSet::defaults();
    rebuildExtensionList(QStringLiteral("mkv"));
    setStatusNote(QStringLiteral("Restored built-in AvsPrism extension templates."));
}

void ExtensionTemplatesDialog::setStatusNote(const QString& text, bool is_error) {
    if (text.isEmpty()) {
        status_label_->hide();
        return;
    }
    const auto c = ThemeManager::colors(theme_);
    status_label_->setStyleSheet(
        QStringLiteral("color: %1; font-size: 8.5pt;")
            .arg(is_error ? c.warning.name() : c.text_secondary.name()));
    status_label_->setText(text);
    status_label_->show();
}

void ExtensionTemplatesDialog::applyTheme(AppTheme theme) {
    theme_ = theme;
    const auto c = ThemeManager::colors(theme_);
    const QString mono = ThemeManager::preferredMonoFontFamily();

    active_ext_badge_->setStyleSheet(
        QStringLiteral("color: %1; background: %2; border: 1px solid %3; border-radius: 4px; "
                       "padding: 1px 8px; font-family: '%4', Consolas; font-size: 8.5pt; "
                       "font-weight: 600;")
            .arg(c.accent.name(), c.control_bg.name(), c.border.name(), mono));

    preview_card_->setStyleSheet(
        QStringLiteral("#TemplatePreviewCard { background: %1; border: 1px solid %2; "
                       "border-radius: 6px; }")
            .arg(c.panel_bg.name(), c.border.name()));
    preview_label_->setStyleSheet(
        QStringLiteral("color: %1; background: transparent;").arg(c.text_primary.name()));

    help_card_->setStyleSheet(
        QStringLiteral("#TemplateHelpCard { background: %1; border: 1px solid %2; "
                       "border-radius: 6px; }")
            .arg(c.panel_bg.name(), c.border.name()));

    const QString code_css =
        QStringLiteral("font-family:'%1',Consolas;color:%2;font-weight:600;")
            .arg(mono, c.accent.name());
    help_label_->setStyleSheet(
        QStringLiteral("color: %1; font-size: 8.5pt; background: transparent;")
            .arg(c.text_secondary.name()));
    help_label_->setText(
        QStringLiteral(
            "<b>Drag-and-drop &amp; Insert Source placeholders:</b><br>"
            "<span style='%1'>***</span> &nbsp;Full quoted file path &nbsp;&bull;&nbsp; "
            "<span style='%1'>[***]</span> &nbsp;Relative path to script (or filename if unsaved)<br>"
            "<span style='%1'>&gt;*Tc*.mp2&lt;</span> &nbsp;Replaces file extension and searches "
            "matching files (use <span style='%1'>&gt;[*Tc*.mp2]&lt;</span> for relative) "
            "&nbsp;&bull;&nbsp; <span style='%1'>*</span> &nbsp;Fallback for unlisted extensions")
            .arg(code_css));

    applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
}

}  // namespace avsprism::ui
