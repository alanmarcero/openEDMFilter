#include "PresetBrowser.h"
#include <algorithm>

namespace suite {

namespace {
constexpr int kRowHeight = 26;
constexpr int kStarWidth = 28;
} // namespace

PresetBrowser::PresetBrowser(PresetStore& store, Factory factory, Colours colours)
    : store_(store), factory_(std::move(factory)), colours_(colours) {
    search_.setComponentID("presetSearch");
    search_.setTitle("Search presets");
    search_.setJustification(juce::Justification::centredLeft);
    search_.setTextToShowWhenEmpty("Search presets", colours_.dim);
    search_.setTooltip("Filter factory and user presets by name.");
    search_.setColour(juce::TextEditor::backgroundColourId, colours_.panel);
    search_.setColour(juce::TextEditor::textColourId, colours_.text);
    search_.setColour(juce::TextEditor::outlineColourId, colours_.edge);
    search_.onTextChange = [this] { rebuild(); };

    name_.setComponentID("presetName");
    name_.setTitle("Preset name");
    name_.setJustification(juce::Justification::centredLeft);
    name_.setTextToShowWhenEmpty("Preset name", colours_.dim);
    name_.setTooltip("Preset name for saving or renaming a user preset.");
    name_.setColour(juce::TextEditor::backgroundColourId, colours_.panel);
    name_.setColour(juce::TextEditor::textColourId, colours_.text);
    name_.setColour(juce::TextEditor::outlineColourId, colours_.edge);
    name_.onTextChange = [this] { disarm(); };

    const auto styleButton = [this](juce::TextButton& button, const juce::String& id, const juce::String& title, const juce::String& tip) {
        button.setComponentID(id);
        button.setTitle(title);
        button.setTooltip(tip);
        button.setColour(juce::TextButton::buttonOnColourId, colours_.accent);
        addAndMakeVisible(button);
    };
    styleButton(save_, "presetSave", "Save preset", "Save the current sound as a user preset.");
    styleButton(rename_, "presetRename", "Rename preset", "Rename the selected user preset.");
    styleButton(remove_, "presetDelete", "Delete preset", "Delete the selected user preset.");
    styleButton(favorite_, "presetFavorite", "Favorite preset", "Mark or unmark the selected preset as a favorite.");
    save_.onClick = [this] {
        const auto presetName = name_.getText().trim();
        if (presetName.isEmpty() || captureState == nullptr)
            return;
        // Replacing a user preset and deleting one each take a second click within 3 seconds.
        if (store_.load(presetName).has_value() && confirming_ != &save_) {
            disarm();
            confirming_ = &save_;
            save_.setButtonText("REPLACE?");
            startTimer(3000);
            return;
        }
        disarm();
        if (store_.save(presetName, captureState())) {
            const auto storedName = PresetStore::sanitize(presetName);
            if (onSaved)
                onSaved(storedName);
            rebuild();
            for (int i = 0; i < static_cast<int>(rows_.size()); ++i)
                if (!rows_[static_cast<size_t>(i)].factory && rows_[static_cast<size_t>(i)].name.equalsIgnoreCase(storedName))
                    list_.selectRow(i);
        }
    };
    rename_.onClick = [this] {
        const auto* row = selectedRow();
        if (row == nullptr || row->factory)
            return;
        const auto presetName = name_.getText().trim();
        if (presetName.isEmpty())
            return;
        // rebuild() replaces the rows, so keep the old name first.
        const auto oldName = row->name;
        if (!store_.rename(oldName, presetName))
            return;
        if (onRenamed)
            onRenamed(oldName, PresetStore::sanitize(presetName));
        rebuild();
    };
    remove_.onClick = [this] {
        const auto* row = selectedRow();
        if (row == nullptr || row->factory)
            return;
        if (confirming_ != &remove_) {
            disarm();
            confirming_ = &remove_;
            remove_.setButtonText("DELETE?");
            startTimer(3000);
            return;
        }
        disarm();
        if (store_.remove(row->name)) {
            name_.clear();
            rebuild();
        }
    };
    favorite_.onClick = [this] {
        const auto* row = selectedRow();
        if (row == nullptr)
            return;
        store_.setFavorite(row->factory, row->name, !row->favorite);
        rebuild();
    };

    list_.setComponentID("presetList");
    list_.setRowHeight(kRowHeight);
    list_.setColour(juce::ListBox::backgroundColourId, colours_.background);
    list_.setColour(juce::ListBox::outlineColourId, colours_.edge);
    addAndMakeVisible(search_);
    addAndMakeVisible(name_);
    addAndMakeVisible(list_);
    rebuild();
}

PresetBrowser::~PresetBrowser() {
    list_.setModel(nullptr);
}

void PresetBrowser::timerCallback() {
    disarm();
}

void PresetBrowser::disarm() {
    stopTimer();
    confirming_ = nullptr;
    save_.setButtonText("SAVE");
    remove_.setButtonText("DELETE");
}

void PresetBrowser::visibilityChanged() {
    disarm();
}

void PresetBrowser::selectPreset(const juce::String& name) {
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        if (rows_[static_cast<size_t>(i)].name.equalsIgnoreCase(name)) {
            if (list_.getSelectedRow() != i)
                list_.selectRow(i);
            else
                name_.setText(rows_[static_cast<size_t>(i)].name, juce::dontSendNotification);
            return;
        }
    }
}

void PresetBrowser::setSearchText(const juce::String& text) {
    search_.setText(text, juce::dontSendNotification);
    rebuild();
}

juce::StringArray PresetBrowser::listedNames() const {
    juce::StringArray names;
    for (const auto& row : rows_)
        names.add(row.name);
    return names;
}

void PresetBrowser::paint(juce::Graphics& g) {
    g.setColour(colours_.panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 8.0f);
    g.setColour(colours_.edge);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 8.0f, 1.0f);
    g.setColour(colours_.accent);
    g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText("PRESETS", 16, 5, getWidth() - 24, 22, juce::Justification::centredLeft);
}

void PresetBrowser::resized() {
    auto bounds = getLocalBounds().reduced(8).withTrimmedTop(28);
    search_.setBounds(bounds.removeFromTop(28));
    bounds.removeFromTop(4);
    auto buttons = bounds.removeFromBottom(36);
    favorite_.setBounds(buttons.removeFromRight(96));
    buttons.removeFromRight(4);
    const int buttonWidth = juce::jmax(44, (buttons.getWidth() - 8) / 3);
    save_.setBounds(buttons.removeFromLeft(buttonWidth));
    buttons.removeFromLeft(4);
    rename_.setBounds(buttons.removeFromLeft(buttonWidth));
    buttons.removeFromLeft(4);
    remove_.setBounds(buttons);
    bounds.removeFromBottom(4);
    name_.setBounds(bounds.removeFromBottom(28));
    bounds.removeFromBottom(4);
    list_.setBounds(bounds);
}

void PresetBrowser::rebuild() {
    const auto query = search_.getText().trim();
    const auto matches = [&](const juce::String& presetName) {
        return query.isEmpty() || presetName.containsIgnoreCase(query);
    };
    const int previous = list_.getSelectedRow();
    juce::String previousName;
    if (previous >= 0 && previous < static_cast<int>(rows_.size()))
        previousName = rows_[static_cast<size_t>(previous)].name;

    rows_.clear();
    std::vector<Row> factoryRows;
    std::vector<Row> userRows;
    for (int i = 0; i < static_cast<int>(factory_.size()); ++i) {
        if (!matches(factory_[static_cast<size_t>(i)]))
            continue;
        factoryRows.push_back({ true, store_.isFavorite(true, factory_[static_cast<size_t>(i)]), factory_[static_cast<size_t>(i)], i });
    }
    for (const auto& entry : store_.entries()) {
        if (!matches(entry.name))
            continue;
        userRows.push_back({ false, entry.favorite, entry.name, -1 });
    }
    const auto takeFavorites = [](std::vector<Row>& source, std::vector<Row>& destination) {
        for (auto& row : source)
            if (row.favorite)
                destination.push_back(row);
    };
    takeFavorites(factoryRows, rows_);
    takeFavorites(userRows, rows_);
    for (auto& row : factoryRows)
        if (!row.favorite)
            rows_.push_back(std::move(row));
    for (auto& row : userRows)
        if (!row.favorite)
            rows_.push_back(std::move(row));

    list_.updateContent();
    int reselect = -1;
    if (previousName.isNotEmpty()) {
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i)
            if (rows_[static_cast<size_t>(i)].name == previousName)
                reselect = i;
    }
    if (reselect >= 0)
        list_.selectRow(reselect);
    else
        updateButtons();
    repaint();
}

void PresetBrowser::paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool selected) {
    if (rowNumber < 0 || rowNumber >= static_cast<int>(rows_.size()))
        return;
    const auto& row = rows_[static_cast<size_t>(rowNumber)];
    if (selected)
        g.fillAll(colours_.edge);
    g.setColour(row.favorite ? colours_.accent : colours_.dim);
    g.fillEllipse(juce::Rectangle<float>(8.0f, 8.0f).withCentre({ 14.0f, height * 0.5f }));
    g.setColour(selected ? colours_.text : (row.factory ? colours_.dim : colours_.text));
    g.setFont(juce::FontOptions(13.0f));
    auto text = juce::Rectangle<int>(kStarWidth, 0, width - kStarWidth - (row.factory ? 74 : 8), height);
    g.drawText(row.name, text, juce::Justification::centredLeft, true);
    if (row.factory) {
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.setColour(colours_.dim);
        g.drawText("FACTORY", width - 78, 0, 70, height, juce::Justification::centredRight);
    }
}

void PresetBrowser::listBoxItemClicked(int row, const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() || event.mods.isAltDown())
        return;
    if (row < 0 || row >= static_cast<int>(rows_.size()))
        return;
    if (event.x < kStarWidth) {
        auto& item = rows_[static_cast<size_t>(row)];
        store_.setFavorite(item.factory, item.name, !item.favorite);
        rebuild();
        return;
    }
    name_.setText(rows_[static_cast<size_t>(row)].name, juce::dontSendNotification);
    updateButtons();
    loadRow(row);
}

void PresetBrowser::selectedRowsChanged(int) {
    disarm();
    if (const auto* row = selectedRow())
        name_.setText(row->name, juce::dontSendNotification);
    updateButtons();
}

void PresetBrowser::loadRow(int row) {
    if (row < 0 || row >= static_cast<int>(rows_.size()))
        return;
    const auto& item = rows_[static_cast<size_t>(row)];
    if (item.factory) {
        if (onFactoryPreset)
            onFactoryPreset(item.program);
        return;
    }
    if (auto snapshot = store_.load(item.name); snapshot.has_value() && onUserPreset)
        onUserPreset(item.name, *snapshot);
}

void PresetBrowser::loadNeighbour(const juce::String& currentName, int direction) {
    const int count = static_cast<int>(rows_.size());
    if (count == 0)
        return;
    // For a preset not in the list, the step goes to the first or the last row.
    const int position = static_cast<int>(std::distance(rows_.begin(), std::ranges::find(rows_, currentName, &Row::name)));
    const int unlisted = direction > 0 ? -1 : count;
    const int from = position < count ? position : unlisted;
    const int next = ((from + direction) % count + count) % count;
    list_.selectRow(next);
    loadRow(next);
}

const PresetBrowser::Row* PresetBrowser::selectedRow() const {
    const int row = list_.getSelectedRow();
    if (row < 0 || row >= static_cast<int>(rows_.size()))
        return nullptr;
    return &rows_[static_cast<size_t>(row)];
}

void PresetBrowser::updateButtons() {
    const auto* row = selectedRow();
    const bool user = row != nullptr && !row->factory;
    rename_.setEnabled(user);
    remove_.setEnabled(user);
    favorite_.setEnabled(row != nullptr);
    favorite_.setToggleState(row != nullptr && row->favorite, juce::dontSendNotification);
    favorite_.setButtonText(row != nullptr && row->favorite ? "UNFAV" : "FAVORITE");
}

} // namespace suite
