#include "ui/panels/SliderPanel.h"
#include "ui/Win11Dwm.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace avsprism::ui {

namespace {

constexpr std::string_view kResetSvg =
    "<path d='M3 12a9 9 0 1 0 3-6.7L3 8'/><polyline points='3 3 3 8 8 8'/>";

std::string buildStructureKey(const engine::ParsedSliders& p) {
    std::string k;
    for (const auto& s : p.sliders) {
        k += "S:" + s.group + ":" + s.label + ":" + std::to_string(s.min_value) + ":" +
             std::to_string(s.max_value) + ":" + std::to_string(s.step) + ":" +
             std::to_string(s.decimals) + ";";
    }
    for (const auto& t : p.toggles) {
        k += "T:" + t.group + ":" + t.radio_group + ":" + t.name + ";";
    }
    return k;
}

}  // namespace

SliderPanel::SliderPanel(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    root->setSpacing(6);

    auto* top_bar = new QHBoxLayout();
    auto* gen_btn = new QPushButton(QStringLiteral("+ Filter Sliders..."), this);
    gen_btn->setToolTip(QStringLiteral("Generate AvsPmod sliders for a filter from the catalog"));
    auto* reset_btn = new QPushButton(QStringLiteral("Reset All"), this);
    top_bar->addWidget(gen_btn, 1);
    top_bar->addWidget(reset_btn);
    root->addLayout(top_bar);

    scroll_area_ = new QScrollArea(this);
    scroll_area_->setWidgetResizable(true);
    scroll_area_->setFrameShape(QFrame::NoFrame);

    container_ = new QWidget(scroll_area_);
    content_layout_ = new QVBoxLayout(container_);
    content_layout_->setContentsMargins(2, 2, 2, 2);
    content_layout_->setSpacing(6);

    empty_label_ = new QLabel(
        QStringLiteral("No user sliders in script.\n\nUse AvsPmod syntax, e.g.:\n"
                       "Tweak(hue=[<\"Hue\", -180.0, 180.0, 0.0>])\n"
                       "[<Sharpen=1>]\nSharpen(0.3)\n[</Sharpen>]"),
        container_);
    empty_label_->setWordWrap(true);
    empty_label_->setProperty("role", "muted");
    empty_label_->setContentsMargins(8, 12, 8, 8);
    content_layout_->addWidget(empty_label_);
    content_layout_->addStretch(1);

    scroll_area_->setWidget(container_);
    root->addWidget(scroll_area_, 1);

    compile_debounce_ = new QTimer(this);
    compile_debounce_->setSingleShot(true);
    compile_debounce_->setInterval(40);

    connect(gen_btn, &QPushButton::clicked, this, &SliderPanel::openGenerateFilterDialog);
    connect(reset_btn, &QPushButton::clicked, this, &SliderPanel::resetAllToBaseline);
    connect(compile_debounce_, &QTimer::timeout, this, [this]() {
        emit scriptUpdated(QString::fromUtf8(current_script_), true);
    });
}

void SliderPanel::syncFromScript(const QString& script_text, bool reset_baselines) {
    if (internal_update_) {
        return;
    }
    const QByteArray u8 = script_text.toUtf8();
    current_script_.assign(u8.constData(), static_cast<std::size_t>(u8.size()));
    parsed_ = engine::SliderParser::parse(current_script_);

    const std::string key = buildStructureKey(parsed_);
    if (reset_baselines || key != last_structure_key_) {
        last_structure_key_ = key;
        baseline_values_.clear();
        baseline_values_.reserve(parsed_.sliders.size());
        for (const auto& s : parsed_.sliders) {
            baseline_values_.push_back(s.current_value);
        }
        rebuildControls();
    } else {
        // Sync updated values in-place when edited directly in the code editor
        for (std::size_t i = 0; i < parsed_.sliders.size() && i < slider_handles_.size(); ++i) {
            const double val = parsed_.sliders[i].current_value;
            auto& h = slider_handles_[i];
            if (h.spin != nullptr) {
                const QSignalBlocker b(h.spin);
                h.spin->setValue(val);
            }
            if (h.slider != nullptr) {
                const int tick = std::clamp(
                    static_cast<int>(std::llround(((val - h.min_v) / h.span) * h.steps)), 0,
                    h.steps);
                const QSignalBlocker b(h.slider);
                h.slider->setValue(tick);
            }
        }
    }
}

void SliderPanel::applySettings(const engine::SliderSettings& settings) {
    settings_ = settings;
    compile_debounce_->setInterval(std::clamp(settings_.compile_debounce_ms, 0, 1000));
}

void SliderPanel::applyTheme(AppTheme theme) {
    theme_ = theme;
    const auto c = ThemeManager::colors(theme);
    const QIcon icon = ThemeManager::makeSvgIcon(kResetSvg, c.text_secondary, 13);
    for (auto& h : slider_handles_) {
        if (h.reset_btn != nullptr) {
            h.reset_btn->setIcon(icon);
        }
    }
}

void SliderPanel::rebuildControls() {
    slider_handles_.clear();
    for (QButtonGroup* bg : radio_groups_) {
        delete bg;
    }
    radio_groups_.clear();

    while (content_layout_->count() > 0) {
        QLayoutItem* item = content_layout_->takeAt(0);
        if (QWidget* w = item->widget()) {
            if (w == empty_label_) {
                empty_label_->hide();
            } else {
                w->deleteLater();
            }
        }
        delete item;
    }

    if (parsed_.empty()) {
        empty_label_->show();
        content_layout_->addWidget(empty_label_);
        content_layout_->addStretch(1);
        return;
    }

    std::string last_group;
    auto maybeAddGroupHeader = [&](const std::string& group) {
        if (!group.empty() && group != last_group) {
            last_group = group;
            auto* hdr = new QLabel(QString::fromUtf8(group).toUpper(), container_);
            hdr->setProperty("role", "section");
            content_layout_->addWidget(hdr);
        }
    };

    const QIcon reset_icon =
        ThemeManager::makeSvgIcon(kResetSvg, ThemeManager::colors(theme_).text_secondary, 13);

    // Build numeric sliders
    for (std::size_t i = 0; i < parsed_.sliders.size(); ++i) {
        const auto& def = parsed_.sliders[i];
        maybeAddGroupHeader(def.group);

        auto* row_widget = new QWidget(container_);
        auto* row_lay = new QVBoxLayout(row_widget);
        row_lay->setContentsMargins(2, 2, 2, 4);
        row_lay->setSpacing(2);

        auto* top = new QHBoxLayout();
        auto* lbl = new QLabel(QString::fromUtf8(def.label), row_widget);
        top->addWidget(lbl, 1);

        auto* spin = new QDoubleSpinBox(row_widget);
        spin->setDecimals(def.is_float ? def.decimals : 0);
        spin->setRange(std::min(def.min_value, def.max_value),
                       std::max(def.min_value, def.max_value));
        const double single_step =
            def.step > 0.0 ? def.step : (def.is_float ? std::pow(10.0, -def.decimals) : 1.0);
        spin->setSingleStep(single_step);
        spin->setValue(def.current_value);
        spin->setAlignment(Qt::AlignRight);
        spin->setFont(ThemeManager::makeMonoFont(9.0));
        spin->setFixedWidth(88);
        top->addWidget(spin);

        auto* reset_btn = new QToolButton(row_widget);
        reset_btn->setProperty("iconOnly", true);
        reset_btn->setIcon(reset_icon);
        reset_btn->setIconSize(QSize(13, 13));
        reset_btn->setToolTip(QStringLiteral("Reset to initial value"));
        reset_btn->setFixedSize(22, 22);
        top->addWidget(reset_btn);
        row_lay->addLayout(top);

        const double span = std::max(1e-9, def.max_value - def.min_value);
        const int steps = std::clamp(static_cast<int>(std::llround(span / single_step)), 1, 10000);
        auto* slider = new QSlider(Qt::Horizontal, row_widget);
        slider->setRange(0, steps);
        const int init_pos = std::clamp(
            static_cast<int>(std::llround(((def.current_value - def.min_value) / span) * steps)),
            0, steps);
        slider->setValue(init_pos);
        row_lay->addWidget(slider);
        slider_handles_.push_back(SliderRowHandles{spin, slider, reset_btn, def.min_value, span, steps});

        connect(slider, &QSlider::valueChanged, this,
                [this, i, slider, spin, min_v = def.min_value, span, steps](int tick) {
                    const double val = min_v + (static_cast<double>(tick) / steps) * span;
                    {
                        const QSignalBlocker b(spin);
                        spin->setValue(val);
                    }
                    const bool compile_now =
                        settings_.update_while_dragging || !slider->isSliderDown();
                    applySliderChange(i, val, compile_now);
                });
        connect(slider, &QSlider::sliderReleased, this, [this]() {
            if (!settings_.update_while_dragging) {
                compile_debounce_->start();
            }
        });
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                [this, i, slider, min_v = def.min_value, span, steps](double val) {
                    const int tick = std::clamp(
                        static_cast<int>(std::llround(((val - min_v) / span) * steps)), 0, steps);
                    {
                        const QSignalBlocker b(slider);
                        slider->setValue(tick);
                    }
                    applySliderChange(i, val);
                });
        connect(reset_btn, &QToolButton::clicked, this, [this, i, spin]() {
            if (i < baseline_values_.size()) {
                spin->setValue(baseline_values_[i]);
            }
        });

        content_layout_->addWidget(row_widget);
    }

    // Build toggles & radio groups
    std::unordered_map<std::string, QButtonGroup*> radio_groups;
    for (std::size_t i = 0; i < parsed_.toggles.size(); ++i) {
        const auto& tog = parsed_.toggles[i];
        maybeAddGroupHeader(tog.group);

        if (tog.radio_group.empty()) {
            auto* cb = new QCheckBox(QString::fromUtf8(tog.name), container_);
            cb->setChecked(tog.enabled);
            connect(cb, &QCheckBox::toggled, this,
                    [this, i](bool on) { applyToggleChange(i, on); });
            content_layout_->addWidget(cb);
        } else {
            auto it = radio_groups.find(tog.radio_group);
            if (it == radio_groups.end()) {
                auto* grp_lbl = new QLabel(QString::fromUtf8(tog.radio_group).toUpper(), container_);
                grp_lbl->setProperty("role", "section");
                content_layout_->addWidget(grp_lbl);
                auto* bg = new QButtonGroup(container_);
                radio_groups_.push_back(bg);
                it = radio_groups.emplace(tog.radio_group, bg).first;
            }
            auto* rb = new QRadioButton(QString::fromUtf8(tog.option_label), container_);
            rb->setChecked(tog.enabled);
            it->second->addButton(rb);
            connect(rb, &QRadioButton::toggled, this, [this, i](bool on) {
                if (on) {
                    applyToggleChange(i, true);
                }
            });
            content_layout_->addWidget(rb);
        }
    }

    content_layout_->addStretch(1);
}

void SliderPanel::applySliderChange(std::size_t index, double value, bool trigger_compile) {
    internal_update_ = true;
    current_script_ = engine::SliderParser::updateSliderValue(current_script_, index, value);
    emit scriptUpdated(QString::fromUtf8(current_script_), false);
    if (trigger_compile) {
        compile_debounce_->start();
    }
    internal_update_ = false;
}

void SliderPanel::applyToggleChange(std::size_t index, bool enabled) {
    internal_update_ = true;
    current_script_ = engine::SliderParser::setToggleEnabled(current_script_, index, enabled);
    emit scriptUpdated(QString::fromUtf8(current_script_), true);
    internal_update_ = false;
}

void SliderPanel::resetAllToBaseline() {
    if (parsed_.sliders.empty()) {
        return;
    }
    internal_update_ = true;
    for (std::size_t i = 0; i < parsed_.sliders.size() && i < baseline_values_.size(); ++i) {
        current_script_ =
            engine::SliderParser::updateSliderValue(current_script_, i, baseline_values_[i]);
    }
    parsed_ = engine::SliderParser::parse(current_script_);
    rebuildControls();
    emit scriptUpdated(QString::fromUtf8(current_script_), true);
    internal_update_ = false;
}

void SliderPanel::openGenerateFilterDialog() {
    if (autocomplete_ == nullptr) {
        return;
    }
    const auto sigs = autocomplete_->snapshotCatalog();
    if (sigs.empty()) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Generate Filter Sliders"));
    dlg.resize(520, 420);

    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(12, 12, 12, 12);
    lay->setSpacing(8);

    auto* search = new QLineEdit(&dlg);
    search->setPlaceholderText(QStringLiteral("Fuzzy-search filter name (e.g. Tweak, Sharpen, Levels)..."));
    search->setClearButtonEnabled(true);
    lay->addWidget(search);

    auto* list = new QListWidget(&dlg);
    lay->addWidget(list, 1);

    auto* sig_preview = new QLabel(&dlg);
    sig_preview->setProperty("role", "badge");
    sig_preview->setWordWrap(true);
    lay->addWidget(sig_preview);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    if (auto* ok_btn = buttons->button(QDialogButtonBox::Ok)) {
        ok_btn->setText(QStringLiteral("Insert Sliders"));
        ok_btn->setProperty("accent", true);
    }
    lay->addWidget(buttons);

    std::vector<std::size_t> visible_indices;
    auto rebuild = [&](const QString& q) {
        const QByteArray u8 = q.trimmed().toUtf8();
        const std::string_view needle(u8.constData(), static_cast<std::size_t>(u8.size()));
        struct Entry {
            std::size_t idx;
            int score;
        };
        std::vector<Entry> matches;
        for (std::size_t i = 0; i < sigs.size(); ++i) {
            if (needle.empty()) {
                matches.push_back({i, 0});
            } else if (auto sc = engine::fuzzyScore(needle, sigs[i].name); sc.has_value()) {
                matches.push_back({i, *sc});
            }
        }
        std::stable_sort(matches.begin(), matches.end(), [&](const Entry& a, const Entry& b) {
            if (a.score != b.score) {
                return a.score > b.score;
            }
            return sigs[a.idx].name < sigs[b.idx].name;
        });

        list->clear();
        visible_indices.clear();
        const std::size_t cap = std::min<std::size_t>(matches.size(), 200);
        for (std::size_t i = 0; i < cap; ++i) {
            visible_indices.push_back(matches[i].idx);
            list->addItem(QString::fromStdString(sigs[matches[i].idx].name));
        }
        if (list->count() > 0) {
            list->setCurrentRow(0);
        } else {
            sig_preview->setText(QStringLiteral("No matching filters"));
        }
    };

    connect(list, &QListWidget::currentRowChanged, &dlg, [&](int row) {
        if (row >= 0 && static_cast<std::size_t>(row) < visible_indices.size()) {
            sig_preview->setText(
                QString::fromStdString(sigs[visible_indices[static_cast<std::size_t>(row)]].formatSignature()));
        }
    });
    connect(search, &QLineEdit::textChanged, &dlg, rebuild);
    connect(search, &QLineEdit::returnPressed, &dlg, &QDialog::accept);
    connect(list, &QListWidget::itemDoubleClicked, &dlg, [&](QListWidgetItem*) { dlg.accept(); });
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    rebuild(QString());
    dlg.ensurePolished();
    applyWin11WindowChrome(&dlg, theme_ == AppTheme::Dark);
    search->setFocus();

    if (dlg.exec() == QDialog::Accepted) {
        const int row = list->currentRow();
        if (row >= 0 && static_cast<std::size_t>(row) < visible_indices.size()) {
            const auto& sig = sigs[visible_indices[static_cast<std::size_t>(row)]];
            const auto* doc = (docs_ != nullptr) ? docs_->find(sig.name) : nullptr;
            const std::string call = engine::SliderParser::generateSliderCall(sig, doc);
            emit insertSnippetRequested(QString::fromUtf8(call) + QLatin1Char('\n'));
        }
    }
}

}  // namespace avsprism::ui
