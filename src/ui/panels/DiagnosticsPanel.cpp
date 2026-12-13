#include "ui/panels/DiagnosticsPanel.h"
#include "ui/ThemeManager.h"

#include <QComboBox>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace avsprism::ui {

DiagnosticsPanel::DiagnosticsPanel(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    tabs_ = new QTabWidget(this);
    root->addWidget(tabs_);

    // Tab 1: Problems / Diagnostics
    error_tree_ = new QTreeWidget(this);
    error_tree_->setRootIsDecorated(false);
    error_tree_->setAlternatingRowColors(true);
    error_tree_->setWordWrap(true);
    error_tree_->setHeaderLabels(
        {QStringLiteral("Sev"), QStringLiteral("Line"), QStringLiteral("Message")});
    error_tree_->header()->setStretchLastSection(true);
    error_tree_->setColumnWidth(0, 52);
    error_tree_->setColumnWidth(1, 44);
    tabs_->addTab(error_tree_, QStringLiteral("Problems (0)"));

    auto activateItem = [this](QTreeWidgetItem* item) {
        if (item == nullptr) {
            return;
        }
        const int line = item->data(1, Qt::UserRole).toInt();
        const int col = item->data(1, Qt::UserRole + 1).toInt();
        if (line > 0) {
            emit errorActivated(line, std::max(1, col));
        }
    };
    connect(error_tree_, &QTreeWidget::itemClicked, this,
            [activateItem](QTreeWidgetItem* item, int) { activateItem(item); });
    connect(error_tree_, &QTreeWidget::itemDoubleClicked, this,
            [activateItem](QTreeWidgetItem* item, int) { activateItem(item); });

    // Tab 2: Live AviSynth+ Filter Graph (DumpFilterGraph)
    auto* graph_tab = new QWidget(this);
    auto* graph_layout = new QVBoxLayout(graph_tab);
    graph_layout->setContentsMargins(6, 6, 6, 6);
    graph_layout->setSpacing(4);

    auto* bar = new QHBoxLayout();
    graph_mode_ = new QComboBox(graph_tab);
    graph_mode_->addItem(QStringLiteral("Graphviz DOT (Mode 0)"), 0);
    graph_mode_->addItem(QStringLiteral("Detailed DOT (Mode 1)"), 1);
    bar->addWidget(graph_mode_);

    auto* refresh_btn = new QPushButton(QStringLiteral("Refresh Filter Graph"), graph_tab);
    bar->addWidget(refresh_btn);

    graph_summary_ = new QLabel(QStringLiteral("Click Refresh to inspect AviSynth+ filter graph"),
                                graph_tab);
    bar->addWidget(graph_summary_, 1);
    graph_layout->addLayout(bar);

    graph_view_ = new QPlainTextEdit(graph_tab);
    graph_view_->setReadOnly(true);
    graph_view_->setFont(ThemeManager::makeMonoFont(9.0));
    graph_layout->addWidget(graph_view_, 1);

    connect(refresh_btn, &QPushButton::clicked, this, [this]() {
        emit filterGraphRequested(graph_mode_->currentData().toInt());
    });

    tabs_->addTab(graph_tab, QStringLiteral("Filter Graph"));
}

void DiagnosticsPanel::clearDiagnostics() {
    error_tree_->clear();
    tabs_->setTabText(0, QStringLiteral("Problems (0)"));
}

void DiagnosticsPanel::setScriptError(const avs::ScriptError& error) {
    error_tree_->clear();
    const QString msg = QString::fromStdString(error.message);
    auto* item = new QTreeWidgetItem(error_tree_);
    item->setText(0, error.is_hardware_fault ? QStringLiteral("Crash")
                                             : QStringLiteral("Error"));
    item->setText(1, error.line > 0
                         ? (error.column > 0
                                ? QStringLiteral("%1:%2").arg(error.line).arg(error.column)
                                : QString::number(error.line))
                         : QStringLiteral("-"));
    item->setText(2, msg);
    item->setToolTip(2, msg);
    item->setData(1, Qt::UserRole, error.line);
    item->setData(1, Qt::UserRole + 1, error.column);
    item->setForeground(0, QColor(248, 113, 113));
    tabs_->setTabText(0, QStringLiteral("Problems (1)"));
    tabs_->setCurrentIndex(0);
}

void DiagnosticsPanel::setInfoMessage(const QString& message) {
    error_tree_->clear();
    auto* item = new QTreeWidgetItem(error_tree_);
    item->setText(0, QStringLiteral("Info"));
    item->setText(1, QStringLiteral("-"));
    item->setText(2, message);
    item->setToolTip(2, message);
    item->setForeground(0, QColor(76, 194, 255));
    tabs_->setTabText(0, QStringLiteral("Problems (0)"));
}

void DiagnosticsPanel::setFilterGraphText(const QString& dot_text) {
    graph_view_->setPlainText(dot_text);
    const int edges = static_cast<int>(dot_text.count(QStringLiteral("->")));
    const int lines = static_cast<int>(dot_text.count(QLatin1Char('\n'))) + 1;
    graph_summary_->setText(
        QStringLiteral("%1 lines, %2 filter connections").arg(lines).arg(edges));
    tabs_->setCurrentIndex(1);
}

}  // namespace avsprism::ui
