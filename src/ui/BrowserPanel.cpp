#include "ui/BrowserPanel.h"
#include "model/Patterns.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/DrumKit.h"
#include "model/Language.h"

namespace imp
{
static juce::File lastFolderFile (te::Engine& engine)
{
    return engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("browser-folder.txt");
}

BrowserPanel::BrowserPanel (AppState& s) : state (s)
{
    formats.registerBasicFormats();

    titleLabel.setText ("Navegador"_t, juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    addAndMakeVisible (titleLabel);

    placeBox.onChange = [this]
    {
        const int i = placeBox.getSelectedId() - 1;
        if (juce::isPositiveAndBelow (i, places.size())) setFolder (places[i]);
        else if (placeBox.getSelectedId() == 1000)       chooseFolder();
    };
    addAndMakeVisible (placeBox);

    tree.setDragAndDropDescription (dragDescription);
    tree.addListener (this);
    tree.setColour (juce::FileTreeComponent::backgroundColourId, Colours::panel);
    tree.setColour (juce::TreeView::linesColourId, Colours::outline);
    tree.setColour (juce::DirectoryContentsDisplayComponent::textColourId, Colours::text);
    tree.setColour (juce::DirectoryContentsDisplayComponent::highlightColourId, Colours::accent.withAlpha (0.5f));
    tree.setItemHeight (22);
    addAndMakeVisible (tree);

    previewButton.setButtonText ("Ouvir ao clicar"_t);
    previewButton.setToggleState (true, juce::dontSendNotification);
    previewButton.onClick = [this] { if (! previewButton.getToggleState()) stopPreview(); };
    addAndMakeVisible (previewButton);

    previewVolume.setSliderStyle (juce::Slider::LinearHorizontal);
    previewVolume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    previewVolume.setRange (0.0, 1.0);
    previewVolume.setValue (0.7);
    previewVolume.setTooltip ("Volume da prévia"_t);
    previewVolume.onValueChange = [this] { transport.setGain ((float) previewVolume.getValue()); };
    addAndMakeVisible (previewVolume);

    player.setSource (&transport);
    transport.setGain (0.7f);
    state.edit().engine.getDeviceManager().deviceManager.addAudioCallback (&player);

    thread.startThread (juce::Thread::Priority::low);
    fillPlaces();

    auto saved = juce::File (lastFolderFile (state.edit().engine).loadFileAsString().trim());
    setFolder (saved.isDirectory() ? saved : places[0]);
}

BrowserPanel::~BrowserPanel()
{
    state.edit().engine.getDeviceManager().deviceManager.removeAudioCallback (&player);
    transport.setSource (nullptr);
    player.setSource (nullptr);
    tree.removeListener (this);
    thread.stopThread (2000);
}

void BrowserPanel::fillPlaces()
{
    places.clear();
    placeBox.clear (juce::dontSendNotification);

    auto add = [this] (const juce::String& name, const juce::File& f)
    {
        if (! f.isDirectory()) return;
        places.add (f);
        placeBox.addItem (name, places.size());
    };

    auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    add ("Sons do Imp"_t, DrumKit::getDefaultDirectory());
    add ("Loops do Imp"_t, Patterns::getOrCreateLoopLibrary (DrumKit::getDefaultDirectory()));
    add ("Música"_t, juce::File::getSpecialLocation (juce::File::userMusicDirectory));
    add ("Downloads", home.getChildFile ("Downloads"));
    add ("Mesa"_t, juce::File::getSpecialLocation (juce::File::userDesktopDirectory));
    add ("Documentos"_t, juce::File::getSpecialLocation (juce::File::userDocumentsDirectory));
    add ("Pasta pessoal"_t, home);

    auto saved = juce::File (lastFolderFile (state.edit().engine).loadFileAsString().trim());
    if (saved.isDirectory() && ! places.contains (saved))
        add (saved.getFileName(), saved);

    placeBox.addSeparator();
    placeBox.addItem ("Escolher pasta..."_t, 1000);
}

void BrowserPanel::setFolder (const juce::File& folder)
{
    if (! folder.isDirectory()) return;

    if (! places.contains (folder))
    {
        lastFolderFile (state.edit().engine).replaceWithText (folder.getFullPathName());
        fillPlaces();
    }

    contents.setDirectory (folder, true, true);
    tree.refresh();
    placeBox.setSelectedId (places.indexOf (folder) + 1, juce::dontSendNotification);
    if (places.indexOf (folder) > 0)
        lastFolderFile (state.edit().engine).replaceWithText (folder.getFullPathName());
}

void BrowserPanel::chooseFolder()
{
    chooser = std::make_shared<juce::FileChooser> ("Escolher pasta de sons"_t, contents.getDirectory());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
    {
        if (fc.getResult().isDirectory()) setFolder (fc.getResult());
        else                              placeBox.setSelectedId (places.indexOf (contents.getDirectory()) + 1, juce::dontSendNotification);
    });
}

bool BrowserPanel::isAudioFile (const juce::File& f)  { return f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3"); }
bool BrowserPanel::isMidiFile (const juce::File& f)   { return f.hasFileExtension ("mid;midi"); }

juce::File BrowserPanel::getDraggedFile (const juce::DragAndDropTarget::SourceDetails& details)
{
    if (details.description.toString() != dragDescription)
        return {};

    if (auto t = dynamic_cast<juce::FileTreeComponent*> (details.sourceComponent.get()))
        return t->getSelectedFile();

    return {};
}

//==============================================================================
void BrowserPanel::preview (const juce::File& f)
{
    stopPreview();
    if (! previewButton.getToggleState() || ! isAudioFile (f))
        return;

    if (auto reader = formats.createReaderFor (f))
    {
        const double rate = reader->sampleRate;
        readerSource = std::make_unique<juce::AudioFormatReaderSource> (reader, true);
        transport.setSource (readerSource.get(), 0, nullptr, rate);
        transport.setPosition (0.0);
        transport.start();
    }
}

void BrowserPanel::stopPreview()
{
    transport.stop();
    transport.setSource (nullptr);
    readerSource.reset();
}

void BrowserPanel::selectionChanged() {}

void BrowserPanel::fileClicked (const juce::File& f, const juce::MouseEvent&)
{
    if (f.existsAsFile())
        preview (f);
}

void BrowserPanel::fileDoubleClicked (const juce::File& f)
{
    if (f.isDirectory())
        return;

    stopPreview();
    if (onFileChosen) onFileChosen (f);
}

//==============================================================================
void BrowserPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    g.setColour (Colours::outline);
    g.drawVerticalLine (getWidth() - 1, 0.0f, (float) getHeight());

    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawFittedText ("Arraste para uma faixa ou slot. Clique duplo adiciona à faixa selecionada."_t,
                      getLocalBounds().removeFromBottom (58).reduced (8, 2).removeFromBottom (30),
                      juce::Justification::topLeft, 2);
}

void BrowserPanel::resized()
{
    auto r = getLocalBounds().reduced (6);
    titleLabel.setBounds (r.removeFromTop (22));
    placeBox.setBounds (r.removeFromTop (26));
    r.removeFromTop (4);

    auto bottom = r.removeFromBottom (56);
    auto row = bottom.removeFromTop (24);
    previewButton.setBounds (row.removeFromLeft (130));
    previewVolume.setBounds (row);
    tree.setBounds (r);
}
}
