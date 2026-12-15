#include "ui/panels/KeybindingsPage.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace avsprism::ui {

namespace {

constexpr int kCustomizedRole = Qt::UserRole + 1;
constexpr int kUnboundRole = Qt::UserRole + 2;
constexpr int kActionIdRole = Qt::UserRole + 3;
constexpr int kCategoryAll = -1;
constexpr int kCategoryModified = -2;

QColor selectionRowColor(AppTheme theme) noexcept {
    return (theme == AppTheme::Dark) ? QColor(0x1F, 0x33, 0x4A) : QColor(0xE0, 0xF2, 0xFE);
}

class KeycapDelegate final : public QStyledItemDelegate {
public:
    explicit KeycapDelegate(AppTheme theme, QObject* parent = nullptr)
        : QStyledItemDelegate(parent), theme_(theme) {}

    void setTheme(AppTheme theme) noexcept { theme_ = theme; }

    void paint(QPainter* p, const QStyleOptionViewItem& opt,
               const QModelIndex& idx) const override {
        const auto c = ThemeManager::colors(theme_);
        const bool sel = (opt.state & QStyle::State_Selected) != 0;
        const bool customized = idx.data(kCustomizedRole).toBool();
        const bool unbound = idx.data(kUnboundRole).toBool();
        const QString text = idx.data(Qt::DisplayRole).toString();

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        if (sel) {
            p->fillRect(opt.rect, selectionRowColor(theme_));
        }

        if (unbound || text.isEmpty()) {
            QFont f = opt.font;
            f.setItalic(true);
            p->setFont(f);
            p->setPen(sel ? c.text_secondary : c.text_muted);
            p->drawText(opt.rect.adjusted(8, 0, -8, 0), Qt::AlignVCenter | Qt::AlignRight,
                        QStringLiteral("Unbound"));
            p->restore();
            return;
        }

        QFont mono = ThemeManager::makeMonoFont(8.5);
        if (customized) {
            mono.setWeight(QFont::DemiBold);
        }
        const QFontMetrics fm(mono);
        const int pill_w = std::min(opt.rect.width() - 12, fm.horizontalAdvance(text) + 18);
        const int pill_h = 22;
        const QRect pill(opt.rect.right() - pill_w - 8,
                         opt.rect.top() + (opt.rect.height() - pill_h) / 2, pill_w, pill_h);

        QColor bg = sel ? c.panel_bg : c.control_bg;
        QColor border = sel ? QColor(c.accent.red(), c.accent.green(), c.accent.blue(), 110)
                            : c.border;
        QColor fg = c.text_primary;
        if (customized) {
            bg = (theme_ == AppTheme::Dark) ? QColor(0x16, 0x39, 0x56) : QColor(0xD6, 0xEE, 0xFE);
            border = QColor(c.accent.red(), c.accent.green(), c.accent.blue(), 170);
            fg = c.accent;
        }
        p->setPen(QPen(border, 1.0));
        p->setBrush(bg);
        p->drawRoundedRect(pill, 4.0, 4.0);
        p->setFont(mono);
        p->setPen(fg);
        p->drawText(pill, Qt::AlignCenter, text);
        p->restore();
    }

private:
    AppTheme theme_ = AppTheme::Dark;
};

}  // namespace

KeybindingsPage::KeybindingsPage(AppTheme theme, QWidget* parent)
    : QWidget(parent), theme_(theme) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 14, 20, 14);
    root->setSpacing(10);

    auto* hdr = new QLabel(QStringLiteral("KEYBOARD SHORTCUTS"), this);
    hdr->setProperty("role", "section");
    root->addWidget(hdr);

    // Filter row: search + category dropdown + Reset All
    auto* filter_row = new QHBoxLayout();
    filter_row->setSpacing(8);

    search_edit_ = new QLineEdit(this);
    search_edit_->setPlaceholderText(
        QStringLiteral("Search commands or shortcuts (e.g. crop, F12, Ctrl+S)..."));
    search_edit_->setClearButtonEnabled(true);
    filter_row->addWidget(search_edit_, 1);

    category_combo_ = new QComboBox(this);
    category_combo_->setMinimumWidth(168);
    category_combo_->addItem(QStringLiteral("All Categories"), kCategoryAll);
    for (auto cat : {engine::ActionCategory::FileTabs, engine::ActionCategory::EditNav,
                     engine::ActionCategory::PlaybackTimeline, engine::ActionCategory::PreviewFocus,
                     engine::ActionCategory::ViewWorkspace, engine::ActionCategory::ToolsCompare}) {
        category_combo_->addItem(QString::fromUtf8(engine::categoryDisplayName(cat)),
                                 static_cast<int>(cat));
    }
    category_combo_->addItem(QStringLiteral("Modified Only"), kCategoryModified);
    filter_row->addWidget(category_combo_);

    reset_all_btn_ = new QPushButton(QStringLiteral("Reset All"), this);
    filter_row->addWidget(reset_all_btn_);
    root->addLayout(filter_row);

    // Shortcuts table
    table_ = new QTableWidget(0, 3, this);
    table_->setHorizontalHeaderLabels(
        {QStringLiteral("Command"), QStringLiteral("Scope"), QStringLiteral("Shortcut")});
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(30);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setShowGrid(false);
    table_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    table_->setColumnWidth(1, 82);
    table_->setColumnWidth(2, 168);
    table_->setItemDelegateForColumn(2, new KeycapDelegate(theme_, table_));
    root->addWidget(table_, 1);

    // Bottom live recorder & conflict resolution card
    recorder_card_ = new QFrame(this);
    recorder_card_->setObjectName(QStringLiteral("KeybindingRecorderCard"));
    auto* card_lay = new QVBoxLayout(recorder_card_);
    card_lay->setContentsMargins(12, 10, 12, 10);
    card_lay->setSpacing(8);

    auto* info_row = new QHBoxLayout();
    info_row->setSpacing(8);
    selected_title_ = new QLabel(recorder_card_);
    selected_title_->setStyleSheet(QStringLiteral("font-weight: 600; background: transparent;"));
    selected_meta_ = new QLabel(recorder_card_);
    selected_meta_->setProperty("role", "muted");
    info_row->addWidget(selected_title_);
    info_row->addWidget(selected_meta_, 1);
    card_lay->addLayout(info_row);

    auto* ctrl_row = new QHBoxLayout();
    ctrl_row->setSpacing(8);
    capture_btn_ = new KeyCaptureButton(recorder_card_);
    clear_btn_ = new QPushButton(QStringLiteral("Unbind"), recorder_card_);
    reset_action_btn_ = new QPushButton(QStringLiteral("Reset Default"), recorder_card_);
    ctrl_row->addWidget(capture_btn_, 1);
    ctrl_row->addWidget(clear_btn_);
    ctrl_row->addWidget(reset_action_btn_);
    card_lay->addLayout(ctrl_row);

    // Fixed-height conflict/hint bar so warnings never jump the layout
    auto* status_row = new QHBoxLayout();
    status_row->setSpacing(8);
    auto* status_box = new QWidget(recorder_card_);
    status_box->setFixedHeight(26);
    status_box->setLayout(status_row);
    status_row->setContentsMargins(0, 0, 0, 0);

    status_label_ = new QLabel(status_box);
    status_label_->setProperty("role", "muted");
    reassign_btn_ = new QPushButton(QStringLiteral("Reassign"), status_box);
    reassign_btn_->setProperty("accent", true);
    reassign_btn_->setFixedHeight(24);
    reassign_btn_->hide();
    cancel_conflict_btn_ = new QPushButton(QStringLiteral("Keep Existing"), status_box);
    cancel_conflict_btn_->setFixedHeight(24);
    cancel_conflict_btn_->hide();

    status_row->addWidget(status_label_, 1);
    status_row->addWidget(reassign_btn_);
    status_row->addWidget(cancel_conflict_btn_);
    card_lay->addWidget(status_box);

    root->addWidget(recorder_card_);

    connect(search_edit_, &QLineEdit::textChanged, this, [this](const QString&) { rebuildTable(); });
    connect(category_combo_, &QComboBox::currentIndexChanged, this,
            [this](int) { rebuildTable(); });
    connect(table_, &QTableWidget::currentCellChanged, this, [this](int, int, int, int) {
        clearPendingConflict();
        capture_btn_->setRecording(false);
        syncRecorderPanel();
    });
    connect(table_, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) { capture_btn_->setRecording(true); });
    connect(capture_btn_, &KeyCaptureButton::chordCaptured, this,
            &KeybindingsPage::onChordCaptured);
    connect(clear_btn_, &QPushButton::clicked, this, [this]() {
        if (const auto id = selectedAction()) {
            clearPendingConflict();
            keybindings_.clearBinding(*id);
            rebuildTable();
        }
    });
    connect(reset_action_btn_, &QPushButton::clicked, this, [this]() {
        if (const auto id = selectedAction()) {
            clearPendingConflict();
            keybindings_.resetAction(*id);
            rebuildTable();
        }
    });
    connect(reset_all_btn_, &QPushButton::clicked, this, [this]() {
        clearPendingConflict();
        keybindings_.resetAll();
        rebuildTable();
    });
    connect(reassign_btn_, &QPushButton::clicked, this, &KeybindingsPage::applyPendingReassign);
    connect(cancel_conflict_btn_, &QPushButton::clicked, this,
            &KeybindingsPage::clearPendingConflict);

    applyTheme(theme_);
}

void KeybindingsPage::setKeybindings(const engine::KeybindingMap& keybindings) {
    keybindings_ = keybindings;
    clearPendingConflict();
    capture_btn_->setRecording(false);
    rebuildTable();
}

void KeybindingsPage::applyTheme(AppTheme theme) {
    theme_ = theme;
    capture_btn_->applyTheme(theme_);
    if (auto* del = dynamic_cast<KeycapDelegate*>(table_->itemDelegateForColumn(2))) {
        del->setTheme(theme_);
    }
    styleRecorderCard();
    rebuildTable();
    table_->viewport()->update();
}

void KeybindingsPage::styleRecorderCard() {
    const auto c = ThemeManager::colors(theme_);
    const QColor sel_bg = selectionRowColor(theme_);
    table_->setStyleSheet(
        QStringLiteral("QTableWidget { background: %1; border: 1px solid %2; border-radius: 6px; "
                       "outline: none; selection-background-color: %3; selection-color: %4; }"
                       "QTableWidget::item { padding: 0 8px; border: none; }"
                       "QTableWidget::item:selected { background: %3; color: %4; }"
                       "QTableWidget::item:focus { outline: none; }")
            .arg(c.panel_bg.name(), c.border.name(), sel_bg.name(), c.text_primary.name()));
    recorder_card_->setStyleSheet(
        QStringLiteral("QFrame#KeybindingRecorderCard { background: %1; border: 1px solid %2; "
                       "border-radius: 6px; }")
            .arg(c.panel_bg.name(), c.border.name()));
}

void KeybindingsPage::selectAction(engine::ActionId id) {
    for (int row = 0; row < static_cast<int>(visible_actions_.size()); ++row) {
        if (visible_actions_[static_cast<std::size_t>(row)] == id) {
            table_->selectRow(row);
            table_->scrollToItem(table_->item(row, 0), QAbstractItemView::PositionAtCenter);
            syncRecorderPanel();
            return;
        }
    }
}

std::optional<engine::ActionId> KeybindingsPage::selectedAction() const noexcept {
    const int row = table_->currentRow();
    if (row < 0 || row >= static_cast<int>(visible_actions_.size())) {
        return std::nullopt;
    }
    return visible_actions_[static_cast<std::size_t>(row)];
}

void KeybindingsPage::rebuildTable() {
    const auto prev_sel = selectedAction();
    const QString query = search_edit_->text().trimmed();
    const int cat_filter = category_combo_->currentData().toInt();

    visible_actions_.clear();
    table_->setRowCount(0);

    const auto c = ThemeManager::colors(theme_);
    int restore_row = -1;

    for (const auto& meta : engine::allActionMetadata()) {
        const bool customized = keybindings_.isCustomized(meta.id);
        if (cat_filter == kCategoryModified && !customized) {
            continue;
        }
        if (cat_filter >= 0 && static_cast<int>(meta.category) != cat_filter) {
            continue;
        }
        const QString title = QString::fromUtf8(meta.title);
        const QString scope = QString::fromUtf8(engine::scopeDisplayName(meta.scope));
        const QString cat_name = QString::fromUtf8(engine::categoryDisplayName(meta.category));
        const QString sc = QString::fromStdString(keybindings_.displayString(meta.id));

        if (!query.isEmpty()) {
            const bool match = title.contains(query, Qt::CaseInsensitive) ||
                               sc.contains(query, Qt::CaseInsensitive) ||
                               scope.contains(query, Qt::CaseInsensitive) ||
                               cat_name.contains(query, Qt::CaseInsensitive);
            if (!match) {
                continue;
            }
        }

        const int row = table_->rowCount();
        table_->insertRow(row);
        visible_actions_.push_back(meta.id);

        auto* title_item =
            new QTableWidgetItem(customized ? (QStringLiteral("\u2022 ") + title) : title);
        title_item->setData(kActionIdRole, static_cast<int>(meta.id));
        if (customized) {
            QFont f = title_item->font();
            f.setWeight(QFont::DemiBold);
            title_item->setFont(f);
            title_item->setForeground(c.accent);
        }
        table_->setItem(row, 0, title_item);

        auto* scope_item = new QTableWidgetItem(scope);
        scope_item->setTextAlignment(Qt::AlignCenter);
        scope_item->setForeground(c.text_secondary);
        table_->setItem(row, 1, scope_item);

        auto* sc_item = new QTableWidgetItem(sc);
        sc_item->setData(kCustomizedRole, customized);
        sc_item->setData(kUnboundRole, sc.isEmpty());
        table_->setItem(row, 2, sc_item);

        if (prev_sel.has_value() && *prev_sel == meta.id) {
            restore_row = row;
        }
    }

    reset_all_btn_->setEnabled(keybindings_.customizedCount() > 0);
    if (restore_row >= 0) {
        table_->selectRow(restore_row);
    } else if (table_->rowCount() > 0) {
        table_->selectRow(0);
    }
    syncRecorderPanel();
}

void KeybindingsPage::syncRecorderPanel() {
    const auto sel = selectedAction();
    const bool has_sel = sel.has_value();
    capture_btn_->setEnabled(has_sel);
    clear_btn_->setEnabled(has_sel);
    reset_action_btn_->setEnabled(has_sel && keybindings_.isCustomized(*sel));

    if (!has_sel) {
        selected_title_->setText(QStringLiteral("No matching command"));
        selected_meta_->clear();
        capture_btn_->setIdleText(QStringLiteral("Select a command"));
        return;
    }

    const auto* meta = engine::findActionMetadata(*sel);
    const QString cur = QString::fromStdString(keybindings_.displayString(*sel));
    const QString def = meta->default_primary.isValid()
                            ? QString::fromStdString(meta->default_primary.format())
                            : QStringLiteral("None");
    selected_title_->setText(QString::fromUtf8(meta->title));
    selected_meta_->setText(
        QStringLiteral("\u2022  %1  \u2022  Default: %2")
            .arg(QString::fromUtf8(engine::scopeDisplayName(meta->scope)), def));
    capture_btn_->setIdleText(
        cur.isEmpty() ? QStringLiteral("Record Shortcut... (Unbound)")
                      : QStringLiteral("Record Shortcut... (%1)").arg(cur));

    if (!pending_chord_.has_value()) {
        status_label_->setStyleSheet(QString());
        status_label_->setProperty("role", "muted");
        status_label_->setText(QStringLiteral(
            "Double-click any row or click Record Shortcut, then press your key combination."));
        reassign_btn_->hide();
        cancel_conflict_btn_->hide();
    }
}

void KeybindingsPage::onChordCaptured(engine::KeyChord chord) {
    const auto sel = selectedAction();
    if (!sel.has_value()) {
        return;
    }
    const auto conflicts = keybindings_.findConflicts(*sel, chord);
    if (conflicts.empty()) {
        clearPendingConflict();
        keybindings_.setBinding(*sel, chord);
        rebuildTable();
        return;
    }

    pending_action_ = *sel;
    pending_chord_ = chord;
    pending_conflicts_ = conflicts;

    QStringList names;
    for (auto cid : conflicts) {
        if (const auto* cm = engine::findActionMetadata(cid)) {
            names << QStringLiteral("'%1' (%2)")
                         .arg(QString::fromUtf8(cm->title),
                              QString::fromUtf8(engine::scopeDisplayName(cm->scope)));
        }
    }
    const auto c = ThemeManager::colors(theme_);
    status_label_->setStyleSheet(
        QStringLiteral("color: %1; font-weight: 600; background: transparent;")
            .arg(c.warning.name()));
    status_label_->setText(QStringLiteral("%1 conflicts with %2")
                               .arg(QString::fromStdString(chord.format()),
                                    names.join(QStringLiteral(", "))));
    reassign_btn_->show();
    cancel_conflict_btn_->show();
}

void KeybindingsPage::applyPendingReassign() {
    if (!pending_action_.has_value() || !pending_chord_.has_value()) {
        return;
    }
    for (auto cid : pending_conflicts_) {
        keybindings_.clearBinding(cid);
    }
    keybindings_.setBinding(*pending_action_, *pending_chord_);
    clearPendingConflict();
    rebuildTable();
}

void KeybindingsPage::clearPendingConflict() {
    pending_action_.reset();
    pending_chord_.reset();
    pending_conflicts_.clear();
    reassign_btn_->hide();
    cancel_conflict_btn_->hide();
    status_label_->setStyleSheet(QString());
}

}  // namespace avsprism::ui
