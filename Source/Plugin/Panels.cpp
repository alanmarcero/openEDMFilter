#include "Panels.h"
#include "Parameters.h"
#include "Presets.h"
#include "Theme.h"
#include <cmath>
#include <numeric>
#include <ranges>

namespace openedm::ui {

namespace {

namespace core = openedm::core;
namespace params = openedm::params;

constexpr double kMinHz = 20.0;
constexpr double kMaxHz = 20000.0;
constexpr float kMaxDb = 24.0f;
constexpr float kMinDb = -48.0f;
constexpr int kCurvePoints = 240;
constexpr int kSweepCurvePoints = 160;
constexpr int kRefreshHz = 30;
constexpr float kResonanceDragPixels = 150.0f;
constexpr float kSlopeDragPixels = 90.0f;
constexpr double kFallbackSampleRate = 44100.0;
constexpr int kCaptionHeight = 16;
constexpr int kSectionGap = 10;
constexpr const char* kSweepTitle = "Auto Sweep & Tempo Sync";
constexpr int kKnobHeight = 76;
constexpr int kMeterWidth = 5;
constexpr float kStepGridInset = 4.0f;
constexpr const char* kAllBypassHint = "Turn off BYPASS ALL to use this control.";
constexpr const char* kBandBypassHint = "Turn off BYPASS on this filter to use this control.";
constexpr const char* kSweepOffHint = "Turn on AUTO SWEEP to use this control.";
constexpr const char* kHostTempoHint = "HOST SYNC uses the host tempo. Turn off HOST SYNC to use TEMPO.";
constexpr const char* kSweepDrivenHint
    = "Auto Sweep sets this value. To use this control, turn off AUTO SWEEP or set the sweep target to the other filter.";

} // namespace

ResponseView::ResponseView(OpenEdmFilterProcessor& processor)
    : processor_(processor) {
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    setTooltip("Drag a filter dot to set cutoff (horizontal) and resonance (vertical).");
    startTimerHz(kRefreshHz);
}

ResponseView::~ResponseView() {
    stopTimer();
    endDrag();
}

void ResponseView::endDrag() {
    if (dragCutoff_ == nullptr)
        return;
    dragCutoff_->endChangeGesture();
    dragResonance_->endChangeGesture();
    dragCutoff_ = nullptr;
    dragResonance_ = nullptr;
}

juce::Rectangle<float> ResponseView::plotArea() const {
    return getLocalBounds().toFloat().reduced(14.0f, 12.0f);
}

float ResponseView::xForHz(double hz) const {
    const auto plot = plotArea();
    const double clamped = std::clamp(std::isfinite(hz) ? hz : kMinHz, kMinHz, kMaxHz);
    return plot.getX() + plot.getWidth() * static_cast<float>(std::log(clamped / kMinHz) / std::log(kMaxHz / kMinHz));
}

juce::Point<float> ResponseView::markerPosition(int band) const {
    const auto plot = plotArea();
    const auto value = [&](int b, const char* suffix) {
        return processor_.midiCc.valueFor(params::bandId(b, suffix));
    };
    const auto shapeFor = [&](int b) {
        return core::FilterShape{ value(b, params::kBypass) < 0.5f,
                                  static_cast<core::FilterType>(params::effectiveType(static_cast<int>(value(b, params::kType)),
                                      static_cast<int>(value(b, params::kExtendedType)))),
                                  static_cast<core::FilterSlope>(static_cast<int>(value(b, params::kSlope))),
                                  displayResonance(b), value(b, params::kWidth) };
    };
    const double hostRate = processor_.getSampleRate() > 0.0 ? processor_.getSampleRate() : kFallbackSampleRate;
    const double filterRate = hostRate * core::Oversampler::kFactor;
    const double cutA = std::clamp(displayCutoff(0), kMinHz, kMaxHz);
    const double cutB = std::clamp(displayCutoff(1), kMinHz, kMaxHz);
    const double cutoff = band == 0 ? cutA : cutB;
    const bool parallel = processor_.midiCc.valueFor("routing") > 0.5f;
    const double blend = processor_.midiCc.valueFor("parallel_blend");
    const auto a = core::MultiModeFilter::responseAt(shapeFor(0), cutA, cutoff, filterRate);
    const auto b = core::MultiModeFilter::responseAt(shapeFor(1), cutB, cutoff, filterRate);
    const double mag = std::abs(parallel ? a + blend * (b - a) : a * b);
    const auto db = static_cast<float>(juce::Decibels::gainToDecibels(mag, static_cast<double>(kMinDb)));
    const float y = juce::jmap(juce::jlimit(kMinDb, kMaxDb, db), kMaxDb, kMinDb, plot.getY(), plot.getBottom());
    return { xForHz(cutoff), y };
}

// Before the first processed block there is no modulated cutoff yet, so show the sweep or knob value.
double ResponseView::displayCutoff(int band) const {
    const double modulated = processor_.displayCutoffs[static_cast<size_t>(band)].load();
    if (modulated > 0.0) {
        return modulated;
    }
    const auto sweep = processor_.currentSweepSettings();
    if (core::AutoSweep::appliesToBand(sweep, band)) {
        return core::AutoSweep::valueAt(sweep, band, processor_.displaySweepPhase.load()).cutoffHz;
    }
    return processor_.midiCc.valueFor(params::bandId(band, params::kCutoff));
}

float ResponseView::displayResonance(int band) const {
    const auto sweep = processor_.currentSweepSettings();
    if (core::AutoSweep::appliesToBand(sweep, band)) {
        const float modulated = processor_.displayResonances[static_cast<size_t>(band)].load();
        if (modulated >= 0.0f) {
            return modulated;
        }
        return core::AutoSweep::valueAt(sweep, band, processor_.displaySweepPhase.load()).resonance;
    }
    return processor_.midiCc.valueFor(params::bandId(band, params::kResonance));
}

void ResponseView::mouseDown(const juce::MouseEvent& event) {
    const auto distanceTo = [&](int band) { return event.position.getDistanceFrom(markerPosition(band)); };
    if (event.mods.isPopupMenu() || event.mods.isAltDown()) {
        const int band = distanceTo(0) <= distanceTo(1) ? 0 : 1;
        showParamLockMenu(*this, processor_.parameters,
                          { params::bandId(band, params::kCutoff), params::bandId(band, params::kResonance) },
                          band == 0 ? "Filter A cutoff and resonance" : "Filter B cutoff and resonance");
        return;
    }
    if (processor_.midiCc.valueFor(params::kMasterBypass) > 0.5f)
        return;
    // Auto Sweep overrides a swept band's cutoff and resonance, so a click moves only a band it leaves free.
    const auto sweep = processor_.currentSweepSettings();
    const auto isBypassed = [&](int band) {
        return processor_.midiCc.valueFor(params::bandId(band, params::kBypass)) > 0.5f;
    };
    const auto isFree = [&](int band) { return !core::AutoSweep::appliesToBand(sweep, band); };
    if (!isFree(0) && !isFree(1))
        return;
    const auto isActiveFree = [&](int band) { return isFree(band) && !isBypassed(band); };
    int band = 0;
    if (isActiveFree(0) && isActiveFree(1))
        band = distanceTo(0) <= distanceTo(1) ? 0 : 1;
    else if (isActiveFree(0))
        band = 0;
    else if (isActiveFree(1))
        band = 1;
    else if (isFree(0) && isFree(1))
        band = distanceTo(0) <= distanceTo(1) ? 0 : 1;
    else
        band = isFree(0) ? 0 : 1;
    dragCutoff_ = processor_.parameters.getParameter(params::bandId(band, params::kCutoff));
    dragResonance_ = processor_.parameters.getParameter(params::bandId(band, params::kResonance));
    resonanceAtDragStart_ = dragResonance_->getValue();
    dragCutoff_->beginChangeGesture();
    dragResonance_->beginChangeGesture();
    mouseDrag(event);
}

void ResponseView::mouseDrag(const juce::MouseEvent& event) {
    if (dragCutoff_ == nullptr) {
        return;
    }
    const auto plot = plotArea();
    const float proportion = juce::jlimit(0.0f, 1.0f, (event.position.x - plot.getX()) / plot.getWidth());
    const auto hz = static_cast<float>(kMinHz * std::pow(kMaxHz / kMinHz, static_cast<double>(proportion)));
    dragCutoff_->setValueNotifyingHost(dragCutoff_->convertTo0to1(hz));
    const float resonance = resonanceAtDragStart_ - static_cast<float>(event.getDistanceFromDragStartY()) / kResonanceDragPixels;
    dragResonance_->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, resonance));
}

void ResponseView::mouseUp(const juce::MouseEvent&) {
    endDrag();
}

std::vector<float> ResponseView::labelledDecibels(juce::Rectangle<float> plot, const std::array<juce::Rectangle<float>, 2>& readouts) {
    std::vector<float> labelled;
    std::vector<juce::Rectangle<float>> taken;
    std::ranges::for_each(std::array{ 0.0f, 12.0f, -12.0f, -24.0f, -36.0f }, [&](float db) {
        const float y = juce::jmap(db, kMaxDb, kMinDb, plot.getY(), plot.getBottom());
        const juce::Rectangle<float> label{ plot.getX() + 3.0f, y + 1.0f, 50.0f, 12.0f };
        const bool touches = std::ranges::any_of(taken, [&](const auto& other) { return other.expanded(0.0f, 2.0f).intersects(label); })
            || std::ranges::any_of(readouts, [&](const auto& readout) { return readout.intersects(label); });
        if (touches || label.getBottom() > plot.getBottom())
            return;
        taken.push_back(label);
        labelled.push_back(db);
    });
    return labelled;
}

juce::Rectangle<float> ResponseView::readoutBounds(juce::Point<float> marker, float width, juce::Rectangle<float> plot,
                                                   juce::Rectangle<float> other) {
    constexpr float height = 16.0f;
    constexpr float offset = 10.0f;
    constexpr float pad = 2.0f;
    const float maxBottom = plot.getBottom() - 16.0f;
    const bool fitsRight = marker.x + offset + width <= plot.getRight();
    const float x = fitsRight ? marker.x + offset : marker.x - offset - width;
    const juce::Rectangle<float> beside{ juce::jlimit(plot.getX(), plot.getRight() - width, x),
                                         juce::jlimit(plot.getY(), std::max(plot.getY(), maxBottom - height), marker.y - height / 2.0f),
                                         width, height };
    if (!beside.intersects(other.expanded(pad)))
        return beside;
    const float below = other.getBottom() + pad;
    return beside.withY(below + height <= maxBottom ? below : std::max(plot.getY(), other.getY() - height - pad));
}

void ResponseView::paint(juce::Graphics& g) {
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(theme::kPanel);
    g.fillRoundedRectangle(bounds, 8.0f);
    g.setColour(theme::kPanelEdge);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 8.0f, 1.0f);

    const auto plot = plotArea();
    const auto yForMagnitude = [&](double magnitude) {
        const auto db = static_cast<float>(juce::Decibels::gainToDecibels(magnitude, static_cast<double>(kMinDb)));
        return juce::jmap(juce::jlimit(kMinDb, kMaxDb, db), kMaxDb, kMinDb, plot.getY(), plot.getBottom());
    };

    const auto value = [&](size_t band, const char* suffix) {
        return processor_.midiCc.valueFor(params::bandId(static_cast<int>(band), suffix));
    };
    const auto shapeFor = [&](size_t band) {
        return core::FilterShape{ value(band, params::kBypass) < 0.5f,
                                  static_cast<core::FilterType>(params::effectiveType(static_cast<int>(value(band, params::kType)),
                                      static_cast<int>(value(band, params::kExtendedType)))),
                                  static_cast<core::FilterSlope>(static_cast<int>(value(band, params::kSlope))),
                                  displayResonance(static_cast<int>(band)), value(band, params::kWidth) };
    };
    const std::array<core::FilterShape, 2> shapes{ shapeFor(0), shapeFor(1) };
    const std::array<double, 2> displayCutoffs{ displayCutoff(0), displayCutoff(1) };
    const std::array<juce::Colour, 2> accents{ theme::kAccentA, theme::kAccentB };
    const double hostRate = processor_.getSampleRate() > 0.0 ? processor_.getSampleRate() : kFallbackSampleRate;
    const double filterRate = hostRate * core::Oversampler::kFactor;

    const auto bandMagnitude = [&](size_t band, double hz) {
        return core::MultiModeFilter::magnitudeAt(shapes[band], displayCutoffs[band], hz, filterRate);
    };
    const bool parallel = processor_.midiCc.valueFor("routing") > 0.5f;
    const double blend = processor_.midiCc.valueFor("parallel_blend");
    const auto combinedMagnitude = [&](double hz) {
        const auto a = core::MultiModeFilter::responseAt(shapes[0], displayCutoffs[0], hz, filterRate);
        const auto b = core::MultiModeFilter::responseAt(shapes[1], displayCutoffs[1], hz, filterRate);
        return std::abs(parallel ? a + blend * (b - a) : a * b);
    };

    // The readouts go first, so the grid labels can skip any label that a readout covers.
    const juce::Font readoutFont(juce::FontOptions(12.0f, juce::Font::bold));
    std::array<juce::Point<float>, 2> markers;
    std::array<juce::String, 2> labels;
    std::array<juce::Rectangle<float>, 2> readouts;
    std::ranges::for_each(std::views::iota(size_t{0}, size_t{2}), [&](size_t band) {
        const double cutoff = juce::jlimit(kMinHz, kMaxHz, displayCutoffs[band]);
        markers[band] = { xForHz(cutoff), yForMagnitude(combinedMagnitude(cutoff)) };
        const int resPercent = juce::roundToInt(shapes[band].resonance * 100.0f);
        labels[band] = juce::String(band == 0 ? "A  " : "B  ")
            + params::formatHz(static_cast<float>(cutoff)) + "  (" + juce::String(resPercent) + "%)";
        const float width = juce::GlyphArrangement::getStringWidth(readoutFont, labels[band]) + 8.0f;
        readouts[band] = readoutBounds(markers[band], width, plot, band == 0 ? juce::Rectangle<float>{} : readouts[0]);
    });

    g.setFont(juce::FontOptions(11.5f));
    const std::array<std::pair<double, const char*>, 8> gridLines{ {
        { 50.0, "50" }, { 100.0, "100" }, { 200.0, "200" }, { 500.0, "500" },
        { 1000.0, "1k" }, { 2000.0, "2k" }, { 5000.0, "5k" }, { 10000.0, "10k" } } };
    std::ranges::for_each(gridLines, [&](const auto& line) {
        const float x = xForHz(line.first);
        g.setColour(theme::kPanelEdge);
        g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
        const juce::Rectangle<float> labelRect(x + 3.0f, plot.getBottom() - 14.0f, 44.0f, 14.0f);
        if (std::ranges::any_of(readouts, [&](const auto& readout) { return readout.intersects(labelRect); }))
            return;
        g.setColour(theme::kTextDim.withAlpha(0.82f));
        g.drawText(line.second, labelRect, juce::Justification::centredLeft);
    });
    const auto labelled = labelledDecibels(plot, readouts);
    std::ranges::for_each(std::array{ 12.0f, 0.0f, -12.0f, -24.0f, -36.0f }, [&](float db) {
        const float y = yForMagnitude(juce::Decibels::decibelsToGain(static_cast<double>(db)));
        g.setColour(db == 0.0f ? theme::kTrack : theme::kPanelEdge);
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
        if (std::ranges::find(labelled, db) == labelled.end())
            return;
        g.setColour(theme::kTextDim.withAlpha(0.88f));
        g.drawText((db > 0.0f ? "+" : "") + juce::String(juce::roundToInt(db)) + " dB",
                   juce::Rectangle<float>(plot.getX() + 3.0f, y + 1.0f, 52.0f, 13.0f), juce::Justification::centredLeft);
    });

    {
        const juce::Graphics::ScopedSaveState clipCurves(g);
        g.reduceClipRegion(plot.expanded(1.0f, 1.5f).getSmallestIntegerContainer());
        if (processor_.spectrumVisible.load(std::memory_order_relaxed)) {
            juce::Path spectrum;
            std::ranges::for_each(std::views::iota(size_t{0}, processor_.displaySpectrum.size()), [&](size_t bin) {
                const float magnitude = processor_.displaySpectrum[bin].load(std::memory_order_relaxed);
                const float db = juce::jlimit(-72.0f, 3.0f, juce::Decibels::gainToDecibels(magnitude, -72.0f));
                const float x = plot.getX() + static_cast<float>(bin) / static_cast<float>(processor_.displaySpectrum.size() - 1)
                    * plot.getWidth();
                const float y = juce::jmap(db, -72.0f, 3.0f, plot.getBottom(), plot.getY());
                if (bin == 0) spectrum.startNewSubPath(x, y);
                else spectrum.lineTo(x, y);
            });
            g.setColour(theme::kAccentSpectrum.withAlpha(0.82f));
            g.strokePath(spectrum, juce::PathStrokeType(1.4f));
        }

        const auto curve = [&](const auto& magnitudeAt) {
            juce::Path path;
            std::ranges::for_each(std::views::iota(0, kCurvePoints), [&](int point) {
                const double hz = kMinHz * std::pow(kMaxHz / kMinHz, point / static_cast<double>(kCurvePoints - 1));
                const juce::Point<float> position{ xForHz(hz), yForMagnitude(magnitudeAt(hz)) };
                if (point == 0) {
                    path.startNewSubPath(position);
                    return;
                }
                path.lineTo(position);
            });
            return path;
        };

        std::ranges::for_each(std::views::iota(size_t{0}, size_t{2}), [&](size_t band) {
            g.setColour(accents[band].withAlpha(shapes[band].enabled ? 0.5f : 0.15f));
            g.strokePath(curve([&](double hz) { return bandMagnitude(band, hz); }), juce::PathStrokeType(1.5f));
        });

        const juce::Path combined = curve(combinedMagnitude);
        juce::Path fill(combined);
        fill.lineTo(plot.getRight(), plot.getBottom());
        fill.lineTo(plot.getX(), plot.getBottom());
        fill.closeSubPath();
        g.setGradientFill(juce::ColourGradient(theme::kText.withAlpha(0.14f), 0.0f, plot.getY(),
                                               theme::kText.withAlpha(0.0f), 0.0f, plot.getBottom(), false));
        g.fillPath(fill);
        g.setColour(theme::kText);
        g.strokePath(combined, juce::PathStrokeType(2.0f));
    }

    g.setFont(readoutFont);
    const auto sweep = processor_.currentSweepSettings();
    std::ranges::for_each(std::views::iota(size_t{0}, size_t{2}), [&](size_t band) {
        const auto colour = accents[band].withAlpha(shapes[band].enabled ? 1.0f : 0.3f);
        g.setColour(colour);
        // A hollow marker shows a band that Auto Sweep drives. A drag does not move it.
        const auto dot = juce::Rectangle<float>(9.0f, 9.0f).withCentre(markers[band]);
        g.drawEllipse(dot.reduced(0.75f), 1.5f);
        if (!core::AutoSweep::appliesToBand(sweep, static_cast<int>(band)))
            g.fillEllipse(dot);
        g.setColour(theme::kPanel.withAlpha(0.85f));
        g.fillRoundedRectangle(readouts[band], 3.0f);
        g.setColour(colour);
        g.drawText(labels[band], readouts[band], juce::Justification::centred);
    });
}

SweepSlopeEditor::SweepSlopeEditor(OpenEdmFilterProcessor& processor)
    : processor_(processor) {
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    setTooltip("Drag start, curve, or end handles to shape cutoff and resonance sweeps. Double-click a curve handle to reset. Right-click a handle to lock.");
    startTimerHz(kRefreshHz);
}

SweepSlopeEditor::~SweepSlopeEditor() {
    stopTimer();
    endDrag();
}

const char* SweepSlopeEditor::parameterIdForHandle(Handle handle) noexcept {
    switch (handle) {
        case Handle::CutoffStart: return params::kSweepCutoffStart;
        case Handle::CutoffSlope: return params::kSweepCutoffSlope;
        case Handle::CutoffEnd: return params::kSweepCutoffEnd;
        case Handle::ResStart: return params::kSweepResStart;
        case Handle::ResSlope: return params::kSweepResSlope;
        case Handle::ResEnd: return params::kSweepResEnd;
        case Handle::None: break;
    }
    return nullptr;
}

juce::Rectangle<float> SweepSlopeEditor::plotArea() const {
    return getLocalBounds().toFloat().reduced(10.0f, 18.0f).withTrimmedTop(5.0f).withTrimmedBottom(18.0f);
}

float SweepSlopeEditor::yForHz(float hz) const {
    const double clamped = std::clamp(static_cast<double>(hz), kMinHz, kMaxHz);
    const auto norm = static_cast<float>(std::log(clamped / kMinHz) / std::log(kMaxHz / kMinHz));
    return yForNormalized(norm);
}

float SweepSlopeEditor::hzForY(float y) const {
    const float norm = normalizedForY(y);
    return static_cast<float>(kMinHz * std::pow(kMaxHz / kMinHz, static_cast<double>(norm)));
}

float SweepSlopeEditor::yForNormalized(float value) const {
    const auto plot = plotArea();
    return plot.getBottom() - std::clamp(value, 0.0f, 1.0f) * plot.getHeight();
}

float SweepSlopeEditor::normalizedForY(float y) const {
    const auto plot = plotArea();
    return std::clamp((plot.getBottom() - y) / std::max(1.0f, plot.getHeight()), 0.0f, 1.0f);
}

std::pair<float, float> SweepSlopeEditor::handlePhases(core::SweepMode mode, int bars) const {
    switch (mode) {
        case core::SweepMode::BarWindow:
        case core::SweepMode::BarMacro:
            return { 0.5f, 1.0f };
        case core::SweepMode::UpDown:
            return { 0.25f, 0.5f };
        case core::SweepMode::EveryBar: {
            const float oneBar = 1.0f / static_cast<float>(std::max(1, bars));
            return { 0.5f * oneBar, 1.0f };
        }
    }
    return { 0.5f, 1.0f };
}

juce::Point<float> SweepSlopeEditor::handlePosition(Handle handle, const core::AutoSweepSettings& settings) const {
    const auto plot = plotArea();
    const auto [midPhase, endPhase] = handlePhases(settings.mode, settings.bars);
    const auto xAt = [&](float phase) { return plot.getX() + phase * plot.getWidth(); };
    const auto samplePhase = [&](float phase) {
        return core::AutoSweep::valueAt(settings, 0, static_cast<double>( std::min(0.9999f, phase) ));
    };

    switch (handle) {
        case Handle::CutoffStart: return { xAt(0.0f), yForHz(settings.cutoffStartHz) };
        case Handle::CutoffSlope: return { xAt(midPhase), yForHz(samplePhase(midPhase).cutoffHz) };
        case Handle::CutoffEnd: return { xAt(endPhase), yForHz(settings.cutoffEndHz) };
        case Handle::ResStart: return { xAt(0.0f), yForNormalized(settings.resonanceStart) };
        case Handle::ResSlope: return { xAt(midPhase), yForNormalized(samplePhase(midPhase).resonance) };
        case Handle::ResEnd: return { xAt(endPhase), yForNormalized(settings.resonanceEnd) };
        case Handle::None: break;
    }
    return plot.getCentre();
}

SweepSlopeEditor::Handle SweepSlopeEditor::nearestHandle(juce::Point<float> position,
                                                         const core::AutoSweepSettings& settings) const {
    const std::array<Handle, 6> handles{
        Handle::CutoffStart, Handle::CutoffSlope, Handle::CutoffEnd,
        Handle::ResStart, Handle::ResSlope, Handle::ResEnd
    };
    return *std::ranges::min_element(handles, [&](Handle a, Handle b) {
        return position.getDistanceFrom(handlePosition(a, settings))
             < position.getDistanceFrom(handlePosition(b, settings));
    });
}

void SweepSlopeEditor::mouseDown(const juce::MouseEvent& event) {
    const auto settings = processor_.currentSweepSettings();
    const Handle nearest = nearestHandle(event.position, settings);
    if (event.mods.isPopupMenu() || event.mods.isAltDown()) {
        if (const char* id = parameterIdForHandle(nearest)) {
            const auto paramId = params::sweepId(processor_.currentSweepSlot(), id);
            showParamLockMenu(*this, processor_.parameters, { paramId }, {});
        }
        return;
    }
    activeHandle_ = nearest;
    if (const char* id = parameterIdForHandle(activeHandle_)) {
        dragSlot_ = processor_.currentSweepSlot();
        activeParameter_ = processor_.parameters.getParameter(params::sweepId(dragSlot_, id));
        if (activeParameter_ != nullptr) {
            slopeAtDragStart_ = activeParameter_->convertFrom0to1(activeParameter_->getValue());
            activeParameter_->beginChangeGesture();
            mouseDrag(event);
        }
    }
}

void SweepSlopeEditor::mouseDrag(const juce::MouseEvent& event) {
    if (activeParameter_ == nullptr) {
        return;
    }
    if (dragSlot_ != processor_.currentSweepSlot()) {
        endDrag();
        return;
    }
    const auto settings = processor_.currentSweepSettings();
    switch (activeHandle_) {
        case Handle::CutoffStart:
        case Handle::CutoffEnd: {
            const float hz = hzForY(event.position.y);
            activeParameter_->setValueNotifyingHost(activeParameter_->convertTo0to1(hz));
            break;
        }
        case Handle::ResStart:
        case Handle::ResEnd: {
            const float res = normalizedForY(event.position.y);
            activeParameter_->setValueNotifyingHost(activeParameter_->convertTo0to1(res));
            break;
        }
        case Handle::CutoffSlope: {
            const float normStart = normalizedForY(yForHz(settings.cutoffStartHz));
            const float normEnd = normalizedForY(yForHz(settings.cutoffEndHz));
            const float span = normEnd - normStart;
            float slope = slopeAtDragStart_ + static_cast<float>(event.getDistanceFromDragStartY()) / kSlopeDragPixels;
            if (std::abs(span) > 0.04f) {
                const float fraction = (normalizedForY(event.position.y) - normStart) / span;
                slope = core::AutoSweep::slopeFromMidpoint(fraction);
            }
            activeParameter_->setValueNotifyingHost(activeParameter_->convertTo0to1(std::clamp(slope, -1.0f, 1.0f)));
            break;
        }
        case Handle::ResSlope: {
            const float span = settings.resonanceEnd - settings.resonanceStart;
            float slope = slopeAtDragStart_ + static_cast<float>(event.getDistanceFromDragStartY()) / kSlopeDragPixels;
            if (std::abs(span) > 0.04f) {
                const float fraction = (normalizedForY(event.position.y) - settings.resonanceStart) / span;
                slope = core::AutoSweep::slopeFromMidpoint(fraction);
            }
            activeParameter_->setValueNotifyingHost(activeParameter_->convertTo0to1(std::clamp(slope, -1.0f, 1.0f)));
            break;
        }
        case Handle::None:
            break;
    }
}

void SweepSlopeEditor::mouseUp(const juce::MouseEvent&) {
    endDrag();
}

void SweepSlopeEditor::endDrag() {
    if (activeParameter_ != nullptr) {
        activeParameter_->endChangeGesture();
        activeParameter_ = nullptr;
    }
    activeHandle_ = Handle::None;
}

void SweepSlopeEditor::mouseDoubleClick(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() || event.mods.isAltDown()) return;
    const auto settings = processor_.currentSweepSettings();
    const float distCut = event.position.getDistanceFrom(handlePosition(Handle::CutoffSlope, settings));
    const float distRes = event.position.getDistanceFrom(handlePosition(Handle::ResSlope, settings));
    const char* id = distCut <= distRes ? params::kSweepCutoffSlope : params::kSweepResSlope;
    if (auto* param = processor_.parameters.getParameter(params::sweepId(processor_.currentSweepSlot(), id))) {
        param->beginChangeGesture();
        param->setValueNotifyingHost(param->convertTo0to1(0.0f));
        param->endChangeGesture();
    }
}

void SweepSlopeEditor::paint(juce::Graphics& g) {
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(theme::kBackground.brighter(0.04f));
    g.fillRoundedRectangle(bounds, 6.0f);
    g.setColour(theme::kPanelEdge);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);

    const auto plot = plotArea();
    const auto settings = processor_.currentSweepSettings();
    const float activeAlpha = settings.enabled ? 1.0f : 0.45f;

    // Horizontal reference grid (25%, 50%, 75%)
    std::ranges::for_each(std::array{ 0.25f, 0.5f, 0.75f }, [&](float norm) {
        const float y = yForNormalized(norm);
        g.setColour(norm == 0.5f ? theme::kTrack.withAlpha(0.7f) : theme::kPanelEdge.withAlpha(0.5f));
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
    });

    // Vertical bar grid across the 1, 2, 4, 8, 16, 32 or 64 bar window
    const int bars = std::max(1, settings.bars);
    const int divisions = std::min(bars, 8);
    const int barsPerDivision = std::max(1, bars / divisions);
    g.setFont(juce::FontOptions(12.0f));
    std::ranges::for_each(std::views::iota(0, divisions + 1), [&](int div) {
        const float fraction = static_cast<float>(div) / static_cast<float>(divisions);
        const float x = plot.getX() + fraction * plot.getWidth();
        g.setColour(theme::kPanelEdge.withAlpha(0.65f));
        g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
        if (div < divisions) {
            const int barNumber = div * barsPerDivision + 1;
            g.setColour(theme::kTextDim.withAlpha(0.92f));
            g.drawText("B" + juce::String(barNumber),
                       juce::Rectangle<float>(x + 2.0f, plot.getBottom() + 1.0f, 40.0f, 15.0f),
                       juce::Justification::centredLeft);
        }
    });

    const auto buildCurve = [&](const auto& yAtPhase) {
        juce::Path path;
        std::ranges::for_each(std::views::iota(0, kSweepCurvePoints), [&](int i) {
            const float phase = static_cast<float>(i) / static_cast<float>(kSweepCurvePoints - 1);
            const double samplePhase = std::min(0.9999, static_cast<double>(phase));
            const juce::Point<float> pt{ plot.getX() + phase * plot.getWidth(), yAtPhase(samplePhase) };
            if (i == 0) {
                path.startNewSubPath(pt);
                return;
            }
            path.lineTo(pt);
        });
        return path;
    };

    const juce::Path cutoffPath = buildCurve([&](double phase) {
        return yForHz(core::AutoSweep::valueAt(settings, 0, phase).cutoffHz);
    });
    juce::Path cutoffFill(cutoffPath);
    cutoffFill.lineTo(plot.getRight(), plot.getBottom());
    cutoffFill.lineTo(plot.getX(), plot.getBottom());
    cutoffFill.closeSubPath();
    g.setGradientFill(juce::ColourGradient(theme::kAccentA.withAlpha(0.18f * activeAlpha), 0.0f, plot.getY(),
                                           theme::kAccentA.withAlpha(0.0f), 0.0f, plot.getBottom(), false));
    g.fillPath(cutoffFill);
    g.setColour(theme::kAccentA.withAlpha(activeAlpha));
    g.strokePath(cutoffPath, juce::PathStrokeType(2.0f));

    const juce::Path resPath = buildCurve([&](double phase) {
        return yForNormalized(core::AutoSweep::valueAt(settings, 0, phase).resonance);
    });
    g.setColour(theme::kAccentB.withAlpha(0.9f * activeAlpha));
    g.strokePath(resPath, juce::PathStrokeType(1.75f));

    const std::array envelopes{ settings.crush, settings.glitch };
    const std::array colours{ theme::kAccentFx, theme::kAccentB };
    for (size_t i = 0; i < envelopes.size(); ++i) {
        const auto path = buildCurve([&](double phase) {
            const float progress = core::AutoSweep::progressAt(settings.mode, settings.bars, phase);
            return yForNormalized(core::AutoSweep::envelopeAt(envelopes[i], progress));
        });
        g.setColour(colours[i].withAlpha(activeAlpha));
        g.strokePath(path, juce::PathStrokeType(1.5f));
    }

    // Live playhead across the multi-bar loop
    const float phase = std::clamp(processor_.displaySweepPhase.load(), 0.0f, 0.9999f);
    const float playheadX = plot.getX() + phase * plot.getWidth();
    const auto liveValue = core::AutoSweep::valueAt(settings, 0, static_cast<double>(phase));
    g.setColour(theme::kText.withAlpha(settings.enabled ? 0.65f : 0.2f));
    g.drawVerticalLine(juce::roundToInt(playheadX), plot.getY(), plot.getBottom());
    if (settings.enabled) {
        g.setColour(theme::kAccentA);
        g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre({ playheadX, yForHz(liveValue.cutoffHz) }));
        g.setColour(theme::kAccentB);
        g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre({ playheadX, yForNormalized(liveValue.resonance) }));
    }

    // Draw the 6 draggable handles (Start, Slope, End for Cutoff and Resonance)
    const auto drawHandle = [&](Handle handle, juce::Colour colour, bool isMidpoint) {
        const auto pos = handlePosition(handle, settings);
        const float radius = activeHandle_ == handle ? 5.5f : 4.5f;
        g.setColour(theme::kBackground);
        g.fillEllipse(juce::Rectangle<float>(radius * 2.0f + 2.0f, radius * 2.0f + 2.0f).withCentre(pos));
        g.setColour(colour.withAlpha(activeAlpha));
        if (isMidpoint) {
            g.drawEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(pos), 1.8f);
            g.fillEllipse(juce::Rectangle<float>(4.0f, 4.0f).withCentre(pos));
        } else {
            g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(pos));
        }
    };
    drawHandle(Handle::CutoffStart, theme::kAccentA, false);
    drawHandle(Handle::CutoffSlope, theme::kAccentA, true);
    drawHandle(Handle::CutoffEnd, theme::kAccentA, false);
    drawHandle(Handle::ResStart, theme::kAccentB, false);
    drawHandle(Handle::ResSlope, theme::kAccentB, true);
    drawHandle(Handle::ResEnd, theme::kAccentB, false);

    // Header overlay showing live bar, time signature, BPM and slope endpoints
    const auto headerBar = getLocalBounds().toFloat().reduced(8.0f, 2.0f).removeFromTop(16.0f);
    g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
    g.setColour(theme::kAccentA.withAlpha(activeAlpha));
    const juce::String cutSummary = "CUT " + params::formatHz(settings.cutoffStartHz) + " -> " + params::formatHz(settings.cutoffEndHz);
    g.drawText(cutSummary, headerBar.withWidth(185.0f), juce::Justification::centredLeft);

    g.setColour(theme::kAccentB.withAlpha(activeAlpha));
    const juce::String resSummary = "RES " + juce::String(juce::roundToInt(settings.resonanceStart * 100.0f)) + "% -> "
        + juce::String(juce::roundToInt(settings.resonanceEnd * 100.0f)) + "%";
    g.drawText(resSummary, headerBar.withTrimmedLeft(185.0f).withWidth(140.0f), juce::Justification::centredLeft);

    const auto signature = processor_.displayTimeSignature.load();
    const float currentBar = phase * static_cast<float>(bars) + 1.0f;
    const float bpm = processor_.displayBpm.load();
    g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
    g.setColour(theme::kText.withAlpha(activeAlpha));
    const juce::String clockSummary = "BAR " + juce::String(currentBar, 1) + "/" + juce::String(bars)
        + "  " + juce::String(signature.numerator) + "/" + juce::String(signature.denominator)
        + "  " + juce::String(juce::roundToInt(bpm)) + " BPM";
    g.drawText(clockSummary, getLocalBounds().toFloat().reduced(8.0f, 2.0f).removeFromBottom(17.0f), juce::Justification::centredRight);
}

SweepPanel::SweepPanel(OpenEdmFilterProcessor& processor)
    : processor_(processor),
      clockSync_(processor.parameters, params::kClockSync, "HOST SYNC", theme::kAccentOut),
      timeSig_(processor.parameters, params::kTimeSignature, {}, theme::kAccentOut),
      bars_(processor.parameters, params::kSweepBars, {}, theme::kAccentA),
      barsLabel_({}, "BARS"),
      mode_(processor.parameters, params::kSweepMode, {}, theme::kAccentA),
      target_(processor.parameters, params::kSweepTarget, {}, theme::kAccentA),
      tempo_(processor.parameters, params::kTempoBpm, "Tempo", theme::kAccentOut),
      slopeEditor_(processor),
      cutoffStart_(processor.parameters, params::kSweepCutoffStart, "Start", theme::kAccentA),
      cutoffEnd_(processor.parameters, params::kSweepCutoffEnd, "End", theme::kAccentA),
      cutoffSlope_(processor.parameters, params::kSweepCutoffSlope, "Slope", theme::kAccentA),
      resStart_(processor.parameters, params::kSweepResStart, "Start", theme::kAccentB),
      resEnd_(processor.parameters, params::kSweepResEnd, "End", theme::kAccentB),
      resSlope_(processor.parameters, params::kSweepResSlope, "Slope", theme::kAccentB),
      sweepOn_(*processor.parameters.getParameter(params::kSweepEnabled), [this](float) { refresh(); }),
      sweepBypass_(*processor.parameters.getParameter(params::kSweepBypass), [this](float) { refresh(); }),
      slotWatcher_(*processor.parameters.getParameter(params::kSweepSlot), [this](float slot) {
          selectSlot(static_cast<int>(slot));
      }) {
    const std::array<const char*, 4> effectTitles{ "Start", "End", "Slope", "Onset" };
    for (size_t i = 0; i < effectKnobs_.size(); ++i) {
        const auto colour = i < 4 ? theme::kAccentFx : theme::kAccentB;
        effectKnobs_[i] = std::make_unique<Knob>(processor.parameters, params::kSweepEffectIds[i], effectTitles[i % 4], colour);
        addAndMakeVisible(*effectKnobs_[i]);
    }
    effectKnobs_[3]->setTooltip("Sweep position where the bitcrush starts to move from Start to End.");
    effectKnobs_[7]->setTooltip("Sweep position where the glitch starts to move from Start to End.");
    clockSync_.setTooltip("Follows the host tempo and time signature. Turn off to use TEMPO and the signature menu.");
    timeSig_.setTooltip("Host uses the host time signature while HOST SYNC is on. Without HOST SYNC, Host is 4/4.");
    // The sweep bypass parameter has no button but still stops the sweep. Turning the sweep on clears it.
    enabled_.setComponentID(params::kSweepEnabled);
    enabled_.setTitle("Auto Sweep");
    enabled_.setTooltip("Enable or pause the tempo-synced multi-bar Auto Sweep.");
    enabled_.setColour(juce::TextButton::buttonOnColourId, theme::kAccentA);
    enabled_.onClick = [this] {
        const bool isRunning = enabled_.getToggleState();
        processor_.midiCc.clearOverride(params::kSweepEnabled);
        if (!isRunning)
            processor_.midiCc.clearOverride(params::kSweepBypass);
        sweepOn_.setValueAsCompleteGesture(isRunning ? 0.0f : 1.0f);
        if (!isRunning)
            sweepBypass_.setValueAsCompleteGesture(0.0f);
        refresh();
    };
    for (size_t i = 0; i < slotButtons_.size(); ++i) {
        auto& button = slotButtons_[i];
        button.setButtonText("SLOT " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + i)));
        button.setTitle("Sweep slot " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + i)));
        button.setColour(juce::TextButton::buttonOnColourId, theme::kAccentA);
        button.setTooltip("Auto Mode: select and edit this sweep slot. Automate Auto Mode in your DAW.");
        button.onClick = [this, i] {
            processor_.midiCc.clearOverride(params::kSweepSlot);
            slotWatcher_.setValueAsCompleteGesture(static_cast<float>(i));
            selectSlot(static_cast<int>(i));
        };
        addAndMakeVisible(button);
    }
    barsLabel_.setFont(juce::FontOptions(12.5f, juce::Font::bold));
    barsLabel_.setColour(juce::Label::textColourId, theme::kText);
    barsLabel_.setJustificationType(juce::Justification::centredRight);
    barsLabel_.setBorderSize({ 1, 1, 1, 1 });
    slopePresetBox_.setComponentID("sweepPreset");
    slopePresetBox_.setTitle("Sweep preset");
    slopePresetBox_.setTooltip("Load a sweep trajectory preset into the selected Auto Sweep slot.");
    slopePresetBox_.setTextWhenNothingSelected("Sweep Preset...");
    openedm::presets::populateComboMenu(slopePresetBox_, openedm::presets::sweepSlopePresets(), false);
    slopePresetBox_.setColour(juce::ComboBox::outlineColourId, theme::kAccentA);
    slopePresetBox_.onChange = [this] {
        const int idx = slopePresetBox_.getSelectedId() - 1;
        const auto& presets = openedm::presets::sweepSlopePresets();
        if (idx >= 0 && idx < static_cast<int>(presets.size())) {
            processor_.editParameters([&] {
                openedm::presets::applyPartial(presets[static_cast<size_t>(idx)], processor_.parameters,
                                               [this](const juce::String& id) { return processor_.isParamLocked(id); });
            }, "Sweep preset");
        }
    };

    std::ranges::for_each(std::initializer_list<juce::Component*>{
                              &enabled_, &clockSync_, &timeSig_, &barsLabel_, &bars_, &mode_, &target_, &slopePresetBox_,
                              &tempo_, &slopeEditor_, &cutoffStart_, &cutoffEnd_, &cutoffSlope_,
                              &resStart_, &resEnd_, &resSlope_ },
                          [this](juce::Component* control) { addAndMakeVisible(control); });
    enabled_.addMouseListener(this, false);
    for (auto& button : slotButtons_)
        button.addMouseListener(this, false);
    slotWatcher_.sendInitialUpdate();
    refresh();
}

SweepPanel::~SweepPanel() {
    enabled_.removeMouseListener(this);
    for (auto& button : slotButtons_)
        button.removeMouseListener(this);
}

void SweepPanel::mouseDown(const juce::MouseEvent& event) {
    if (!(event.mods.isPopupMenu() || event.mods.isAltDown()))
        return;
    if (event.eventComponent == &enabled_) {
        showParamLockMenu(enabled_, processor_.parameters, { params::kSweepEnabled, params::kSweepBypass }, "Auto Sweep");
        return;
    }
    for (auto& button : slotButtons_) {
        if (event.eventComponent == &button) {
            showParamLockMenu(button, processor_.parameters, { params::kSweepSlot }, "Auto Mode");
            return;
        }
    }
}

void SweepPanel::refreshMidiCc() {
    selectSlot(processor_.currentSweepSlot());
}

void SweepPanel::refresh() {
    const auto isOn = [this](const char* id) {
        const auto* raw = processor_.parameters.getRawParameterValue(id);
        const float value = processor_.midiCc.valueFor(raw);
        // The attachment can call refresh before APVTS updates its cached value.
        return (!juce::approximatelyEqual(value, raw->load()) ? value : processor_.parameters.getParameter(id)->getValue()) > 0.5f;
    };
    const bool isAllBypassed = isOn(params::kMasterBypass);
    const bool isRunning = isOn(params::kSweepEnabled) && !isOn(params::kSweepBypass);
    const bool isHostTempo = isOn(params::kClockSync) && processor_.displayHostTempo.load();
    enabled_.setToggleState(isRunning, juce::dontSendNotification);
    // The clock also sets the LFO and step rates. The slope editor dims its own curves.
    const std::array<juce::Component*, 5> clockAndEditor{ &enabled_, &clockSync_, &timeSig_, &tempo_, &slopeEditor_ };
    std::ranges::for_each(getChildren(), [&](juce::Component* control) {
        const bool isTempoUnused = control == &tempo_ && isHostTempo;
        const bool isSweepUnused = !isRunning && std::ranges::find(clockAndEditor, control) == clockAndEditor.end();
        const auto* ownHint = isTempoUnused ? kHostTempoHint : kSweepOffHint;
        setInactive(*control, isAllBypassed || isTempoUnused || isSweepUnused, isAllBypassed ? kAllBypassHint : ownHint);
    });

    const juce::String hostBpm(processor_.displayBpm.load(), 1);
    const auto caption = isHostTempo ? "Host " + hostBpm + " BPM" : juce::String("Clock");
    if (caption != clockCaption_) {
        clockCaption_ = caption;
        repaint(clockArea_);
    }
}

void SweepPanel::selectSlot(int slot) {
    slot = std::clamp(slot, 0, 3);
    if (slot == selectedSlot_) return;
    selectedSlot_ = slot;
    slopeEditor_.endDrag();
    auto& state = processor_.parameters;
    bars_.bind(state, params::sweepId(slot, params::kSweepBars));
    mode_.bind(state, params::sweepId(slot, params::kSweepMode));
    target_.bind(state, params::sweepId(slot, params::kSweepTarget));
    const std::array<Knob*, 6> knobs{ &cutoffStart_, &cutoffEnd_, &cutoffSlope_, &resStart_, &resEnd_, &resSlope_ };
    for (size_t i = 0; i < knobs.size(); ++i) knobs[i]->bind(state, params::sweepId(slot, params::kSweepFilterIds[i + 3]));
    for (size_t i = 0; i < effectKnobs_.size(); ++i) effectKnobs_[i]->bind(state, params::sweepId(slot, params::kSweepEffectIds[i]));
    for (size_t i = 0; i < slotButtons_.size(); ++i) slotButtons_[i].setToggleState(static_cast<int>(i) == slot, juce::dontSendNotification);
    slopePresetBox_.setSelectedId(0, juce::dontSendNotification);
    repaint();
}

void SweepPanel::paint(juce::Graphics& g) {
    drawPanel(g, getLocalBounds(), kSweepTitle, theme::kAccentA);
    drawCaption(g, clockArea_, clockCaption_);
    drawCaption(g, editorArea_, "Slope editor (drag start / curve / end)");
    drawCaption(g, cutoffArea_, "Cutoff sweep");
    drawCaption(g, resArea_, "Resonance sweep");
    drawCaption(g, crushArea_, "Bitcrush mix / sweep onset");
    drawCaption(g, glitchArea_, "Glitch mix / beat repeat");
}

void SweepPanel::resized() {
    auto bounds = getLocalBounds().reduced(12, 6);
    // The slot buttons share the title row, so each knob row below keeps 62 px.
    auto header = bounds.removeFromTop(40);
    const int gap = header.getWidth() >= 1100 ? 8 : 5;
    slopePresetBox_.setBounds(header.removeFromRight(128).withSizeKeepingCentre(128, 36));
    header.removeFromRight(gap);
    target_.setBounds(header.removeFromRight(88));
    header.removeFromRight(gap);
    mode_.setBounds(header.removeFromRight(100));
    header.removeFromRight(gap);
    bars_.setBounds(header.removeFromRight(88));
    header.removeFromRight(4);
    barsLabel_.setBounds(header.removeFromRight(36));
    const auto titleFont = juce::Font(juce::FontOptions(13.0f, juce::Font::bold));
    header.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(titleFont, juce::String(kSweepTitle).toUpperCase()) + 22);
    header.removeFromLeft(gap);
    enabled_.setBounds(header.removeFromLeft(96).withSizeKeepingCentre(96, 36));
    header.removeFromLeft(gap);
    std::ranges::for_each(slotButtons_, [&](juce::TextButton& button) {
        button.setBounds(header.removeFromLeft(64).withSizeKeepingCentre(64, 36));
        header.removeFromLeft(5);
    });

    bounds.removeFromTop(6);
    clockArea_ = bounds.removeFromLeft(90);
    bounds.removeFromLeft(kSectionGap);
    editorArea_ = bounds.removeFromLeft(400);
    bounds.removeFromLeft(kSectionGap);
    auto filters = bounds.removeFromTop((bounds.getHeight() - 8) / 2);
    bounds.removeFromTop(8);
    cutoffArea_ = filters.removeFromLeft((filters.getWidth() - kSectionGap) / 2);
    filters.removeFromLeft(kSectionGap);
    resArea_ = filters;
    crushArea_ = bounds.removeFromLeft((bounds.getWidth() - kSectionGap) / 2);
    bounds.removeFromLeft(kSectionGap);
    glitchArea_ = bounds;

    auto clock = clockArea_.withTrimmedTop(kCaptionHeight);
    clockSync_.setBounds(clock.removeFromTop(36));
    clock.removeFromTop(4);
    timeSig_.setBounds(clock.removeFromTop(36));
    clock.removeFromTop(4);
    tempo_.setBounds(clock);
    slopeEditor_.setBounds(editorArea_.withTrimmedTop(kCaptionHeight));
    layoutRow(cutoffArea_.withTrimmedTop(kCaptionHeight), { &cutoffStart_, &cutoffEnd_, &cutoffSlope_ });
    layoutRow(resArea_.withTrimmedTop(kCaptionHeight), { &resStart_, &resEnd_, &resSlope_ });
    layoutRow(crushArea_.withTrimmedTop(kCaptionHeight), { effectKnobs_[0].get(), effectKnobs_[1].get(), effectKnobs_[2].get(), effectKnobs_[3].get() });
    layoutRow(glitchArea_.withTrimmedTop(kCaptionHeight), { effectKnobs_[4].get(), effectKnobs_[5].get(), effectKnobs_[6].get(), effectKnobs_[7].get() });
}

BandPanel::BandPanel(Apvts& state, int band)
    : title_(band == 0 ? "Filter A" : "Filter B"),
      accent_(band == 0 ? theme::kAccentA : theme::kAccentB),
      bypass_(state, params::bandId(band, params::kBypass), "BYPASS", theme::kBypassEngaged,
              band == 0 ? "Bypass Filter A" : "Bypass Filter B"),
      type_(state, band, accent_),
      slope_(state, params::bandId(band, params::kSlope), {}, accent_),
      cutoff_(state, params::bandId(band, params::kCutoff), "Cutoff", accent_),
      resonance_(state, params::bandId(band, params::kResonance), "Resonance", accent_),
      width_(state, params::bandId(band, params::kWidth), "Width", accent_),
      lfoShape_(state, params::bandId(band, params::kLfoShape), "Shape", accent_),
      lfoRate_(state, params::bandId(band, params::kLfoRate), "Rate", accent_),
      lfoDepth_(state, params::bandId(band, params::kLfoDepth), "Depth", accent_),
      envSource_(state, params::bandId(band, params::kEnvSource), "Source", accent_),
      envAttack_(state, params::bandId(band, params::kEnvAttack), "Attack", accent_),
      envRelease_(state, params::bandId(band, params::kEnvRelease), "Release", accent_),
      envDepth_(state, params::bandId(band, params::kEnvDepth), "Depth", accent_),
      envListen_(state, params::bandId(band, params::kEnvInput), "Listen", accent_),
      bypassValue_(*state.getRawParameterValue(params::bandId(band, params::kBypass))),
      masterBypassValue_(*state.getRawParameterValue(params::kMasterBypass)),
      typeValue_(*state.getRawParameterValue(params::bandId(band, params::kType))),
      extTypeValue_(*state.getRawParameterValue(params::bandId(band, params::kExtendedType))),
      resoValue_(*state.getRawParameterValue(params::bandId(band, params::kResonance))),
      lfoDepthValue_(*state.getRawParameterValue(params::bandId(band, params::kLfoDepth))),
      envDepthValue_(*state.getRawParameterValue(params::bandId(band, params::kEnvDepth))) {
    std::ranges::for_each(std::initializer_list<juce::Component*>{
                              &bypass_, &type_, &slope_, &cutoff_, &resonance_, &width_, &lfoShape_, &lfoRate_,
                              &lfoDepth_, &envSource_, &envAttack_, &envRelease_, &envDepth_, &envListen_ },
                          [this](juce::Component* control) { addAndMakeVisible(control); });
    envListen_.setTooltip("Envelope input. Main follows this track. Sidechain follows the other track, or this track when no sidechain is connected.");
    envSource_.setTooltip("The envelope follows the input level around this frequency.");
    refresh(false);
}

void BandPanel::refresh(bool isSweepDriven, const MidiCcMapping* mapping) {
    const auto value = [mapping](const auto& raw) { return mapping != nullptr ? mapping->valueFor(&raw) : raw.load(); };
    const bool isAllBypassed = value(masterBypassValue_) > 0.5f;
    const bool isBypassed = value(bypassValue_) > 0.5f;
    const int effType = params::effectiveType(juce::roundToInt(value(typeValue_)), juce::roundToInt(value(extTypeValue_)));
    const bool isWidthUnused = (effType == 0 || effType == 1) && !isSweepDriven && value(resoValue_) <= 0.0005f;
    const bool isLfoOff = std::abs(value(lfoDepthValue_)) <= 0.0005f;
    const bool isEnvOff = std::abs(value(envDepthValue_)) <= 0.0005f;
    std::ranges::for_each(getChildren(), [&](juce::Component* control) {
        const bool isBandOff = isBypassed && control != &bypass_;
        const bool isDriven = isSweepDriven && (control == &cutoff_ || control == &resonance_);
        const bool isUnusedWidth = control == &width_ && isWidthUnused;
        const bool isUnusedLfo = isLfoOff && (control == &lfoShape_ || control == &lfoRate_);
        const bool isUnusedEnv = isEnvOff && (control == &envListen_ || control == &envSource_
                                              || control == &envAttack_ || control == &envRelease_);
        juce::String ownHint;
        if (isBandOff)
            ownHint = kBandBypassHint;
        else if (isDriven)
            ownHint = kSweepDrivenHint;
        else if (isUnusedWidth)
            ownHint = "Turn up Resonance (or choose Band Pass / Notch / Shelf / Bell) to use Width.";
        else if (isUnusedLfo)
            ownHint = "Turn LFO Depth away from 0% to use this control.";
        else if (isUnusedEnv)
            ownHint = "Turn Envelope Depth away from 0% to use this control.";
        setInactive(*control, isAllBypassed || ownHint.isNotEmpty(), isAllBypassed ? kAllBypassHint : ownHint);
    });
}

void BandPanel::paint(juce::Graphics& g) {
    drawPanel(g, getLocalBounds(), title_, accent_);
    drawCaption(g, filterArea_, "Filter");
    drawCaption(g, lfoArea_, "LFO / tempo sync");
    drawCaption(g, envelopeArea_, "Envelope follower");
}

void BandPanel::resized() {
    const bool compact = getHeight() < 220;
    auto bounds = getLocalBounds().reduced(compact ? 8 : 12, compact ? 4 : 6);
    auto header = bounds.removeFromTop(compact ? 36 : 42);
    slope_.setBounds(header.removeFromRight(76));
    header.removeFromRight(6);
    type_.setBounds(header.removeFromRight(132).withSizeKeepingCentre(132, 36));
    header.removeFromRight(6);
    bypass_.setBounds(header.removeFromRight(68));

    bounds.removeFromTop(compact ? 2 : 6);
    auto topRow = bounds.removeFromTop(bounds.getHeight() / 2);
    filterArea_ = topRow.removeFromLeft(topRow.getWidth() * 3 / 5);
    topRow.removeFromLeft(kSectionGap);
    lfoArea_ = topRow;
    envelopeArea_ = compact ? bounds : bounds.withTrimmedTop(4);

    layoutRow(filterArea_.withTrimmedTop(kCaptionHeight), { &cutoff_, &resonance_, &width_ });
    auto lfoControls = lfoArea_.withTrimmedTop(kCaptionHeight);
    lfoShape_.setBounds(lfoControls.removeFromLeft(86));
    lfoControls.removeFromLeft(3);
    lfoRate_.setBounds(lfoControls.removeFromLeft(66));
    lfoControls.removeFromLeft(3);
    lfoDepth_.setBounds(lfoControls);
    layoutRow(envelopeArea_.withTrimmedTop(kCaptionHeight), { &envListen_, &envSource_, &envAttack_, &envRelease_, &envDepth_ });
}

StepGrid::StepGrid(Apvts& state, int band, juce::Colour accent)
    : state_(state),
      band_(band),
      accent_(accent),
      length_(*state.getParameter(params::bandId(band, "step_length"))),
      lengthWatcher_(length_, [this](float) { repaint(); }) {
    setComponentID(params::bandId(band, "step_grid"));
    setTitle(juce::String(band == 0 ? "Filter A" : "Filter B") + " step values");
    setTooltip("Drag across the bars to draw step values. Double-click a bar to reset it to 0.");
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    std::ranges::for_each(std::views::iota(size_t{ 0 }, values_.size()), [&](size_t step) {
        values_[step] = state.getParameter(params::bandId(band, "step_") + juce::String(step + 1));
        stepAttachments_.push_back(std::make_unique<juce::ParameterAttachment>(*values_[step], [this](float) { repaint(); }));
    });
}

StepGrid::~StepGrid() {
    std::ranges::for_each(std::views::iota(size_t{ 0 }, isDrawing_.size()), [&](size_t step) {
        if (isDrawing_[step])
            stepAttachments_[step]->endGesture();
        isDrawing_[step] = false;
    });
}

void StepGrid::refreshMidiCc(const MidiCcMapping& mapping) {
    std::array<float, 17> next{};
    for (size_t step = 0; step < values_.size(); ++step)
        next[step] = mapping.valueFor(values_[step]->paramID);
    next.back() = mapping.valueFor(length_.paramID);
    if (next == displayedValues_) return;
    displayedValues_ = next;
    repaint();
}

void StepGrid::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() || event.mods.isAltDown()) {
        const auto area = getLocalBounds().toFloat().reduced(kStepGridInset);
        const int step = juce::jlimit(0, 15, static_cast<int>((event.position.x - area.getX()) / area.getWidth() * 16.0f));
        auto* param = values_[static_cast<size_t>(step)];
        showParamLockMenu(*this, state_, { param->paramID }, param->getName(64));
        return;
    }
    lastStep_ = -1;
    mouseDrag(event);
}

void StepGrid::mouseDrag(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() || event.mods.isAltDown()) return;
    const auto area = getLocalBounds().toFloat().reduced(kStepGridInset);
    const float value = juce::jlimit(-1.0f, 1.0f, (area.getCentreY() - event.position.y) / (area.getHeight() * 0.5f));
    const int step = juce::jlimit(0, 15, static_cast<int>((event.position.x - area.getX()) / area.getWidth() * 16.0f));
    // A fast drag skips bars, so the bars between the last step and this one take the same value.
    const int from = lastStep_ < 0 ? step : lastStep_;
    std::ranges::for_each(std::views::iota(std::min(from, step), std::max(from, step) + 1), [&](int index) {
        const auto slot = static_cast<size_t>(index);
        if (!isDrawing_[slot])
            stepAttachments_[slot]->beginGesture();
        isDrawing_[slot] = true;
        stepAttachments_[slot]->setValueAsPartOfGesture(value);
    });
    lastStep_ = step;
}

void StepGrid::mouseUp(const juce::MouseEvent&) {
    std::ranges::for_each(std::views::iota(size_t{ 0 }, isDrawing_.size()), [&](size_t step) {
        if (isDrawing_[step])
            stepAttachments_[step]->endGesture();
        isDrawing_[step] = false;
    });
}

void StepGrid::mouseDoubleClick(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() || event.mods.isAltDown()) return;
    const auto area = getLocalBounds().toFloat().reduced(kStepGridInset);
    const int step = juce::jlimit(0, 15, static_cast<int>((event.position.x - area.getX()) / area.getWidth() * 16.0f));
    stepAttachments_[static_cast<size_t>(step)]->setValueAsCompleteGesture(0.0f);
}

void StepGrid::paint(juce::Graphics& g) {
    g.setColour(theme::kBackground.brighter(0.04f));
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 6.0f);
    g.setColour(theme::kPanelEdge);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 6.0f, 1.0f);
    const auto area = getLocalBounds().toFloat().reduced(kStepGridInset);
    const float centre = area.getCentreY();
    g.setColour(theme::kTrack);
    g.drawHorizontalLine(juce::roundToInt(centre), area.getX(), area.getRight());
    // Steps past the pattern length do not play, so they draw faint.
    const auto* processor = dynamic_cast<OpenEdmFilterProcessor*>(&state_.processor);
    const auto valueFor = [processor](const juce::RangedAudioParameter& parameter) {
        return processor != nullptr ? processor->midiCc.valueFor(parameter.paramID)
                                    : parameter.convertFrom0to1(parameter.getValue());
    };
    const int length = juce::roundToInt(valueFor(length_));
    const float width = area.getWidth() / 16.0f;
    std::ranges::for_each(std::views::iota(0, 16), [&](int step) {
        const auto* parameter = values_[static_cast<size_t>(step)];
        const float top = centre - valueFor(*parameter) * area.getHeight() * 0.5f;
        const float left = area.getX() + static_cast<float>(step) * width + 2.0f;
        g.setColour(accent_.withAlpha(step < length ? 0.9f : 0.25f));
        g.fillRect(juce::Rectangle<float>::leftTopRightBottom(left, std::min(top, centre) - 1.0f, left + width - 4.0f,
                                                              std::max(top, centre) + 1.0f));
    });
}

BandModulation::BandModulation(Apvts& state, int band)
    : title_(band == 0 ? "Filter A modulation" : "Filter B modulation"),
      accent_(band == 0 ? theme::kAccentA : theme::kAccentB),
      stepMode_(state, params::bandId(band, "step_mode"), "Mode", accent_),
      stepLength_(state, params::bandId(band, "step_length"), "Length", accent_),
      stepBeats_(state, params::bandId(band, "step_beats"), "Beats", accent_),
      stepPulses_(state, params::bandId(band, "step_pulses"), "Pulses", accent_),
      stepRotation_(state, params::bandId(band, "step_rotation"), "Rotate", accent_),
      stepDepth_(state, params::bandId(band, "step_depth"), "Depth", accent_),
      steps_(state, band, accent_),
      midiSource_(state, params::bandId(band, "midi_source"), "Source", accent_),
      midiCc_(state, params::bandId(band, "midi_cc"), "CC", accent_),
      midiDepth_(state, params::bandId(band, "midi_depth"), "Depth", accent_),
      laneDepth_(state, params::bandId(band, "lane2_depth"), "Depth", accent_),
      lanePhase_(state, params::bandId(band, "lane2_phase"), "Phase", accent_),
      laneOffset_(state, params::bandId(band, "lane2_offset"), "Offset", accent_),
      stepModeValue_(*state.getRawParameterValue(params::bandId(band, "step_mode"))),
      midiSourceValue_(*state.getRawParameterValue(params::bandId(band, "midi_source"))),
      bypassValue_(*state.getRawParameterValue(params::bandId(band, params::kBypass))) {
    std::ranges::for_each(std::initializer_list<juce::Component*>{
                              &stepMode_, &stepLength_, &stepBeats_, &stepPulses_, &stepRotation_, &stepDepth_, &steps_,
                              &midiSource_, &midiCc_, &midiDepth_, &laneDepth_, &lanePhase_, &laneOffset_ },
                          [this](juce::Component* control) { addAndMakeVisible(control); });
}

void BandModulation::paint(juce::Graphics& g) {
    drawPanel(g, getLocalBounds(), title_, accent_);
    drawCaption(g, stepsArea_, "Steps / Euclidean");
    drawCaption(g, gridArea_, "Step values (drag to draw)");
    drawCaption(g, midiArea_, "MIDI");
    drawCaption(g, laneArea_, "Right / side lane");
}

void BandModulation::resized() {
    auto bounds = getLocalBounds().reduced(12, 6).withTrimmedTop(26);
    stepsArea_ = bounds.removeFromTop(kCaptionHeight + kKnobHeight);
    bounds.removeFromTop(6);
    auto lower = bounds.removeFromBottom(kCaptionHeight + kKnobHeight);
    bounds.removeFromBottom(6);
    gridArea_ = bounds;
    midiArea_ = lower.removeFromLeft((lower.getWidth() - kSectionGap) / 2);
    lower.removeFromLeft(kSectionGap);
    laneArea_ = lower;
    layoutRow(stepsArea_.withTrimmedTop(kCaptionHeight), { &stepMode_, &stepLength_, &stepBeats_, &stepPulses_, &stepRotation_, &stepDepth_ });
    steps_.setBounds(gridArea_.withTrimmedTop(kCaptionHeight));
    layoutRow(midiArea_.withTrimmedTop(kCaptionHeight), { &midiSource_, &midiCc_, &midiDepth_ });
    layoutRow(laneArea_.withTrimmedTop(kCaptionHeight), { &laneDepth_, &lanePhase_, &laneOffset_ });
}

void BandModulation::refresh(bool isLinked, bool isAllBypassed, const MidiCcMapping* mapping) {
    const auto value = [mapping](const auto& raw) { return mapping != nullptr ? mapping->valueFor(&raw) : raw.load(); };
    // Step mode 0 is Off and 2 is Euclidean. MIDI source 0 is Off and 3 is CC.
    const bool isBypassed = value(bypassValue_) > 0.5f;
    const int stepMode = juce::roundToInt(value(stepModeValue_));
    const int midiSource = juce::roundToInt(value(midiSourceValue_));
    const std::array<juce::Component*, 4> stepControls{ &stepLength_, &stepBeats_, &stepRotation_, &stepDepth_ };
    const std::array<juce::Component*, 3> laneControls{ &laneDepth_, &lanePhase_, &laneOffset_ };
    // The hint says what turns a control on. It is empty while the control has an effect.
    const auto ownHint = [&](juce::Component* control) -> juce::String {
        if (isBypassed)
            return kBandBypassHint;
        if (stepMode == 0 && std::ranges::find(stepControls, control) != stepControls.end())
            return "Choose Steps or Euclidean mode to use this control.";
        if (control == &stepPulses_ && stepMode != 2)
            return "Choose Euclidean mode to use pulses.";
        if (control == &steps_ && stepMode != 1)
            return "Choose Steps mode to use the step values.";
        if (control == &midiCc_ && midiSource != 3)
            return "Choose CC as the MIDI source to use this control.";
        if (control == &midiDepth_ && midiSource == 0)
            return "Choose a MIDI source to use this control.";
        if (isLinked && std::ranges::find(laneControls, control) != laneControls.end())
            return "Choose Left/Right or Mid/Side channels to use the second lane.";
        return {};
    };
    const juce::String allBypassHint(kAllBypassHint);
    std::ranges::for_each(getChildren(), [&](juce::Component* control) {
        const auto hint = ownHint(control);
        setInactive(*control, isAllBypassed || hint.isNotEmpty(), isAllBypassed ? allBypassHint : hint);
    });
}

ModulationPage::ModulationPage(Apvts& state)
    : routing_(state, "routing", "Routing", theme::kAccentFx),
      blend_(state, "parallel_blend", "A/B Blend", theme::kAccentFx),
      channels_(state, "stereo_mode", "Channels", theme::kAccentFx),
      fmShape_(state, "fm_shape", "FM Wave", theme::kAccentFx),
      fmTarget_(state, "fm_target", "FM Target", theme::kAccentFx),
      bandA_(state, 0),
      bandB_(state, 1),
      routingValue_(*state.getRawParameterValue("routing")),
      channelsValue_(*state.getRawParameterValue("stereo_mode")),
      masterBypassValue_(*state.getRawParameterValue(params::kMasterBypass)),
      fmDepthValue_(*state.getRawParameterValue(params::kFmDepth)) {
    setComponentID("modulationPage");
    std::ranges::for_each(std::initializer_list<juce::Component*>{ &routing_, &blend_, &channels_, &fmShape_, &fmTarget_, &bandA_, &bandB_ },
                          [this](juce::Component* control) { addAndMakeVisible(control); });
    refresh();
}

void ModulationPage::paint(juce::Graphics& g) {
    drawPanel(g, globalArea_, "Routing, FM and channels", theme::kAccentFx);
}

void ModulationPage::resized() {
    auto bounds = getLocalBounds();
    globalArea_ = bounds.removeFromTop(98);
    bounds.removeFromTop(4);
    bandA_.setBounds(bounds.removeFromLeft((bounds.getWidth() - 4) / 2));
    bounds.removeFromLeft(4);
    bandB_.setBounds(bounds);
    const auto row = globalArea_.reduced(12, 6).withTrimmedTop(24);
    layoutRow(row.withWidth(juce::jmin(row.getWidth(), 820)), { &routing_, &blend_, &channels_, &fmShape_, &fmTarget_ });
}

void ModulationPage::refresh(const MidiCcMapping* mapping) {
    const auto value = [mapping](const auto& raw) { return mapping != nullptr ? mapping->valueFor(&raw) : raw.load(); };
    const bool isAllBypassed = value(masterBypassValue_) > 0.5f;
    const bool isSerial = value(routingValue_) < 0.5f;
    const bool isFmOff = value(fmDepthValue_) <= 0.0005f;
    std::ranges::for_each(std::initializer_list<juce::Component*>{ &routing_, &blend_, &channels_, &fmShape_, &fmTarget_ },
                          [&](juce::Component* control) {
        const bool isBlendUnused = control == &blend_ && isSerial;
        const bool isFmUnused = isFmOff && (control == &fmShape_ || control == &fmTarget_);
        const juce::String ownHint = isBlendUnused
            ? "Choose Parallel routing to use the blend."
            : (isFmUnused ? "Turn up FM Depth on the Effects strip to use this control." : juce::String{});
        setInactive(*control, isAllBypassed || ownHint.isNotEmpty(), isAllBypassed ? kAllBypassHint : ownHint);
    });
    const bool isLinked = value(channelsValue_) < 0.5f;
    bandA_.refresh(isLinked, isAllBypassed, mapping);
    bandB_.refresh(isLinked, isAllBypassed, mapping);
}

EffectsPanel::EffectsPanel(OpenEdmFilterProcessor& processor)
    : processor_(processor),
      inputGain_(processor.parameters, params::kInputGain, "Gain", theme::kAccentOut),
      subPreserve_(processor.parameters, params::kSubPreserve, "Sub Keep", theme::kAccentOut),
      drive_(processor.parameters, params::kDrive, "Amount", theme::kAccentFx),
      drivePosition_(processor.parameters, params::kDrivePosition, "Drive Pos", theme::kAccentFx),
      analogDrift_(processor.parameters, params::kAnalogDrift, "Drift", theme::kAccentFx),
      crushRate_(processor.parameters, params::kCrushRate, "Rate", theme::kAccentFx),
      crushBits_(processor.parameters, params::kCrushBits, "Bits", theme::kAccentFx),
      crushMix_(processor.parameters, params::kCrushMix, "Mix", theme::kAccentFx),
      crushPosition_(processor.parameters, params::kCrushPosition, "Crush Pos", theme::kAccentFx),
      crushLink_(processor.parameters, params::kCrushLink, "LINK A", theme::kAccentFx, "Link crush rate to Filter A"),
      ringFrequency_(processor.parameters, params::kRingFrequency, "Freq", theme::kAccentFx),
      ringMix_(processor.parameters, params::kRingMix, "Mix", theme::kAccentFx),
      fmRate_(processor.parameters, params::kFmRate, "Rate", theme::kAccentFx),
      fmDepth_(processor.parameters, params::kFmDepth, "Depth", theme::kAccentFx),
      stereoSpread_(processor.parameters, params::kStereoSpread, "Spread", theme::kAccentFx),
      mix_(processor.parameters, params::kMix, "Dry/Wet", theme::kAccentOut),
      output_(processor.parameters, params::kOutput, "Gain", theme::kAccentOut),
      ceiling_(processor.parameters, params::kCeiling, "Ceiling", theme::kAccentOut),
      limiter_(processor.parameters, params::kLimiter, "LIMIT", theme::kAccentOut),
      sections_{ { { "Input", theme::kAccentOut, 22, {} },
                   { "Drive", theme::kAccentFx, 29, {} },
                   { "Crush", theme::kAccentFx, 51, {} },
                   { "Ring Mod", theme::kAccentFx, 18, {} },
                   { "FM & Spread", theme::kAccentFx, 27, {} },
                   { "Output", theme::kAccentOut, 40, {} } } },
      inputMeter_(processor.displayInputPeak, "Input", kRefreshHz, theme::kAccentOut),
      outputMeter_(processor.displayOutputPeak, "Output", kRefreshHz, theme::kAccentOut) {
    crushLink_.setTooltip("Make the crush rate follow Filter A's cutoff modulation.");
    limiter_.setTooltip("Limit output peaks to the selected ceiling.");
    analogDrift_.setTooltip("Slowly moves both cutoffs up to 0.14 octave, like analog parts.");
    subPreserve_.setTooltip("Keeps the low end below this frequency dry. 20 Hz turns it off.");
    stereoSpread_.setTooltip("Moves the cutoffs of the two channels up to 1.25 octaves apart.");
    startTimerHz(kRefreshHz);
    std::ranges::for_each(std::initializer_list<juce::Component*>{
                              &inputGain_, &subPreserve_, &drive_, &drivePosition_, &analogDrift_, &crushRate_, &crushBits_, &crushPosition_,
                              &crushMix_,
                              &crushLink_, &ringFrequency_, &ringMix_, &fmRate_, &fmDepth_, &stereoSpread_, &mix_, &output_,
                              &ceiling_, &limiter_, &inputMeter_, &outputMeter_ },
                          [this](juce::Component* control) { addAndMakeVisible(control); });
    timerCallback();
}

EffectsPanel::~EffectsPanel() {
    stopTimer();
}

void EffectsPanel::timerCallback() {
    inputMeter_.update();
    outputMeter_.update();
    const auto raw = [this](const char* id) { return processor_.midiCc.valueFor(id); };
    const bool isAllBypassed = raw(params::kMasterBypass) > 0.5f;
    const bool isLimiting = raw(params::kLimiter) > 0.5f;
    const bool isDriveOff = raw(params::kDrive) <= 0.0005f;
    const auto sweep = processor_.currentSweepSettings();
    const bool hasSweepCrush = sweep.enabled && (sweep.crush.start > 0.0005f || sweep.crush.end > 0.0005f);
    const bool isCrushOff = raw(params::kCrushMix) <= 0.0005f && !hasSweepCrush;
    const bool isRingOff = raw(params::kRingMix) <= 0.0005f;
    const bool isFmOff = raw(params::kFmDepth) <= 0.0005f;
    std::ranges::for_each(getChildren(), [&](juce::Component* control) {
        juce::String ownHint;
        if (control == &ceiling_ && !isLimiting)
            ownHint = "Turn on LIMIT to use the ceiling.";
        else if (control == &drivePosition_ && isDriveOff)
            ownHint = "Turn up Drive Amount to use Drive Pos.";
        else if (isCrushOff && (control == &crushRate_ || control == &crushBits_
                                || control == &crushPosition_ || control == &crushLink_))
            ownHint = "Turn up Crush Mix or enable Sweep Crush to use this control.";
        else if (control == &ringFrequency_ && isRingOff)
            ownHint = "Turn up Ring Mod Mix to use Freq.";
        else if (control == &fmRate_ && isFmOff)
            ownHint = "Turn up FM Depth to use Rate.";
        setInactive(*control, isAllBypassed || ownHint.isNotEmpty(), isAllBypassed ? kAllBypassHint : ownHint);
    });
}

void EffectsPanel::mouseDown(const juce::MouseEvent& event) {
    // A meter is only 5 px wide, so a click beside it also clears its clip lamp.
    std::ranges::for_each(std::array<LevelMeter*, 2>{ &inputMeter_, &outputMeter_ }, [&](LevelMeter* meter) {
        if (meter->getBounds().expanded(8, 4).contains(event.getPosition()))
            meter->mouseDown(event);
    });
}

void EffectsPanel::paint(juce::Graphics& g) {
    std::ranges::for_each(sections_, [&](const Section& section) {
        drawPanel(g, section.area, section.title, section.accent);
    });
    g.setFont(juce::FontOptions(12.0f));
    g.setColour(theme::kTextDim);
    const auto outputHeader = sections_.back().area.withHeight(20).withY(sections_.back().area.getY() + 8).reduced(12, 0);
    g.drawText("v" JucePlugin_VersionString, outputHeader, juce::Justification::centredRight);
}

void EffectsPanel::resized() {
    auto bounds = getLocalBounds();
    int remainingUnits = std::accumulate(sections_.begin(), sections_.end(), 0,
        [](int units, const Section& section) { return units + section.units; });
    int remainingWidth = bounds.getWidth() - kSectionGap * static_cast<int>(sections_.size() - 1);
    for (size_t i = 0; i < sections_.size(); ++i) {
        const int sectionWidth = (i + 1 == sections_.size())
            ? remainingWidth
            : (remainingWidth * sections_[i].units + remainingUnits / 2) / remainingUnits;
        sections_[i].area = bounds.removeFromLeft(sectionWidth);
        bounds.removeFromLeft(kSectionGap);
        remainingWidth -= sectionWidth;
        remainingUnits -= sections_[i].units;
    }

    const auto content = [&](size_t section) {
        auto area = sections_[section].area.reduced(8, 0).withTrimmedTop(juce::jmin(34, juce::jmax(18, sections_[section].area.getHeight() / 4)));
        return area.withTrimmedBottom(4);
    };
    auto input = content(0);
    inputMeter_.setBounds(input.removeFromRight(kMeterWidth));
    layoutRow(input.withTrimmedRight(4), { &inputGain_, &subPreserve_ });
    layoutRow(content(1), { &drive_, &drivePosition_, &analogDrift_ });
    layoutRow(content(2), { &crushRate_, &crushBits_, &crushMix_, &crushPosition_, &crushLink_ });
    layoutRow(content(3), { &ringFrequency_, &ringMix_ });
    layoutRow(content(4), { &fmRate_, &fmDepth_, &stereoSpread_ });
    auto output = content(5);
    outputMeter_.setBounds(output.removeFromRight(kMeterWidth));
    layoutRow(output.withTrimmedRight(4), { &mix_, &output_, &ceiling_, &limiter_ });
}

} // namespace openedm::ui
