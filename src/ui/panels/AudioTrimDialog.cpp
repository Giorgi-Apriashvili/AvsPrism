#include "ui/panels/AudioTrimDialog.h"
#include "ui/panels/AudioWaveformStrip.h"
#include "ui/Win11Dwm.h"

#include <QCloseEvent>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

namespace avsprism::ui {

AudioTrimDialog::AudioTrimDialog(AppTheme theme, QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint),
      theme_(theme) {
    setWindowTitle(QStringLiteral("Audio Trim Helper"));
    setWindowIcon(ThemeManager::makeAppIcon());
    setAttribute(Qt::WA_QuitOnClose, false);
    setModal(false);
    setMinimumWidth(488);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    // --- 1. Loop Audition & Waveform Card ---
    loop_card_ = new QFrame(this);
    loop_card_->setObjectName(QStringLiteral("AudioTrimCard"));
    auto* loop_lay = new QVBoxLayout(loop_card_);
    loop_lay->setContentsMargins(12, 9, 12, 10);
    loop_lay->setSpacing(8);

    auto* sec1 = new QLabel(QStringLiteral("AUDIO LOOP AUDITION"), loop_card_);
    sec1->setProperty("role", "section");
    loop_lay->addWidget(sec1);

    waveform_ = new AudioWaveformStrip(theme_, loop_card_);
    loop_lay->addWidget(waveform_);

    auto* mode_row = new QHBoxLayout();
    mode_row->setSpacing(6);
    mode_combo_ = new QComboBox(loop_card_);
    mode_combo_->addItem(QStringLiteral("From current frame (Start)"),
                         static_cast<int>(engine::AudioLoopMode::FromCurrentFrame));
    mode_combo_->addItem(QStringLiteral("To current frame (End)"),
                         static_cast<int>(engine::AudioLoopMode::ToCurrentFrame));
    mode_combo_->addItem(QStringLiteral("Around current frame (Cut)"),
                         static_cast<int>(engine::AudioLoopMode::AroundCurrentFrame));

    dur_spin_ = new QDoubleSpinBox(loop_card_);
    dur_spin_->setRange(0.25, 10.0);
    dur_spin_->setSingleStep(0.25);
    dur_spin_->setDecimals(2);
    dur_spin_->setValue(1.50);
    dur_spin_->setSuffix(QStringLiteral(" s"));
    dur_spin_->setFixedWidth(78);
    dur_spin_->setToolTip(QStringLiteral("Loop audition duration in seconds"));

    pause_spin_ = new QSpinBox(loop_card_);
    pause_spin_->setRange(0, 1000);
    pause_spin_->setSingleStep(50);
    pause_spin_->setValue(200);
    pause_spin_->setPrefix(QStringLiteral("Gap "));
    pause_spin_->setSuffix(QStringLiteral(" ms"));
    pause_spin_->setFixedWidth(118);
    pause_spin_->setToolTip(QStringLiteral("Silence gap between loop repeats"));

    mode_row->addWidget(mode_combo_, 1);
    mode_row->addWidget(dur_spin_);
    mode_row->addWidget(pause_spin_);
    loop_lay->addLayout(mode_row);

    auto* ctrl_row = new QHBoxLayout();
    ctrl_row->setSpacing(6);
    play_btn_ = new QPushButton(QStringLiteral("Play Loop"), loop_card_);
    play_btn_->setObjectName(QStringLiteral("AudioLoopPlayBtn"));
    play_btn_->setMinimumWidth(98);

    auto* btn_m10 = new QPushButton(QStringLiteral("-10"), loop_card_);
    auto* btn_m1 = new QPushButton(QStringLiteral("-1"), loop_card_);
    cur_frame_lbl_ = new QLabel(QStringLiteral("Frame 0"), loop_card_);
    cur_frame_lbl_->setFont(ThemeManager::makeMonoFont(9.0));
    cur_frame_lbl_->setAlignment(Qt::AlignCenter);
    cur_frame_lbl_->setMinimumWidth(86);
    auto* btn_p1 = new QPushButton(QStringLiteral("+1"), loop_card_);
    auto* btn_p10 = new QPushButton(QStringLiteral("+10"), loop_card_);
    for (QPushButton* b : {btn_m10, btn_m1, btn_p1, btn_p10}) {
        b->setProperty("compact", true);
        b->setFixedWidth(38);
    }

    ctrl_row->addWidget(play_btn_);
    ctrl_row->addStretch(1);
    ctrl_row->addWidget(btn_m10);
    ctrl_row->addWidget(btn_m1);
    ctrl_row->addWidget(cur_frame_lbl_);
    ctrl_row->addWidget(btn_p1);
    ctrl_row->addWidget(btn_p10);
    loop_lay->addLayout(ctrl_row);

    status_note_ = new QLabel(loop_card_);
    status_note_->setProperty("role", "muted");
    status_note_->setFixedHeight(status_note_->fontMetrics().height() + 2);
    loop_lay->addWidget(status_note_);
    root->addWidget(loop_card_);

    // --- 2. Trim Range Selection Card ---
    trim_card_ = new QFrame(this);
    trim_card_->setObjectName(QStringLiteral("AudioTrimCard"));
    auto* trim_lay = new QVBoxLayout(trim_card_);
    trim_lay->setContentsMargins(12, 9, 12, 10);
    trim_lay->setSpacing(8);

    auto* sec2 = new QLabel(QStringLiteral("TRIM SELECTION"), trim_card_);
    sec2->setProperty("role", "section");
    trim_lay->addWidget(sec2);

    auto* range_row = new QHBoxLayout();
    range_row->setSpacing(6);
    start_spin_ = new QSpinBox(trim_card_);
    start_spin_->setRange(0, 10000000);
    start_spin_->setFixedWidth(84);
    set_in_btn_ = new QPushButton(QStringLiteral("Set In"), trim_card_);
    set_in_btn_->setProperty("compact", true);

    end_spin_ = new QSpinBox(trim_card_);
    end_spin_->setRange(0, 10000000);
    end_spin_->setFixedWidth(84);
    set_out_btn_ = new QPushButton(QStringLiteral("Set Out"), trim_card_);
    set_out_btn_->setProperty("compact", true);

    range_row->addWidget(new QLabel(QStringLiteral("Start:"), trim_card_));
    range_row->addWidget(start_spin_);
    range_row->addWidget(set_in_btn_);
    range_row->addStretch(1);
    range_row->addWidget(new QLabel(QStringLiteral("End:"), trim_card_));
    range_row->addWidget(end_spin_);
    range_row->addWidget(set_out_btn_);
    trim_lay->addLayout(range_row);

    auto* fmt_row = new QHBoxLayout();
    fmt_row->setSpacing(8);
    fmt_row->addWidget(new QLabel(QStringLiteral("Command format:"), trim_card_));
    fmt_combo_ = new QComboBox(trim_card_);
    fmt_combo_->addItem(QStringLiteral("Trim(start, end)"),
                        static_cast<int>(engine::AudioTrimFormat::VideoTrim));
    fmt_combo_->addItem(QStringLiteral("Trim(start, end, pad=false)"),
                        static_cast<int>(engine::AudioTrimFormat::VideoTrimPadFalse));
    fmt_combo_->addItem(QStringLiteral("AudioTrim(start_sec, end_sec)"),
                        static_cast<int>(engine::AudioTrimFormat::AudioTrimSeconds));
    fmt_row->addWidget(fmt_combo_, 1);
    trim_lay->addLayout(fmt_row);

    readout_card_ = new QFrame(trim_card_);
    readout_card_->setObjectName(QStringLiteral("AudioReadoutCard"));
    auto* ro_lay = new QHBoxLayout(readout_card_);
    ro_lay->setContentsMargins(10, 6, 10, 6);
    readout_label_ = new QLabel(readout_card_);
    readout_label_->setFont(ThemeManager::makeMonoFont(9.0));
    readout_label_->setAlignment(Qt::AlignCenter);
    readout_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    ro_lay->addWidget(readout_label_, 1);
    trim_lay->addWidget(readout_card_);
    root->addWidget(trim_card_);

    // --- 3. Insert Mode + Footer ---
    auto* ins_row = new QHBoxLayout();
    ins_row->setSpacing(8);
    ins_row->addWidget(new QLabel(QStringLiteral("Insert command:"), this));
    insert_combo_ = new QComboBox(this);
    insert_combo_->addItem(QStringLiteral("At script end"),
                           static_cast<int>(engine::CropInsertMode::AtScriptEnd));
    insert_combo_->addItem(QStringLiteral("At cursor"),
                           static_cast<int>(engine::CropInsertMode::AtCursor));
    insert_combo_->addItem(QStringLiteral("Copy to clipboard"),
                           static_cast<int>(engine::CropInsertMode::CopyToClipboard));
    ins_row->addWidget(insert_combo_, 1);
    root->addLayout(ins_row);

    auto* btn_row = new QHBoxLayout();
    btn_row->setSpacing(8);
    add_range_btn_ = new QPushButton(QStringLiteral("Add to Trim List"), this);
    apply_btn_ = new QPushButton(QStringLiteral("Apply"), this);
    apply_btn_->setObjectName(QStringLiteral("AudioApplyBtn"));
    apply_btn_->setDefault(true);
    apply_btn_->setMinimumWidth(82);
    close_btn_ = new QPushButton(QStringLiteral("Close"), this);
    close_btn_->setMinimumWidth(82);
    btn_row->addWidget(add_range_btn_);
    btn_row->addStretch(1);
    btn_row->addWidget(apply_btn_);
    btn_row->addWidget(close_btn_);
    root->addLayout(btn_row);

    // Signals
    connect(waveform_, &AudioWaveformStrip::frameClicked, this,
            &AudioTrimDialog::seekFrameRequested);
    connect(play_btn_, &QPushButton::clicked, this,
            [this]() { emit loopToggleRequested(!loop_playing_); });
    connect(mode_combo_, &QComboBox::currentIndexChanged, this, [this](int) { emitWindowUpdate(); });
    connect(dur_spin_, &QDoubleSpinBox::valueChanged, this, [this](double) { emitWindowUpdate(); });
    connect(pause_spin_, &QSpinBox::valueChanged, this, [this](int) { emitWindowUpdate(); });

    connect(btn_m10, &QPushButton::clicked, this,
            [this]() { emit seekFrameRequested(std::max(0, current_frame_ - 10)); });
    connect(btn_m1, &QPushButton::clicked, this,
            [this]() { emit seekFrameRequested(std::max(0, current_frame_ - 1)); });
    connect(btn_p1, &QPushButton::clicked, this,
            [this]() { emit seekFrameRequested(current_frame_ + 1); });
    connect(btn_p10, &QPushButton::clicked, this,
            [this]() { emit seekFrameRequested(current_frame_ + 10); });

    connect(set_in_btn_, &QPushButton::clicked, this, [this]() {
        start_spin_->setValue(current_frame_);
        if (end_spin_->value() < current_frame_) {
            end_spin_->setValue(current_frame_);
        }
    });
    connect(set_out_btn_, &QPushButton::clicked, this, [this]() {
        end_spin_->setValue(current_frame_);
        if (start_spin_->value() > current_frame_) {
            start_spin_->setValue(current_frame_);
        }
    });
    connect(start_spin_, &QSpinBox::valueChanged, this, [this](int) { updateReadout(); });
    connect(end_spin_, &QSpinBox::valueChanged, this, [this](int) { updateReadout(); });
    connect(fmt_combo_, &QComboBox::currentIndexChanged, this, [this](int) { updateReadout(); });

    connect(add_range_btn_, &QPushButton::clicked, this,
            [this]() { emit addTrimRangeRequested(trimStartFrame(), trimEndFrame()); });
    connect(apply_btn_, &QPushButton::clicked, this,
            [this]() { emit applyTrimRequested(formattedTrimCommand(), insertMode()); });
    connect(close_btn_, &QPushButton::clicked, this, &QDialog::reject);

    refreshDynamicStyles();
    updateReadout();
    adjustSize();
}

void AudioTrimDialog::setClipContext(const std::optional<avs::ClipInfo>& clip_info,
                                     int current_frame) {
    clip_info_ = clip_info;
    const int max_f = (clip_info_ && clip_info_->num_frames > 0) ? (clip_info_->num_frames - 1) : 0;
    {
        const QSignalBlocker b1(start_spin_);
        const QSignalBlocker b2(end_spin_);
        start_spin_->setRange(0, max_f);
        end_spin_->setRange(0, max_f);
        if (end_spin_->value() == 0 && max_f > 0) {
            end_spin_->setValue(max_f);
        }
    }
    const bool has_audio = clip_info_.has_value() && clip_info_->has_audio &&
                           clip_info_->audio_sample_rate > 0;
    play_btn_->setEnabled(has_audio);
    if (!has_audio) {
        setLoopPlaying(false);
        setAudioStatusNote(QStringLiteral("No audio stream in active script"), /*is_warning=*/true);
    } else {
        setAudioStatusNote(QStringLiteral("%1 Hz \u2022 %2 ch \u2022 Use Left/Right or wheel to adjust frame while looping")
                               .arg(clip_info_->audio_sample_rate)
                               .arg(clip_info_->audio_channels));
    }
    setCurrentFrame(current_frame);
}

void AudioTrimDialog::setCurrentFrame(int frame) {
    const int max_f = (clip_info_ && clip_info_->num_frames > 0) ? (clip_info_->num_frames - 1) : 0;
    current_frame_ = std::clamp(frame, 0, std::max(0, max_f));
    cur_frame_lbl_->setText(QStringLiteral("Frame %1").arg(current_frame_));
    updateReadout();
    emitWindowUpdate();
}

void AudioTrimDialog::setWaveformData(const engine::AudioLoopWindow& window,
                                      std::vector<engine::WaveformPeak> peaks) {
    const double fps = clip_info_.has_value() ? clip_info_->fps() : 24.0;
    const bool has_audio = clip_info_.has_value() && clip_info_->has_audio;
    waveform_->setData(window, std::move(peaks), fps, has_audio);
}

void AudioTrimDialog::setPlayheadSeconds(double seconds) {
    waveform_->setPlayheadSeconds(seconds);
}

void AudioTrimDialog::setLoopPlaying(bool playing) {
    loop_playing_ = playing;
    play_btn_->setText(playing ? QStringLiteral("Stop Loop") : QStringLiteral("Play Loop"));
    if (!playing) {
        waveform_->setPlayheadSeconds(-1.0);
    }
    refreshDynamicStyles();
}

void AudioTrimDialog::setAudioStatusNote(const QString& text, bool is_warning) {
    status_note_->setText(text);
    const auto c = ThemeManager::colors(theme_);
    status_note_->setStyleSheet(
        QStringLiteral("color: %1; font-size: 8.5pt;")
            .arg(is_warning ? c.warning.name() : c.text_muted.name()));
}

engine::AudioLoopMode AudioTrimDialog::loopMode() const noexcept {
    return static_cast<engine::AudioLoopMode>(mode_combo_->currentData().toInt());
}

void AudioTrimDialog::setLoopMode(engine::AudioLoopMode mode) {
    const int idx = mode_combo_->findData(static_cast<int>(mode));
    if (idx >= 0) mode_combo_->setCurrentIndex(idx);
}

double AudioTrimDialog::loopDurationSeconds() const noexcept { return dur_spin_->value(); }
void AudioTrimDialog::setLoopDurationSeconds(double seconds) { dur_spin_->setValue(seconds); }
int AudioTrimDialog::loopPauseMs() const noexcept { return pause_spin_->value(); }

engine::AudioLoopWindow AudioTrimDialog::currentLoopWindow() const noexcept {
    if (!clip_info_.has_value()) {
        return {};
    }
    const int rate = (clip_info_->audio_sample_rate > 0) ? clip_info_->audio_sample_rate : 48000;
    return engine::computeAudioLoopWindow(current_frame_, clip_info_->num_frames, clip_info_->fps(),
                                          rate, clip_info_->num_audio_samples, loopMode(),
                                          loopDurationSeconds());
}

int AudioTrimDialog::trimStartFrame() const noexcept { return start_spin_->value(); }
int AudioTrimDialog::trimEndFrame() const noexcept { return end_spin_->value(); }

void AudioTrimDialog::setTrimRange(int start_frame, int end_frame) {
    const QSignalBlocker b1(start_spin_);
    const QSignalBlocker b2(end_spin_);
    start_spin_->setValue(std::clamp(start_frame, start_spin_->minimum(), start_spin_->maximum()));
    end_spin_->setValue(std::clamp(end_frame, end_spin_->minimum(), end_spin_->maximum()));
    updateReadout();
}

engine::AudioTrimFormat AudioTrimDialog::trimFormat() const noexcept {
    return static_cast<engine::AudioTrimFormat>(fmt_combo_->currentData().toInt());
}

void AudioTrimDialog::setTrimFormat(engine::AudioTrimFormat fmt) {
    const int idx = fmt_combo_->findData(static_cast<int>(fmt));
    if (idx >= 0) fmt_combo_->setCurrentIndex(idx);
}

engine::CropInsertMode AudioTrimDialog::insertMode() const noexcept {
    return static_cast<engine::CropInsertMode>(insert_combo_->currentData().toInt());
}

void AudioTrimDialog::setInsertMode(engine::CropInsertMode mode) {
    const int idx = insert_combo_->findData(static_cast<int>(mode));
    if (idx >= 0) insert_combo_->setCurrentIndex(idx);
}

QString AudioTrimDialog::formattedTrimCommand() const {
    const double fps = clip_info_.has_value() ? clip_info_->fps() : 24.0;
    return QString::fromStdString(
        engine::formatAudioTrimCommand(trimStartFrame(), trimEndFrame(), fps, trimFormat()));
}

void AudioTrimDialog::applyTheme(AppTheme theme) {
    theme_ = theme;
    waveform_->setTheme(theme_);
    refreshDynamicStyles();
    if (chrome_applied_) {
        applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
    }
}

void AudioTrimDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    if (!chrome_applied_) {
        applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
        chrome_applied_ = true;
    }
}

void AudioTrimDialog::closeEvent(QCloseEvent* event) {
    emit dialogClosed();
    QDialog::closeEvent(event);
}

void AudioTrimDialog::reject() {
    QDialog::reject();
    emit dialogClosed();
}

void AudioTrimDialog::emitWindowUpdate() {
    emit loopWindowChanged(currentLoopWindow(), loopPauseMs());
}

void AudioTrimDialog::updateReadout() {
    const int s = std::min(trimStartFrame(), trimEndFrame());
    const int e = std::max(trimStartFrame(), trimEndFrame());
    const int count = std::max(0, e - s + 1);
    const double fps = (clip_info_ && clip_info_->fps() > 0.0) ? clip_info_->fps() : 24.0;
    const QString tc = QString::fromStdString(
        engine::formatDurationTimecode(static_cast<double>(count) / fps));
    readout_label_->setText(
        QStringLiteral("%1  \u2022  %2 frames (%3)").arg(formattedTrimCommand()).arg(count).arg(tc));
}

void AudioTrimDialog::refreshDynamicStyles() {
    const auto c = ThemeManager::colors(theme_);
    const QString card_qss =
        QStringLiteral("QFrame#AudioTrimCard { background: %1; border: 1px solid %2; "
                       "border-radius: 8px; }")
            .arg(c.panel_bg.name(), c.border.name());
    loop_card_->setStyleSheet(card_qss);
    trim_card_->setStyleSheet(card_qss);
    readout_card_->setStyleSheet(
        QStringLiteral("QFrame#AudioReadoutCard { background: %1; border: 1px solid %2; "
                       "border-radius: 6px; }")
            .arg(c.control_bg.name(), c.border.name()));
    readout_label_->setStyleSheet(
        QStringLiteral("color: %1; font-weight: 600;").arg(c.accent.name()));

    const QColor play_bg = loop_playing_ ? c.warning : c.accent;
    play_btn_->setStyleSheet(
        QStringLiteral("QPushButton#AudioLoopPlayBtn { background: %1; color: %2; "
                       "border: 1px solid %1; border-radius: 6px; font-weight: 600; }"
                       "QPushButton#AudioLoopPlayBtn:hover { background: %3; }"
                       "QPushButton#AudioLoopPlayBtn:disabled { opacity: 0.45; }")
            .arg(play_bg.name(), c.accent_fg.name(), play_bg.lighter(112).name()));
    apply_btn_->setStyleSheet(
        QStringLiteral("QPushButton#AudioApplyBtn { background: %1; color: %2; "
                       "border: 1px solid %1; border-radius: 6px; font-weight: 600; }"
                       "QPushButton#AudioApplyBtn:hover { background: %3; }")
            .arg(c.accent.name(), c.accent_fg.name(), c.accent.lighter(112).name()));
}

}  // namespace avsprism::ui
