#include "ui/SampleLibraryView.h"
#include "ui/Theme.h"
#include "model/Language.h"

namespace imp
{
namespace SL = SampleLibrary;

SampleLibraryView::SampleLibraryView (SL::Library& l, const juce::String& description)
    : library (l), dragDescription (description)
{
    searchBox.setTextToShowWhenEmpty ("Buscar: bumbo, 808, loop 90, Am..."_t, Colours::textDim);
    searchBox.setFont (juce::FontOptions (13.0f));
    searchBox.setColour (juce::TextEditor::backgroundColourId, Colours::panelLight);
    searchBox.setColour (juce::TextEditor::outlineColourId, Colours::outline);
    searchBox.setEscapeAndReturnKeysConsumed (false);
    searchBox.onTextChange = [this] { update(); };
    addAndMakeVisible (searchBox);

    categoryBox.addItem ("Todas"_t, 1);
    int id = 2;
    for (auto& c : SL::getCategories())
        categoryBox.addItem (Language::translate (c.label), id++);
    categoryBox.setSelectedId (1, juce::dontSendNotification);
    categoryBox.setTooltip ("Categoria"_t);
    categoryBox.onChange = [this] { update(); };
    addAndMakeVisible (categoryBox);

    kindBox.addItem ("Tudo"_t, 1);
    kindBox.addItem ("One-shots", 2);
    kindBox.addItem ("Loops", 3);
    kindBox.addItem ("MIDI", 4);
    kindBox.setSelectedId (1, juce::dontSendNotification);
    kindBox.setTooltip ("Sons curtos, loops ou MIDI"_t);
    kindBox.onChange = [this] { update(); };
    addAndMakeVisible (kindBox);

    favouritesButton.setClickingTogglesState (true);
    favouritesButton.setTooltip ("Só os favoritos (clique na estrela de um som para marcar)"_t);
    favouritesButton.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
    favouritesButton.onClick = [this] { update(); };
    addAndMakeVisible (favouritesButton);

    foldersButton.setButtonText ("+ Pasta"_t);
    foldersButton.setTooltip ("Pôr uma pasta de sons sua na biblioteca"_t);
    foldersButton.onClick = [this] { showFoldersMenu(); };
    addAndMakeVisible (foldersButton);

    list.setModel (this);
    list.setRowHeight (34);
    list.setColour (juce::ListBox::backgroundColourId, Colours::panel);
    list.getDragFile = [this]
    {
        const int row = list.getSelectedRow();
        return juce::isPositiveAndBelow (row, results.size()) ? results[row].file : juce::File();
    };
    addAndMakeVisible (list);

    statusLabel.setFont (juce::FontOptions (11.0f));
    statusLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (statusLabel);

    update();
}

SampleLibraryView::~SampleLibraryView()
{
    list.setModel (nullptr);
}

SL::Query SampleLibraryView::getQuery() const
{
    SL::Query q;
    q.text = searchBox.getText();
    const int c = categoryBox.getSelectedId() - 2;
    if (juce::isPositiveAndBelow (c, (int) SL::getCategories().size()))
        q.category = SL::getCategories()[(size_t) c].id;
    q.kind = kindBox.getSelectedId() - 2;
    q.favouritesOnly = favouritesButton.getToggleState();
    return q;
}

void SampleLibraryView::update()
{
    const auto selected = list.getDragFile ? list.getDragFile() : juce::File();
    results = library.search (getQuery());
    list.updateContent();
    list.repaint();
    // Keep the same sound selected if it is still in the list
    for (int i = 0; i < results.size(); ++i)
        if (results[i].file == selected)
        {
            list.selectRow (i, true, true);
            break;
        }

    auto status = library.getStatus();
    if (! library.isBusy())
        status = juce::String (results.size()) + " " + "de"_t + " " + status;
    statusLabel.setText (status, juce::dontSendNotification);
    lastCount = library.getEntries().size();
}

void SampleLibraryView::showFoldersMenu()
{
    juce::PopupMenu m;
    m.addItem ("Adicionar pasta..."_t, [this]
    {
        chooser = std::make_shared<juce::FileChooser> ("Pasta de sons para a biblioteca"_t,
                                                       juce::File::getSpecialLocation (juce::File::userMusicDirectory));
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& fc)
        {
            if (fc.getResult().isDirectory())
                library.addFolder (fc.getResult());
        });
    });
    const auto folders = library.getFolders();
    if (! folders.isEmpty())
    {
        m.addSeparator();
        m.addSectionHeader ("Tirar da biblioteca (os arquivos ficam onde estão)"_t);
        for (auto& f : folders)
            m.addItem (f.getFileName(), [this, f] { library.removeFolder (f); });
    }
    m.addSeparator();
    m.addItem ("Ler as pastas de novo"_t, [this] { library.refresh(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (foldersButton));
}

//==============================================================================
int SampleLibraryView::getNumRows()   { return results.size(); }

void SampleLibraryView::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, results.size()))
        return;
    const auto& e = results.getReference (row);
    if (selected)
        g.fillAll (Colours::accent.withAlpha (0.35f));

    auto r = juce::Rectangle<int> (0, 0, width, height).reduced (6, 2);
    auto star = r.removeFromRight (18);
    g.setColour (library.isFavourite (e.file) ? Colours::accent : Colours::textDim.withAlpha (0.5f));
    g.setFont (juce::FontOptions (14.0f));
    g.drawText (juce::String::fromUTF8 (library.isFavourite (e.file) ? "★" : "☆"), star, juce::Justification::centred);

    // A dot in the kind's colour: one-shot, loop, MIDI
    const auto dot = e.kind == SL::Kind::loop ? Colours::accentBlue : e.kind == SL::Kind::midi ? Colours::modulation : Colours::accent;
    g.setColour (dot);
    g.fillEllipse (r.removeFromLeft (8).withSizeKeepingCentre (6, 6).toFloat());
    r.removeFromLeft (4);

    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (e.getName(), r.removeFromTop (height / 2), juce::Justification::bottomLeft, true);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (10.5f));
    g.drawText (e.describe(), r, juce::Justification::topLeft, true);
}

void SampleLibraryView::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, results.size()))
        return;
    // The star toggles the favourite; anywhere else plays the sound
    if (e.x >= list.getVisibleRowWidth() - 24)
    {
        library.setFavourite (results[row].file, ! library.isFavourite (results[row].file));
        list.repaintRow (row);
        return;
    }
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        const auto file = results[row].file;
        m.addItem (juce::String::fromUTF8 ("★ ") + "Favorito"_t, true, library.isFavourite (file), [this, file]
        {
            library.setFavourite (file, ! library.isFavourite (file));
        });
        m.addItem ("Mostrar o arquivo"_t, [file] { file.revealToUser(); });
        m.showMenuAsync ({});
        return;
    }
    if (onPreview)
        onPreview (results[row]);
}

void SampleLibraryView::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    if (juce::isPositiveAndBelow (row, results.size()) && onChosen)
        onChosen (results[row]);
}

juce::var SampleLibraryView::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    return rows.isEmpty() ? juce::var() : juce::var (dragDescription);
}

juce::String SampleLibraryView::getTooltipForRow (int row)
{
    return juce::isPositiveAndBelow (row, results.size()) ? results[row].file.getFullPathName() : juce::String();
}

//==============================================================================
void SampleLibraryView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    if (results.isEmpty() && ! library.isBusy())
    {
        g.setColour (Colours::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawFittedText ("Nenhum som com isso. Tente outra palavra ou outra categoria."_t, list.getBounds().reduced (12), juce::Justification::centredTop, 3);
    }
}

void SampleLibraryView::resized()
{
    auto r = getLocalBounds();
    searchBox.setBounds (r.removeFromTop (26));
    r.removeFromTop (4);
    auto row = r.removeFromTop (24);
    favouritesButton.setBounds (row.removeFromRight (28));
    row.removeFromRight (4);
    const int half = (row.getWidth() - 4) / 2;
    categoryBox.setBounds (row.removeFromLeft (half));
    row.removeFromLeft (4);
    kindBox.setBounds (row);
    r.removeFromTop (4);
    auto bottom = r.removeFromBottom (22);
    foldersButton.setBounds (bottom.removeFromRight (70).reduced (0, 1));
    statusLabel.setBounds (bottom);
    list.setBounds (r);
}
}
