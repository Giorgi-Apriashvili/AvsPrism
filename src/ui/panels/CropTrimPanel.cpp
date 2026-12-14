#include "ui/panels/CropTrimPanel.h"
#include "ui/ThemeManager.h"

#include <QComboBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace avsprism::ui {

CropTrimPanel::CropTrimPanel(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    root->setSpacing(8);

    // --- Section 1: Crop Editor + GPU Autocrop ---
    auto* crop_hdr = new QLabel(QStringLiteral("CROP & GPU AUTOCROP"), this);
    crop_hdr->setProperty("role", "section");
    root->addWidget(crop_hdr);

    auto* grid = new QGridLayout();
    grid->setSpacing(4);
    auto makeSpin = [this]() {
        auto* sp = new QSpinBox(this);
        sp->setRange(0, 8192);
        sp->setSingleStep(2);
        return sp;
    };
    crop_left_ = makeSpin();
    crop_top_ = makeSpin();
    crop_right_ = makeSpin();
    crop_bottom_ = makeSpin();

    grid->addWidget(new QLabel(QStringLiteral("Left:"), this), 0, 0);
    grid->addWidget(crop_left_, 0, 1);
    grid->addWidget(new QLabel(QStringLiteral("Top:"), this), 0, 2);
    grid->addWidget(crop_top_, 0, 3);
    grid->addWidget(new QLabel(QStringLiteral("Right:"), this), 1, 0);
    grid->addWidget(crop_right_, 1, 1);
    grid->addWidget(new QLabel(QStringLiteral("Bottom:"), this), 1, 2);
    grid->addWidget(crop_bottom_, 1, 3);
    root->addLayout(grid);

    auto* crop_bar = new QHBoxLayout();
    crop_mod_ = new QComboBox(this);
    crop_mod_->addItem(QStringLiteral("Mod2"), 2);
    crop_mod_->addItem(QStringLiteral("Mod4"), 4);
    crop_mod_->addItem(QStringLiteral("Mod8"), 8);
    crop_mod_->addItem(QStringLiteral("Mod16"), 16);
    auto* auto_btn = new QPushButton(QStringLiteral("Autocrop"), this);
    auto_btn->setProperty("compact", true);
    auto* ins_crop_btn = new QPushButton(QStringLiteral("Insert Crop"), this);
    ins_crop_btn->setProperty("compact", true);
    crop_bar->addWidget(crop_mod_);
    crop_bar->addWidget(auto_btn, 1);
    crop_bar->addWidget(ins_crop_btn, 1);
    root->addLayout(crop_bar);

    crop_result_ = new QLabel(QStringLiteral("Crop(0, 0, 0, 0)"), this);
    crop_result_->setProperty("role", "badge");
    root->addWidget(crop_result_);

    auto* open_crop_dlg_btn = new QPushButton(QStringLiteral("Interactive Crop Editor..."), this);
    open_crop_dlg_btn->setProperty("compact", true);
    root->addWidget(open_crop_dlg_btn);

    // --- Section 2: Trim Selection Editor ---
    auto* trim_hdr = new QLabel(QStringLiteral("TRIM RANGES"), this);
    trim_hdr->setProperty("role", "section");
    root->addWidget(trim_hdr);

    auto* trim_grid = new QGridLayout();
    trim_grid->setSpacing(4);
    auto* set_in_btn = new QPushButton(QStringLiteral("In ["), this);
    auto* set_out_btn = new QPushButton(QStringLiteral("Out ] +Add"), this);
    auto* inv_btn = new QPushButton(QStringLiteral("Invert Cuts"), this);
    auto* ins_trim_btn = new QPushButton(QStringLiteral("Insert Trim()"), this);
    for (auto* b : {set_in_btn, set_out_btn, inv_btn, ins_trim_btn}) {
        b->setProperty("compact", true);
    }
    trim_grid->addWidget(set_in_btn, 0, 0);
    trim_grid->addWidget(set_out_btn, 0, 1);
    trim_grid->addWidget(inv_btn, 1, 0);
    trim_grid->addWidget(ins_trim_btn, 1, 1);
    root->addLayout(trim_grid);

    trim_mark_label_ = new QLabel(QStringLiteral("Pending In: frame 0"), this);
    trim_mark_label_->setProperty("role", "muted");
    root->addWidget(trim_mark_label_);

    trim_list_ = new QListWidget(this);
    trim_list_->setMaximumHeight(90);
    root->addWidget(trim_list_);

    auto* trim_clear_btn = new QPushButton(QStringLiteral("Clear Trim Ranges"), this);
    trim_clear_btn->setProperty("compact", true);
    root->addWidget(trim_clear_btn);

    auto* audio_trim_btn = new QPushButton(QStringLiteral("Audio Trim Helper..."), this);
    audio_trim_btn->setProperty("compact", true);
    root->addWidget(audio_trim_btn);

    // --- Section 3: Named Bookmarks ---
    auto* bm_hdr = new QLabel(QStringLiteral("BOOKMARKS (CTRL+B)"), this);
    bm_hdr->setProperty("role", "section");
    root->addWidget(bm_hdr);

    auto* bm_row1 = new QHBoxLayout();
    bm_row1->setSpacing(4);
    auto* bm_tog_btn = new QPushButton(QStringLiteral("Toggle"), this);
    auto* bm_prev_btn = new QPushButton(QStringLiteral("Prev"), this);
    auto* bm_next_btn = new QPushButton(QStringLiteral("Next"), this);
    bm_row1->addWidget(bm_tog_btn, 1);
    bm_row1->addWidget(bm_prev_btn);
    bm_row1->addWidget(bm_next_btn);
    root->addLayout(bm_row1);

    auto* bm_row2 = new QHBoxLayout();
    bm_row2->setSpacing(4);
    auto* bm_imp_btn = new QPushButton(QStringLiteral("Import..."), this);
    auto* bm_exp_btn = new QPushButton(QStringLiteral("Export QP / Chapters..."), this);
    bm_row2->addWidget(bm_imp_btn);
    bm_row2->addWidget(bm_exp_btn, 1);
    root->addLayout(bm_row2);
    for (auto* b : {bm_tog_btn, bm_prev_btn, bm_next_btn, bm_imp_btn, bm_exp_btn}) {
        b->setProperty("compact", true);
    }

    bookmark_list_ = new QListWidget(this);
    root->addWidget(bookmark_list_, 1);

    // Wiring
    auto onCropSpin = [this](int) { updateCropReadout(); };
    connect(crop_left_, &QSpinBox::valueChanged, this, onCropSpin);
    connect(crop_top_, &QSpinBox::valueChanged, this, onCropSpin);
    connect(crop_right_, &QSpinBox::valueChanged, this, onCropSpin);
    connect(crop_bottom_, &QSpinBox::valueChanged, this, onCropSpin);
    connect(crop_mod_, &QComboBox::currentIndexChanged, this, [this](int) {
        const int step = crop_mod_->currentData().toInt();
        crop_left_->setSingleStep(step);
        crop_top_->setSingleStep(step);
        crop_right_->setSingleStep(step);
        crop_bottom_->setSingleStep(step);
        updateCropReadout();
    });
    connect(auto_btn, &QPushButton::clicked, this, [this]() {
        emit gpuAutocropRequested(crop_mod_->currentData().toInt());
    });
    connect(ins_crop_btn, &QPushButton::clicked, this, [this]() {
        const QString stmt = QStringLiteral("Crop(%1, %2, %3, %4)\n")
                                 .arg(crop_left_->value())
                                 .arg(crop_top_->value())
                                 .arg(-crop_right_->value())
                                 .arg(-crop_bottom_->value());
        emit insertSnippetRequested(stmt);
    });
    connect(open_crop_dlg_btn, &QPushButton::clicked, this, &CropTrimPanel::openCropEditorRequested);

    connect(set_in_btn, &QPushButton::clicked, this, [this]() {
        pending_trim_start_ = current_frame_;
        trim_mark_label_->setText(QStringLiteral("Pending In: frame %1").arg(pending_trim_start_));
    });
    connect(set_out_btn, &QPushButton::clicked, this, [this]() {
        mgr_.addTrimRange(pending_trim_start_, current_frame_);
        refreshListsAndEmit();
    });
    connect(inv_btn, &QPushButton::clicked, this, [this]() {
        mgr_.invertTrimRanges(total_frames_);
        refreshListsAndEmit();
    });
    connect(ins_trim_btn, &QPushButton::clicked, this, [this]() {
        const std::string expr = mgr_.formatAvsTrimExpression();
        if (!expr.empty()) {
            emit insertSnippetRequested(QString::fromStdString(expr) + QLatin1Char('\n'));
        }
    });
    connect(trim_clear_btn, &QPushButton::clicked, this, [this]() {
        mgr_.clearTrimRanges();
        refreshListsAndEmit();
    });
    connect(audio_trim_btn, &QPushButton::clicked, this, &CropTrimPanel::openAudioTrimRequested);
    connect(trim_list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (item != nullptr) {
            emit seekRequested(item->data(Qt::UserRole).toInt());
        }
    });

    connect(bm_tog_btn, &QPushButton::clicked, this, &CropTrimPanel::toggleBookmarkAtCurrent);
    connect(bm_prev_btn, &QPushButton::clicked, this, &CropTrimPanel::jumpPrevBookmark);
    connect(bm_next_btn, &QPushButton::clicked, this, &CropTrimPanel::jumpNextBookmark);
    connect(bm_imp_btn, &QPushButton::clicked, this, &CropTrimPanel::importBookmarksDialog);
    connect(bm_exp_btn, &QPushButton::clicked, this, &CropTrimPanel::exportBookmarksDialog);
    connect(bookmark_list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (item != nullptr) {
            emit seekRequested(item->data(Qt::UserRole).toInt());
        }
    });
}

void CropTrimPanel::setFrameContext(int frame_width, int frame_height, int total_frames,
                                    double fps) {
    frame_w_ = frame_width;
    frame_h_ = frame_height;
    total_frames_ = total_frames;
    fps_ = fps;
    updateCropReadout();
}

void CropTrimPanel::applyAutocropRect(const render::AutocropRect& rect) {
    if (!rect.valid) {
        return;
    }
    const QSignalBlocker b1(crop_left_);
    const QSignalBlocker b2(crop_top_);
    const QSignalBlocker b3(crop_right_);
    const QSignalBlocker b4(crop_bottom_);
    crop_left_->setValue(rect.left);
    crop_top_->setValue(rect.top);
    crop_right_->setValue(rect.right);
    crop_bottom_->setValue(rect.bottom);
    updateCropReadout();
}

void CropTrimPanel::toggleBookmarkAtCurrent() {
    mgr_.toggleBookmark(current_frame_);
    refreshListsAndEmit();
}

void CropTrimPanel::jumpNextBookmark() {
    if (const auto f = mgr_.nextBookmark(current_frame_); f.has_value()) {
        emit seekRequested(*f);
    }
}

void CropTrimPanel::jumpPrevBookmark() {
    if (const auto f = mgr_.prevBookmark(current_frame_); f.has_value()) {
        emit seekRequested(*f);
    }
}

void CropTrimPanel::addTrimRangeAndRefresh(int start_frame, int end_frame) {
    mgr_.addTrimRange(start_frame, end_frame);
    refreshListsAndEmit();
}

void CropTrimPanel::updateCropReadout() {
    const int l = crop_left_->value();
    const int t = crop_top_->value();
    const int r = crop_right_->value();
    const int b = crop_bottom_->value();
    const int ow = std::max(0, frame_w_ - l - r);
    const int oh = std::max(0, frame_h_ - t - b);
    crop_result_->setText(
        QStringLiteral("Crop(%1, %2, %3, %4)  ->  %5x%6").arg(l).arg(t).arg(-r).arg(-b).arg(ow).arg(oh));
}

void CropTrimPanel::refreshListsAndEmit() {
    trim_list_->clear();
    for (const auto& r : mgr_.trimRanges()) {
        auto* it = new QListWidgetItem(
            QStringLiteral("Trim(%1, %2)  [%3 frames]")
                .arg(r.start_frame)
                .arg(r.end_frame)
                .arg(r.end_frame - r.start_frame + 1));
        it->setData(Qt::UserRole, r.start_frame);
        trim_list_->addItem(it);
    }

    bookmark_list_->clear();
    std::vector<int> bm_frames;
    bm_frames.reserve(mgr_.bookmarks().size());
    for (const auto& bm : mgr_.bookmarks()) {
        bm_frames.push_back(bm.frame);
        const QString lbl = bm.title.empty()
                                ? QStringLiteral("Frame %1").arg(bm.frame)
                                : QStringLiteral("Frame %1  —  %2")
                                      .arg(bm.frame)
                                      .arg(QString::fromStdString(bm.title));
        auto* it = new QListWidgetItem(lbl);
        it->setData(Qt::UserRole, bm.frame);
        bookmark_list_->addItem(it);
    }

    emit timelineMarkersChanged(bm_frames, mgr_.trimRanges());
}

void CropTrimPanel::exportBookmarksDialog() {
    const QString file = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export Bookmarks"), QStringLiteral("chapters.txt"),
        QStringLiteral("x264/x265 QPFile (*.qp *.qpfile);;OGM Chapters (*.txt);;All Files (*)"));
    if (file.isEmpty()) {
        return;
    }
    const bool is_qp = file.endsWith(QStringLiteral(".qp"), Qt::CaseInsensitive) ||
                       file.endsWith(QStringLiteral(".qpfile"), Qt::CaseInsensitive);
    const std::string text_out = is_qp ? mgr_.exportQpFile() : mgr_.exportOgmChapters(fps_);
    std::ofstream out(std::filesystem::path(file.toStdWString()), std::ios::binary | std::ios::trunc);
    out.write(text_out.data(), static_cast<std::streamsize>(text_out.size()));
}

void CropTrimPanel::importBookmarksDialog() {
    const QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("Import Bookmarks / QPFile"), QString(),
        QStringLiteral("Bookmarks / QPFile (*.qp *.qpfile *.txt);;All Files (*)"));
    if (file.isEmpty()) {
        return;
    }
    std::ifstream in(std::filesystem::path(file.toStdWString()), std::ios::binary);
    if (!in) {
        return;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    (void)mgr_.importBookmarksText(ss.str());
    refreshListsAndEmit();
}

}  // namespace avsprism::ui
