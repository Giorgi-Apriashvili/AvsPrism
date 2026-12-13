#include "ui/panels/PluginManagerDialog.h"
#include "ui/Win11Dwm.h"
#include "ui/editor/EditorTheme.h"

#include <QComboBox>
#include <QFileDialog>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace avsprism::ui {

namespace {

QString sourceDisplayName(avs::FunctionSource source) {
    switch (source) {
        case avs::FunctionSource::Internal: return QStringLiteral("Internal");
        case avs::FunctionSource::Plugin: return QStringLiteral("Plugin");
        case avs::FunctionSource::AutoloadScript: return QStringLiteral(".avsi");
        case avs::FunctionSource::LocalScript: return QStringLiteral("Script");
    }
    return QStringLiteral("Internal");
}

QColor sourceColor(avs::FunctionSource source, const SyntaxPalette& p) {
    switch (source) {
        case avs::FunctionSource::Internal: return p.internal_filter;
        case avs::FunctionSource::Plugin: return p.plugin_filter;
        case avs::FunctionSource::AutoloadScript:
        case avs::FunctionSource::LocalScript: return p.script_function;
    }
    return p.foreground;
}

}  // namespace

PluginManagerDialog::PluginManagerDialog(AppTheme theme, QWidget* parent)
    : QDialog(parent), theme_(theme) {
    setWindowTitle(QStringLiteral("AviSynth+ Plugin & Function Catalog"));
    resize(880, 580);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(8);

    // Search & filter bar
    auto* top_row = new QHBoxLayout();
    search_edit_ = new QLineEdit(this);
    search_edit_->setPlaceholderText(QStringLiteral("Filter functions, plugins, parameters..."));
    search_edit_->setClearButtonEnabled(true);
    top_row->addWidget(search_edit_, 1);

    source_filter_ = new QComboBox(this);
    source_filter_->addItem(QStringLiteral("All Sources"), -1);
    source_filter_->addItem(QStringLiteral("Plugins (DLL)"),
                            static_cast<int>(avs::FunctionSource::Plugin));
    source_filter_->addItem(QStringLiteral("Internal Filters"),
                            static_cast<int>(avs::FunctionSource::Internal));
    source_filter_->addItem(QStringLiteral("Autoload (.avsi)"),
                            static_cast<int>(avs::FunctionSource::AutoloadScript));
    top_row->addWidget(source_filter_);

    summary_label_ = new QLabel(QStringLiteral("Loading catalog..."), this);
    top_row->addWidget(summary_label_);
    root->addLayout(top_row);

    // Catalog table
    table_ = new QTreeWidget(this);
    table_->setRootIsDecorated(false);
    table_->setAlternatingRowColors(true);
    table_->setSortingEnabled(true);
    table_->setHeaderLabels(
        {QStringLiteral("Function"), QStringLiteral("Source"), QStringLiteral("Signature"),
         QStringLiteral("Origin")});
    table_->header()->setStretchLastSection(true);
    table_->setColumnWidth(0, 190);
    table_->setColumnWidth(1, 84);
    table_->setColumnWidth(2, 430);
    root->addWidget(table_, 3);

    // Selected function details
    detail_view_ = new QPlainTextEdit(this);
    detail_view_->setReadOnly(true);
    detail_view_->setMaximumHeight(110);
    detail_view_->setFont(ThemeManager::makeMonoFont(9.0));
    root->addWidget(detail_view_, 1);

    // Action buttons
    auto* btn_row = new QHBoxLayout();
    auto* add_dir_btn = new QPushButton(QStringLiteral("Add Autoload Dir..."), this);
    auto* import_db_btn = new QPushButton(QStringLiteral("Import AvsPmod FilterDB..."), this);
    auto* rescan_btn = new QPushButton(QStringLiteral("Rescan Catalog"), this);
    auto* insert_btn = new QPushButton(QStringLiteral("Insert into Script"), this);
    insert_btn->setProperty("accent", true);
    auto* close_btn = new QPushButton(QStringLiteral("Close"), this);

    btn_row->addWidget(add_dir_btn);
    btn_row->addWidget(import_db_btn);
    btn_row->addWidget(rescan_btn);
    btn_row->addStretch(1);
    btn_row->addWidget(insert_btn);
    btn_row->addWidget(close_btn);
    root->addLayout(btn_row);

    connect(search_edit_, &QLineEdit::textChanged, this, [this](const QString&) { rebuildTable(); });
    connect(source_filter_, &QComboBox::currentIndexChanged, this, [this](int) { rebuildTable(); });
    connect(table_, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem*, QTreeWidgetItem*) { updateSelectionDetails(); });
    connect(table_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
        if (item != nullptr) {
            emit insertFunctionRequested(item->text(0));
            accept();
        }
    });
    connect(insert_btn, &QPushButton::clicked, this, [this]() {
        if (auto* item = table_->currentItem()) {
            emit insertFunctionRequested(item->text(0));
            accept();
        }
    });
    connect(add_dir_btn, &QPushButton::clicked, this, [this]() {
        const QString dir =
            QFileDialog::getExistingDirectory(this, QStringLiteral("Select AviSynth+ Plugin Folder"));
        if (!dir.isEmpty()) {
            emit autoloadDirAdded(std::filesystem::path(dir.toStdWString()));
        }
    });
    connect(import_db_btn, &QPushButton::clicked, this, [this]() {
        const QString file = QFileDialog::getOpenFileName(
            this, QStringLiteral("Import AvsPmod Filter Definitions"), QString(),
            QStringLiteral("AvsPmod FilterDB / Text (*.txt *.dat *.avsi);;All Files (*)"));
        if (!file.isEmpty()) {
            emit filterDbImportRequested(std::filesystem::path(file.toStdWString()));
        }
    });
    connect(rescan_btn, &QPushButton::clicked, this, &PluginManagerDialog::rescanRequested);
    connect(close_btn, &QPushButton::clicked, this, &QDialog::accept);
}

void PluginManagerDialog::setCatalog(std::vector<avs::FunctionSignature> signatures,
                                     const engine::FunctionDocs* docs) {
    signatures_ = std::move(signatures);
    docs_ = docs;
    rebuildTable();
}

void PluginManagerDialog::setStatusNote(const QString& note) {
    summary_label_->setText(note);
}

void PluginManagerDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    if (!chrome_applied_) {
        applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
        chrome_applied_ = true;
    }
}

void PluginManagerDialog::rebuildTable() {
    const QString needle = search_edit_->text().trimmed();
    const int filter_src = source_filter_->currentData().toInt();
    const SyntaxPalette p = syntaxPaletteForTheme(theme_);

    table_->setSortingEnabled(false);
    table_->clear();

    int plugins = 0;
    int internals = 0;
    int scripts = 0;
    int shown = 0;

    struct RowEntry {
        std::size_t sig_idx = 0;
        int match_rank = 0;
        QString name;
        QString formatted;
        QString origin;
    };
    std::vector<RowEntry> rows;
    rows.reserve(signatures_.size());

    for (std::size_t i = 0; i < signatures_.size(); ++i) {
        const auto& sig = signatures_[i];
        if (sig.source == avs::FunctionSource::Plugin) {
            ++plugins;
        } else if (sig.source == avs::FunctionSource::Internal) {
            ++internals;
        } else {
            ++scripts;
        }

        if (filter_src >= 0 && static_cast<int>(sig.source) != filter_src) {
            continue;
        }

        const QString name = QString::fromStdString(sig.name);
        const QString formatted = QString::fromStdString(sig.formatSignature());
        const QString origin = QString::fromStdString(sig.origin_file);
        int rank = 3;
        if (!needle.isEmpty()) {
            if (name.compare(needle, Qt::CaseInsensitive) == 0) {
                rank = 0;
            } else if (name.startsWith(needle, Qt::CaseInsensitive)) {
                rank = 1;
            } else if (name.contains(needle, Qt::CaseInsensitive)) {
                rank = 2;
            } else if (formatted.contains(needle, Qt::CaseInsensitive) ||
                       origin.contains(needle, Qt::CaseInsensitive)) {
                rank = 3;
            } else {
                continue;
            }
        }
        rows.push_back(RowEntry{i, rank, name, formatted, origin});
    }

    std::stable_sort(rows.begin(), rows.end(), [](const RowEntry& a, const RowEntry& b) {
        if (a.match_rank != b.match_rank) {
            return a.match_rank < b.match_rank;
        }
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });

    for (const auto& entry : rows) {
        const auto& sig = signatures_[entry.sig_idx];
        auto* row = new QTreeWidgetItem(table_);
        row->setText(0, entry.name);
        row->setText(1, sourceDisplayName(sig.source));
        row->setText(2, entry.formatted);
        row->setText(3, entry.origin);
        row->setData(0, Qt::UserRole, static_cast<qulonglong>(entry.sig_idx));
        row->setForeground(0, sourceColor(sig.source, p));
        row->setForeground(1, sourceColor(sig.source, p));
        ++shown;
    }

    table_->setSortingEnabled(needle.isEmpty());
    if (needle.isEmpty()) {
        table_->sortByColumn(0, Qt::AscendingOrder);
    }
    if (table_->topLevelItemCount() > 0) {
        table_->setCurrentItem(table_->topLevelItem(0));
    }
    summary_label_->setText(
        QStringLiteral("%1 shown (%2 plugins, %3 internal, %4 scripts)")
            .arg(shown)
            .arg(plugins)
            .arg(internals)
            .arg(scripts));
    updateSelectionDetails();
}

void PluginManagerDialog::updateSelectionDetails() {
    auto* item = table_->currentItem();
    if (item == nullptr) {
        detail_view_->clear();
        return;
    }
    const auto idx = static_cast<std::size_t>(item->data(0, Qt::UserRole).toULongLong());
    if (idx >= signatures_.size()) {
        return;
    }
    const auto& sig = signatures_[idx];
    QString text = QString::fromStdString(sig.formatSignature());
    if (!sig.raw_params.empty()) {
        text += QStringLiteral("\nRaw AviSynth+ spec: \"%1\"").arg(QString::fromStdString(sig.raw_params));
    }
    if (docs_ != nullptr) {
        if (const auto* doc = docs_->find(sig.name)) {
            if (!doc->summary.empty()) {
                text += QStringLiteral("\n%1").arg(QString::fromStdString(doc->summary));
            }
            for (const auto& pd : doc->params) {
                text += QStringLiteral("\n  - %1: %2")
                            .arg(QString::fromStdString(pd.name),
                                 QString::fromStdString(pd.description));
                if (pd.min_value.has_value() && pd.max_value.has_value()) {
                    text += QStringLiteral(" [%1 .. %2]").arg(*pd.min_value).arg(*pd.max_value);
                }
            }
        }
    }
    detail_view_->setPlainText(text);
}

}  // namespace avsprism::ui
