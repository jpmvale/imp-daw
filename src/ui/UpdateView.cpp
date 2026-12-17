#include "UpdateView.h"
#include "ui/Theme.h"
#include "model/Language.h"

namespace imp
{
namespace
{
    // GitHub's notes are Markdown: read as plain text, without the marks
    juce::String plainNotes (const Updater::Release& r)
    {
        juce::StringArray out;
        for (auto line : juce::StringArray::fromLines (r.notes))
        {
            line = line.replace ("**", "").replace ("`", "");
            while (line.startsWith ("#"))
                line = line.substring (1);
            if (line.startsWith ("- ") || line.startsWith ("* "))
                line = juce::String::fromUTF8 ("\xe2\x80\xa2 ") + line.substring (2);
            out.add (line.trimEnd());
        }
        auto text = out.joinIntoString ("\n").trim();
        return text.isEmpty() ? juce::String ("(sem notas)"_t) : text;
    }

    juce::String megabytes (juce::int64 bytes)
    {
        if (bytes < 1024 * 1024)
            return juce::String (std::max<juce::int64> (1, bytes / 1024)) + " KB";
        return juce::String (juce::roundToInt ((double) bytes / (1024.0 * 1024.0))) + " MB";
    }
}

UpdateView::UpdateView (const juce::String& currentVersion) : current (currentVersion)
{
    title.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    title.setColour (juce::Label::textColourId, Colours::text);
    info.setFont (juce::FontOptions (14.0f));
    info.setColour (juce::Label::textColourId, Colours::textDim);
    info.setJustificationType (juce::Justification::topLeft);
    status.setFont (juce::FontOptions (13.5f));
    status.setColour (juce::Label::textColourId, Colours::accent);
    status.setJustificationType (juce::Justification::topLeft);
    for (auto* l : { &title, &info, &status })
        addAndMakeVisible (*l);

    notes.setMultiLine (true, true);
    notes.setReadOnly (true);
    notes.setScrollbarsShown (true);
    notes.setCaretVisible (false);
    notes.setFont (juce::FontOptions (14.0f));
    notes.setColour (juce::TextEditor::backgroundColourId, Colours::background);
    notes.setColour (juce::TextEditor::outlineColourId, Colours::outline);
    addAndMakeVisible (notes);
    addChildComponent (progressBar);

    checkOnStart.setButtonText ("Procurar versão nova ao abrir o Imp"_t);
    checkOnStart.setToggleState (Updater::loadSettings().checkOnStart, juce::dontSendNotification);
    checkOnStart.onClick = [this]
    {
        auto s = Updater::loadSettings();
        s.checkOnStart = checkOnStart.getToggleState();
        Updater::saveSettings (s);
    };
    addAndMakeVisible (checkOnStart);

    updateButton.setColour (juce::TextButton::buttonColourId, Colours::accent);
    updateButton.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
    updateButton.onClick = [this]
    {
        if (state == State::installed) { if (onRestart) onRestart (appToReplace); }
        else startUpdate();
    };
    skipButton.setButtonText ("Pular esta versão"_t);
    skipButton.setTooltip ("Não avisa mais desta versão (avisa da próxima)"_t);
    skipButton.onClick = [this]
    {
        auto s = Updater::loadSettings();
        s.skipped = release.version;
        Updater::saveSettings (s);
        if (onClose) onClose();
    };
    laterButton.onClick = [this]
    {
        cancel();
        if (onClose) onClose();
    };
    siteButton.setButtonText ("Baixar pelo site"_t);
    siteButton.setTooltip ("Abre no navegador a página com os downloads do Imp"_t);
    siteButton.onClick = [this]
    {
        auto page = release.page.isEmpty() ? Updater::releasesPage() : release.page;
        page.launchInDefaultBrowser();
    };
    for (auto* b : { &updateButton, &skipButton, &laterButton, &siteButton })
        addChildComponent (*b);

    setSize (540, 440);
    showChecking();
}

UpdateView::~UpdateView()
{
    cancel();
}

void UpdateView::setState (State s)
{
    state = s;
    const bool available = s == State::available, busy = s == State::downloading, installed = s == State::installed;
    updateButton.setVisible (available || installed);
    updateButton.setEnabled (true);
    updateButton.setButtonText (installed ? "Reabrir agora"_t : "Atualizar e reabrir"_t);
    skipButton.setVisible (available);
    siteButton.setVisible (s == State::error);
    laterButton.setVisible (true);
    laterButton.setButtonText (busy ? "Cancelar"_t : (available || installed) ? "Depois"_t : "Fechar"_t);
    progressBar.setVisible (busy);
    notes.setVisible (available || busy || installed || s == State::upToDate);
    if (busy) startTimerHz (15); else stopTimer();
    resized();
    repaint();
}

void UpdateView::showChecking()
{
    title.setText ("Procurando versão nova..."_t, juce::dontSendNotification);
    info.setText ("Você tem a versão "_t + current + ".", juce::dontSendNotification);
    status.setText ({}, juce::dontSendNotification);
    notes.clear();
    setState (State::checking);
}

void UpdateView::showRelease (const Updater::Release& r)
{
    release = r;
    title.setText ("Imp " + r.version + " chegou"_t, juce::dontSendNotification);
    juce::String text = "Você tem a versão "_t + current + ". ";
    if (auto* asset = Updater::findAsset (r))
        text << "A atualização baixa a versão nova"_t << (asset->size > 0 ? " (" + megabytes (asset->size) + ")" : juce::String())
             << ", " << "troca o Imp e abre de novo com a sua música (o Imp pergunta antes se quer salvar)."_t;
    else
        text << "Esta versão não tem arquivo para este sistema: baixe pelo site."_t;
    info.setText (text, juce::dontSendNotification);
    status.setText ({}, juce::dontSendNotification);
    notes.setText ((r.title.isNotEmpty() && ! r.title.contains (r.version) ? r.title + "\n\n" : juce::String()) + plainNotes (r), false);
    notes.moveCaretToTop (false);
    setState (State::available);
    updateButton.setEnabled (Updater::findAsset (r) != nullptr);
}

void UpdateView::showUpToDate (const Updater::Release& latest)
{
    release = latest;
    title.setText ("Você tem a versão mais nova"_t, juce::dontSendNotification);
    info.setText ("Imp " + current + ". " + "A última publicada é a "_t + latest.version + ".", juce::dontSendNotification);
    status.setText ({}, juce::dontSendNotification);
    notes.setText (plainNotes (latest), false);
    notes.moveCaretToTop (false);
    setState (State::upToDate);
}

void UpdateView::showError (const juce::String& why)
{
    title.setText ("Não deu para procurar versão nova"_t, juce::dontSendNotification);
    info.setText ("Você tem a versão "_t + current + ".", juce::dontSendNotification);
    status.setText (why, juce::dontSendNotification);
    setState (State::error);
}

void UpdateView::cancel()
{
    if (job != nullptr)
        job->cancel = true;
    job = nullptr;
}

void UpdateView::startUpdate()
{
    auto* asset = Updater::findAsset (release);
    if (asset == nullptr || state == State::downloading)
        return;
    auto newJob = std::make_shared<Job>();
    job = newJob;
    progress = 0.0;
    status.setText ("Baixando..."_t, juce::dontSendNotification);
    setState (State::downloading);

    const auto dest = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Imp-atualizacao").getChildFile (asset->name);
    juce::Thread::launch ([newJob, a = *asset, dest, app = appToReplace, safe = juce::Component::SafePointer<UpdateView> (this)]
    {
        auto r = Updater::download (a, dest, [newJob] (float p) { newJob->progress = p; return ! newJob->cancel.load(); });
        if (r.wasOk() && ! newJob->cancel)
            r = Updater::install (dest, app);
        dest.deleteFile();
        juce::MessageManager::callAsync ([safe, newJob, r]
        {
            if (safe != nullptr && safe->job == newJob)
                safe->finished (r);
        });
    });
}

void UpdateView::finished (juce::Result r)
{
    job = nullptr;
    if (r.failed())
    {
        title.setText ("A atualização não deu certo"_t, juce::dontSendNotification);
        status.setText (r.getErrorMessage(), juce::dontSendNotification);
        setState (State::error);
        siteButton.setVisible (true);
        return;
    }
    title.setText ("Imp " + release.version + " instalado"_t, juce::dontSendNotification);
    info.setText ("A versão nova está no lugar da antiga. Reabra para usar: se a música tiver mudanças, o Imp pergunta se quer salvar. Se escolher depois, ela abre da próxima vez."_t,
                  juce::dontSendNotification);
    status.setText ({}, juce::dontSendNotification);
    setState (State::installed);
}

void UpdateView::timerCallback()
{
    if (job != nullptr)
        progress = job->progress.load();
}

void UpdateView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
}

void UpdateView::resized()
{
    auto area = getLocalBounds().reduced (18);
    title.setBounds (area.removeFromTop (28));
    area.removeFromTop (4);
    info.setBounds (area.removeFromTop (58));
    auto buttons = area.removeFromBottom (32);
    area.removeFromBottom (8);
    checkOnStart.setBounds (area.removeFromBottom (24));
    area.removeFromBottom (6);
    if (status.getText().isNotEmpty())
    {
        status.setBounds (area.removeFromBottom (40));
        area.removeFromBottom (4);
    }
    else
    {
        status.setBounds ({});
    }
    if (progressBar.isVisible())
    {
        progressBar.setBounds (area.removeFromBottom (22));
        area.removeFromBottom (8);
    }
    notes.setBounds (area);

    auto place = [&buttons] (juce::Button& b, int w, bool left)
    {
        if (! b.isVisible()) return;
        b.setBounds (left ? buttons.removeFromLeft (w) : buttons.removeFromRight (w));
        if (left) buttons.removeFromLeft (8); else buttons.removeFromRight (8);
    };
    place (updateButton, 170, false);
    place (laterButton, 100, false);
    place (skipButton, 150, true);
    place (siteButton, 140, true);
}

//==============================================================================
UpdateWindow::UpdateWindow (const juce::String& currentVersion)
    : DocumentWindow ("Versão nova do Imp"_t, Colours::panel, DocumentWindow::closeButton, true)
{
    auto content = std::make_unique<UpdateView> (currentVersion);
    view = content.get();
    setContentOwned (content.release(), true);
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    setResizeLimits (440, 360, 1600, 1600);
}

void UpdateWindow::closeButtonPressed()
{
    view->cancel();
    setVisible (false);
}

//==============================================================================
UpdateCheck::UpdateCheck (const juce::String& currentVersion, std::function<void (juce::Result, const Updater::Release&)> done)
    : alive (std::make_shared<std::atomic<bool>> (true))
{
    juce::Thread::launch ([flag = alive, currentVersion, done = std::move (done)]
    {
        Updater::Release r;
        auto result = Updater::fetchLatest (r, currentVersion);
        juce::MessageManager::callAsync ([flag, result, r, done]
        {
            if (flag->load())
                done (result, r);
        });
    });
}

UpdateCheck::~UpdateCheck()
{
    *alive = false;
}
}
