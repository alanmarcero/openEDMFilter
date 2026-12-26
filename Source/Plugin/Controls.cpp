#include "Controls.h"
#include "Parameters.h"
#include "PluginProcessor.h"
#include "Theme.h"
#include <algorithm>
#include <tuple>

namespace openedm::ui {

namespace {

constexpr int kTitleHeight = 15;
constexpr int kValueHeight = 15;
constexpr int kControlHeight = 36;
constexpr int kCellGap = 4;
constexpr float kTitleFontSize = 11.5f;

void clearMidiOverride(Apvts& state, juce::StringRef id) {
    if (auto* processor = dynamic_cast<OpenEdmFilterProcessor*>(&state.processor))
        processor->midiCc.clearOverride(id);
}

} // namespace

Knob::Knob(Apvts& state, const juce::String& parameterId, const juce::String& title, juce::Colour accent)
    : state_(state),
      accent_(accent),
      slider_(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow),
      title_({}, title.toUpperCase()),
      attachment_(std::make_unique<Apvts::SliderAttachment>(state, parameterId, slider_)) {
    setComponentID(parameterId);
    slider_.setTitle(title);
    slider_.onDragStart = [this] { dragging_ = true; };
    slider_.onDragEnd = [this] {
        dragging_ = false;
        if (pendingState_ != nullptr) {
            auto* pendingState = std::exchange(pendingState_, nullptr);
            bind(*pendingState, std::exchange(pendingId_, {}));
        }
    };
    slider_.setColour(juce::Slider::rotarySliderFillColourId, accent);
    slider_.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, kValueHeight);
    slider_.setPopupDisplayEnabled(false, false, nullptr);
    title_.setFont(juce::FontOptions(kTitleFontSize, juce::Font::bold));
    title_.setColour(juce::Label::textColourId, theme::kTextDim);
    title_.setJustificationType(juce::Justification::centred);
    // A thin border leaves room for titles such as SUB KEEP on narrow knobs.
    title_.setBorderSize({ 1, 1, 1, 1 });
    addAndMakeVisible(slider_);
    addAndMakeVisible(title_);
    if (auto* param = state.getParameter(parameterId)) {
        slider_.setDoubleClickReturnValue(true, param->convertFrom0to1(param->getDefaultValue()));
        setTooltip(param->getName(64) + ". Drag to adjust; double-click to reset.");
    }
    addMouseListener(this, true);
}

Knob::~Knob() {
    removeMouseListener(this);
}

void Knob::refreshMidiCc(const MidiCcMapping& mapping) {
    refreshMidiCcControl(slider_, getComponentID(), state_, mapping);
}

void Knob::mouseDown(const juce::MouseEvent& event) {
    if (dynamic_cast<const juce::TextEditor*>(event.originalComponent) != nullptr)
        return;
    if (event.mods.isPopupMenu() || event.mods.isAltDown())
        showParamLockMenu(*this, state_, { getComponentID() }, slider_.getTitle());
}

void Knob::bind(Apvts& state, const juce::String& parameterId) {
    if (dragging_) {
        pendingState_ = &state;
        pendingId_ = parameterId;
        return;
    }
    attachment_.reset();
    setComponentID(parameterId);
    if (auto* param = state.getParameter(parameterId)) {
        slider_.setDoubleClickReturnValue(true, param->convertFrom0to1(param->getDefaultValue()));
    }
    attachment_ = std::make_unique<Apvts::SliderAttachment>(state, parameterId, slider_);
}

void Knob::setTooltip(const juce::String& text) {
    getProperties().set("activeTooltip", text);
    slider_.setTooltip(text);
    title_.setTooltip(text);
    // The slider copies its tooltip to the value box only when it makes the box.
    std::ranges::for_each(slider_.getChildren(), [&](juce::Component* part) {
        if (auto* valueBox = dynamic_cast<juce::Label*>(part))
            valueBox->setTooltip(text);
    });
}

void Knob::resized() {
    auto bounds = getLocalBounds();
    title_.setBounds(bounds.removeFromTop(kTitleHeight));
    slider_.setTextBoxStyle(juce::Slider::TextBoxBelow, false, bounds.getWidth(), kValueHeight);
    slider_.setBounds(bounds);
}

void Choice::LockableComboBox::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() || event.mods.isAltDown())
        return;
    juce::ComboBox::mouseDown(event);
}

Choice::Choice(Apvts& state, const juce::String& parameterId, const juce::String& title, juce::Colour accent)
    : state_(state),
      accent_(accent),
      title_({}, title.toUpperCase()) {
    if (auto* parameter = dynamic_cast<juce::AudioParameterChoice*>(state.getParameter(parameterId))) {
        box_.addItemList(parameter->choices, 1);
    }
    attachment_ = std::make_unique<Apvts::ComboBoxAttachment>(state, parameterId, box_);
    setComponentID(parameterId);
    box_.onChange = [this] { clearMidiOverride(state_, getComponentID()); };
    box_.setTitle(title.isNotEmpty() ? title : state.getParameter(parameterId)->getName(64));
    box_.setColour(juce::ComboBox::outlineColourId, accent);
    title_.setFont(juce::FontOptions(kTitleFontSize, juce::Font::bold));
    title_.setColour(juce::Label::textColourId, theme::kTextDim);
    title_.setJustificationType(juce::Justification::centred);
    title_.setBorderSize({ 1, 1, 1, 1 });
    addAndMakeVisible(box_);
    addChildComponent(title_);
    title_.setVisible(title.isNotEmpty());
    if (auto* p = state.getParameter(parameterId))
        setTooltip(p->getName(64) + ".");
    addMouseListener(this, true);
}

Choice::~Choice() {
    removeMouseListener(this);
}

void Choice::refreshMidiCc(const MidiCcMapping& mapping) {
    refreshMidiCcControl(box_, getComponentID(), state_, mapping);
}

void Choice::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() || event.mods.isAltDown())
        showParamLockMenu(*this, state_, { getComponentID() }, box_.getTitle());
}

void Choice::bind(Apvts& state, const juce::String& parameterId) {
    const juce::ScopedValueSetter<std::function<void()>> suspendEditHandler(box_.onChange, {});
    attachment_.reset();
    setComponentID(parameterId);
    // A box with no visible title uses the parameter name as its screen reader title.
    if (!title_.isVisible())
        box_.setTitle(state.getParameter(parameterId)->getName(64));
    attachment_ = std::make_unique<Apvts::ComboBoxAttachment>(state, parameterId, box_);
}

void Choice::setTooltip(const juce::String& text) {
    getProperties().set("activeTooltip", text);
    box_.setTooltip(text);
}

void Choice::resized() {
    auto bounds = getLocalBounds();
    if (title_.isVisible()) {
        title_.setBounds(bounds.removeFromTop(kTitleHeight));
    }
    box_.setBounds(bounds.withSizeKeepingCentre(bounds.getWidth(), juce::jmin(kControlHeight, bounds.getHeight())));
}

FilterTypeMenu::FilterTypeMenu(Apvts& state, int band, juce::Colour accent)
    : state_(state),
      band_(band),
      accent_(accent),
      original_(static_cast<juce::AudioParameterChoice&>(*state.getParameter(params::bandId(band, params::kType)))),
      response_(static_cast<juce::AudioParameterChoice&>(*state.getParameter(params::bandId(band, params::kExtendedType)))),
      originalAttachment_(original_, [this](float) { sync(); }, nullptr),
      responseAttachment_(response_, [this](float) { sync(); }, nullptr) {
    addItemList(original_.choices, 1);
    for (int i = 1; i < response_.choices.size(); ++i)
        addItem(response_.choices[i], original_.choices.size() + i);
    setColour(juce::ComboBox::outlineColourId, accent);
    setComponentID(params::bandId(band, params::kType));
    setName(band == 0 ? "Filter A type" : "Filter B type");
    setTitle(getName());
    setTooltip(getName() + ": Low Pass, High Pass, Band Pass, Notch, All Pass, Low Shelf, High Shelf, or Bell Cut.");
    onChange = [this] {
        const int index = getSelectedId() - 1;
        if (index < 0) return;
        clearMidiOverride(state_, response_.paramID);
        if (index < original_.choices.size()) {
            clearMidiOverride(state_, original_.paramID);
            originalAttachment_.setValueAsCompleteGesture(static_cast<float>(index));
            responseAttachment_.setValueAsCompleteGesture(0);
        } else {
            responseAttachment_.setValueAsCompleteGesture(static_cast<float>(index - original_.choices.size() + 1));
        }
        sync();
    };
    sync();
}

void FilterTypeMenu::refreshMidiCc(const MidiCcMapping& mapping) {
    const auto value = [&](const auto& parameter) { return static_cast<int>(mapping.valueFor(parameter.paramID)); };
    setSelectedId(params::effectiveType(value(original_), value(response_)) + 1, juce::dontSendNotification);
}

void FilterTypeMenu::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() || event.mods.isAltDown()) {
        showParamLockMenu(*this, state_,
                          { params::bandId(band_, params::kType), params::bandId(band_, params::kExtendedType) },
                          getName());
        return;
    }
    juce::ComboBox::mouseDown(event);
}

void FilterTypeMenu::sync() {
    setSelectedId(params::effectiveType(original_.getIndex(), response_.getIndex()) + 1, juce::dontSendNotification);
}

Toggle::Toggle(Apvts& state, const juce::String& parameterId, const juce::String& text, juce::Colour accent,
               const juce::String& spokenTitle)
    : state_(state),
      accent_(accent),
      button_(text),
      attachment_(state, parameterId, button_) {
    setComponentID(parameterId);
    button_.setTitle(spokenTitle.isNotEmpty() ? spokenTitle : text);
    button_.setClickingTogglesState(true);
    button_.onClick = [this] { clearMidiOverride(state_, getComponentID()); };
    button_.setColour(juce::TextButton::buttonOnColourId, accent);
    addAndMakeVisible(button_);
    addMouseListener(this, true);
}

Toggle::~Toggle() {
    removeMouseListener(this);
}

void Toggle::refreshMidiCc(const MidiCcMapping& mapping) {
    refreshMidiCcControl(button_, getComponentID(), state_, mapping);
}

void Toggle::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() || event.mods.isAltDown())
        showParamLockMenu(*this, state_, { getComponentID() }, button_.getTitle());
}

void Toggle::resized() {
    const auto bounds = getLocalBounds();
    button_.setBounds(bounds.withSizeKeepingCentre(bounds.getWidth(), juce::jmin(kControlHeight, bounds.getHeight())));
}

void Toggle::setTooltip(const juce::String& text) {
    getProperties().set("activeTooltip", text);
    button_.setTooltip(text);
}

void setInactive(juce::Component& control, bool isInactive, const juce::String& enableHint) {
    control.setAlpha(isInactive ? theme::kInactiveAlpha : 1.0f);
    // The first part holds the tooltip to restore. A slider can rebuild its value box, so every part gets set each time.
    auto& properties = control.getProperties();
    const auto apply = [&](auto&& self, juce::Component& part) -> void {
        if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(&part)) {
            if (!properties.contains("activeTooltip"))
                properties.set("activeTooltip", client->getTooltip());
            const juce::String activeTooltip = properties["activeTooltip"];
            client->setTooltip(isInactive ? enableHint : activeTooltip);
        }
        std::ranges::for_each(part.getChildren(), [&](juce::Component* child) { self(self, *child); });
    };
    apply(apply, control);
}

LevelMeter::LevelMeter(std::atomic<float>& peak, const juce::String& name, int framesPerSecond, juce::Colour accent)
    : peak_(peak),
      name_(name),
      holdFrames_(framesPerSecond),
      fallPerFrame_(std::pow(10.0f, -1.0f / static_cast<float>(framesPerSecond))),
      accent_(accent) {
    setComponentID(name.toLowerCase() + "Meter");
    setTitle(name + " meter");
}

void LevelMeter::update() {
    const float peak = peak_.exchange(0.0f);
    const auto before = std::tuple(level_, held_, isClipped_);
    // The bar falls 20 dB per second and empties below -60 dBFS. The hold mark stays for 1 s, then follows the bar.
    const float fallen = level_ * fallPerFrame_;
    level_ = std::max(peak, fallen < 0.001f ? 0.0f : fallen);
    if (peak >= held_) {
        held_ = peak;
        framesLeft_ = holdFrames_;
    }
    if (peak < held_ && --framesLeft_ <= 0)
        held_ = level_;
    isClipped_ = isClipped_ || peak > 1.0f;
    if (std::tuple(level_, held_, isClipped_) != before)
        repaint();
}

juce::String LevelMeter::getTooltip() {
    const juce::String heldDb(juce::Decibels::gainToDecibels(held_), 1);
    const auto heldText = held_ > 0.0f ? heldDb + " dBFS" : juce::String("-INF dBFS");
    return name_ + " peak " + heldText + ". A red top shows a peak above 0 dBFS. Click to clear it.";
}

void LevelMeter::paint(juce::Graphics& g) {
    auto bar = getLocalBounds().toFloat();
    const auto lamp = bar.removeFromTop(bar.getWidth());
    bar.removeFromTop(2.0f);
    g.setColour(isClipped_ ? juce::Colour(0xffff665e) : theme::kTrack);
    g.fillRoundedRectangle(lamp, 1.5f);
    g.setColour(theme::kTrack);
    g.fillRoundedRectangle(bar, 2.0f);
    const auto heightFor = [&](float gain) {
        const float db = juce::Decibels::gainToDecibels(gain, -60.0f);
        return bar.getHeight() * juce::jlimit(0.0f, 1.0f, (db + 48.0f) / 48.0f);
    };
    g.setColour(accent_);
    g.fillRoundedRectangle(bar.withTop(bar.getBottom() - heightFor(level_)), 2.0f);
    g.setColour(theme::kText);
    g.fillRect(bar.withTop(bar.getBottom() - heightFor(held_) - 1.0f).withHeight(2.0f));
}

void LevelMeter::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() || event.mods.isAltDown())
        return;
    isClipped_ = false;
    repaint();
}

void layoutRow(juce::Rectangle<int> area, std::initializer_list<juce::Component*> components) {
    const int count = static_cast<int>(components.size());
    const int cellWidth = (area.getWidth() - kCellGap * (count - 1)) / count;
    std::ranges::for_each(components, [&](juce::Component* component) {
        component->setBounds(area.removeFromLeft(cellWidth));
        area.removeFromLeft(kCellGap);
    });
}

void drawPanel(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title, juce::Colour accent) {
    const auto bounds = area.toFloat();
    g.setGradientFill(juce::ColourGradient(theme::kPanel.brighter(0.06f), bounds.getTopLeft(), theme::kPanel.darker(0.16f), bounds.getBottomLeft(), false));
    g.fillRoundedRectangle(bounds, 8.0f);
    g.setColour(theme::kPanelEdge);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 8.0f, 1.0f);
    g.setColour(accent);
    g.fillRoundedRectangle(bounds.getX() + 12.0f, bounds.getY() + 11.0f, 3.0f, 14.0f, 1.5f);
    g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    g.drawText(title.toUpperCase(), area.getX() + 22, area.getY() + 8, std::max(80, area.getWidth() - 32), 20, juce::Justification::centredLeft);
}

void drawCaption(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text) {
    g.setColour(theme::kTextDim);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawText(text.toUpperCase(), area.removeFromTop(16), juce::Justification::centredLeft);
}

void showParamLockMenu(juce::Component& anchor, Apvts& state, std::vector<juce::String> paramIds,
                       const juce::String& /*displayName*/) {
    auto* processor = dynamic_cast<OpenEdmFilterProcessor*>(&state.processor);
    if (processor == nullptr || paramIds.empty())
        return;

    const auto findSlider = [](juce::Component& comp) -> juce::Slider* {
        if (auto* direct = dynamic_cast<juce::Slider*>(&comp))
            return direct;
        for (auto* child : comp.getChildren())
            if (auto* s = dynamic_cast<juce::Slider*>(child))
                return s;
        return nullptr;
    };

    constexpr int enterValueId = 4999;
    constexpr int resetFirstId = 5000;
    juce::PopupMenu menu;
    if (paramIds.size() == 1) {
        menu.addItem(1, "Lock Param", true, processor->isParamLocked(paramIds.front()));
        menu.addItem(resetFirstId, "Reset to Default");
        if (findSlider(anchor) != nullptr)
            menu.addItem(enterValueId, "Enter Value...");
    } else {
        juce::PopupMenu lockSub;
        juce::PopupMenu resetSub;
        for (size_t i = 0; i < paramIds.size(); ++i) {
            const auto label = state.getParameter(paramIds[i]) != nullptr
                                 ? state.getParameter(paramIds[i])->getName(64)
                                 : paramIds[i];
            lockSub.addItem(static_cast<int>(i) + 1, label, true, processor->isParamLocked(paramIds[i]));
            resetSub.addItem(resetFirstId + static_cast<int>(i), label);
        }
        menu.addSubMenu("Lock Param", lockSub);
        menu.addSubMenu("Reset to Default", resetSub);
    }
    menu.addSeparator();

    constexpr int ccFirstId = 10000;
    constexpr int ccItemCount = 129;
    constexpr int valFirstId = 20000;
    constexpr int valItemCount = 100;
    juce::PopupMenu ccMenu;
    juce::PopupMenu valueMenu;
    std::vector<std::vector<float>> valueItems(paramIds.size());
    std::ranges::for_each(std::views::iota(size_t{ 0 }, paramIds.size()), [&](size_t i) {
        const int firstCc = ccFirstId + static_cast<int>(i) * ccItemCount;
        const int firstVal = valFirstId + static_cast<int>(i) * valItemCount;
        if (paramIds.size() == 1) {
            processor->midiCc.addMenuItems(ccMenu, paramIds[i], firstCc);
            processor->midiCc.addValueMenuItems(valueMenu, paramIds[i], valueItems[i], firstVal);
            return;
        }
        if (auto* parameter = state.getParameter(paramIds[i])) {
            juce::PopupMenu choices;
            processor->midiCc.addMenuItems(choices, paramIds[i], firstCc);
            ccMenu.addSubMenu(parameter->getName(64), choices);
            juce::PopupMenu valChoices;
            processor->midiCc.addValueMenuItems(valChoices, paramIds[i], valueItems[i], firstVal);
            valueMenu.addSubMenu(parameter->getName(64), valChoices);
        }
    });
    menu.addSubMenu("MIDI CC", ccMenu);
    menu.addSubMenu("Value", valueMenu);

    const juce::Component::SafePointer<juce::Component> safeAnchor(&anchor);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
                       [processor, ids = std::move(paramIds),
                        values = std::move(valueItems), safeAnchor, findSlider](int result) {
        if (safeAnchor == nullptr || result <= 0) return;
        if (result == enterValueId) {
            if (auto* s = findSlider(*safeAnchor))
                s->showTextBox();
            return;
        }
        if (result >= resetFirstId && result < ccFirstId) {
            const auto index = static_cast<size_t>(result - resetFirstId);
            if (index < ids.size()) {
                processor->midiCc.clearOverride(ids[index]);
                if (auto* p = processor->parameters.getParameter(ids[index])) {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost(p->getDefaultValue());
                    p->endChangeGesture();
                }
            }
            return;
        }
        if (result >= valFirstId) {
            const auto index = static_cast<size_t>((result - valFirstId) / valItemCount);
            if (index < ids.size())
                processor->midiCc.applyValueMenuItem(ids[index], result, values[index],
                                                     valFirstId + static_cast<int>(index) * valItemCount);
            return;
        }
        if (result >= ccFirstId) {
            const auto index = static_cast<size_t>((result - ccFirstId) / ccItemCount);
            if (index < ids.size())
                processor->midiCc.applyMenuItem(ids[index], result, ccFirstId + static_cast<int>(index) * ccItemCount);
            return;
        }
        const auto index = static_cast<size_t>(result - 1);
        if (index < ids.size())
            processor->setParamLocked(ids[index], !processor->isParamLocked(ids[index]));
    });
}

} // namespace openedm::ui
