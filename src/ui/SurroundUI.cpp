#include "ui/SurroundUI.h"
#include "ui/DeviceChainView.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Project.h"
#include "model/Language.h"

namespace imp
{
static constexpr float ceilingInset = 0.6f;   // ceiling speakers are drawn this far in

//==============================================================================
RoomView::RoomView()
{
    setRepaintsOnMouseActivity (false);
}

void RoomView::setFormat (Surround::Format f)
{
    if (f != format) { format = f; repaint(); }
}

void RoomView::setPanner (SurroundPanner* p)
{
    panner = p;
    setMouseCursor (p != nullptr ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    setTooltip (p != nullptr ? "Arraste para mudar o lugar do som na sala (de cima, a frente em cima). Duplo clique volta para a frente."_t
                             : juce::String());
    repaint();
}

void RoomView::setLevels (const float* l, int n)
{
    for (int c = 0; c < Surround::maxChannels; ++c)
        levels[c] = c < n ? l[c] : 0.0f;
    repaint();
}

SurroundPanner* RoomView::getPanner() const   { return dynamic_cast<SurroundPanner*> (panner.get()); }

juce::Rectangle<float> RoomView::getRoom() const
{
    auto r = getLocalBounds().toFloat().reduced (4.0f);
    const float side = std::min (r.getWidth(), r.getHeight());
    return r.withSizeKeepingCentre (side, side).reduced (14.0f);
}

juce::Point<float> RoomView::toScreen (float x, float y) const
{
    auto room = getRoom();
    return { room.getCentreX() + x * room.getWidth() * 0.5f, room.getCentreY() - y * room.getHeight() * 0.5f };
}

juce::Point<float> RoomView::toRoom (juce::Point<float> p) const
{
    auto room = getRoom();
    return { juce::jlimit (-1.0f, 1.0f, (p.x - room.getCentreX()) / (room.getWidth() * 0.5f)),
             juce::jlimit (-1.0f, 1.0f, (room.getCentreY() - p.y) / (room.getHeight() * 0.5f)) };
}

void RoomView::paint (juce::Graphics& g)
{
    auto room = getRoom();
    g.setColour (Colours::background);
    g.fillRoundedRectangle (room.expanded (10.0f), 8.0f);
    g.setColour (Colours::outline);
    g.drawRoundedRectangle (room.expanded (10.0f), 8.0f, 1.0f);

    // The listener, facing the front
    {
        auto c = room.getCentre();
        const float r = room.getWidth() * 0.06f;
        g.setColour (Colours::panelLight);
        g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
        juce::Path nose;
        nose.addTriangle (c.x - r * 0.4f, c.y - r * 0.85f, c.x + r * 0.4f, c.y - r * 0.85f, c.x, c.y - r * 1.4f);
        g.fillPath (nose);
    }

    // How much each speaker gets
    float amount[Surround::maxChannels] {};
    const auto& speakers = Surround::getSpeakers (format);
    const int n = (int) speakers.size();
    auto p = getPanner();
    if (p != nullptr)
    {
        float leftX, rightX, gl[Surround::maxChannels], gr[Surround::maxChannels];
        p->getSourcePositions (leftX, rightX);
        const float y = p->yParam->getCurrentValue(), z = p->zParam->getCurrentValue(), size = p->sizeParam->getCurrentValue();
        Surround::computeGains (format, leftX, y, z, size, gl);
        Surround::computeGains (format, rightX, y, z, size, gr);
        for (int c = 0; c < n; ++c)
            amount[c] = std::max (gl[c], gr[c]);
        if (const int lfe = Surround::getLfeChannel (format); lfe >= 0)
            amount[lfe] = std::sqrt (p->lfeParam->getCurrentValue());
    }
    else
    {
        for (int c = 0; c < n; ++c)
            amount[c] = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (levels[c], -60.0f) + 60.0f) / 60.0f);
    }

    for (int c = 0; c < n; ++c)
    {
        const auto& s = speakers[(size_t) c];
        const bool top = s.z > 0.5f;
        auto pos = s.lfe ? toScreen (0.5f, 1.0f) : toScreen (s.x * (top ? ceilingInset : 1.0f), s.y * (top ? ceilingInset : 1.0f));
        const float radius = s.lfe ? 8.0f : 10.0f;
        auto box = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (pos);
        if (s.lfe) box = box.withWidth (radius * 3.2f).withCentre (pos);

        const auto lit = Colours::panelLight.interpolatedWith (Colours::accent, juce::jlimit (0.0f, 1.0f, amount[c]));
        g.setColour (lit);
        if (top || s.lfe) g.fillRoundedRectangle (box, 3.0f);
        else              g.fillEllipse (box);
        g.setColour (Colours::outline);
        if (top || s.lfe) g.drawRoundedRectangle (box, 3.0f, 1.0f);
        else              g.drawEllipse (box, 1.0f);

        g.setColour (amount[c] > 0.55f ? Colours::background : Colours::text);
        g.setFont (juce::FontOptions (s.lfe || juce::String (s.label).length() > 2 ? 8.5f : 10.0f, juce::Font::bold));
        g.drawText (s.label, box.expanded (4.0f, 0.0f), juce::Justification::centred);
    }

    // The track's sound: left and right inputs, with the room it fills
    if (p != nullptr)
    {
        float leftX, rightX;
        p->getSourcePositions (leftX, rightX);
        const float y = p->yParam->getCurrentValue(), z = p->zParam->getCurrentValue(), size = p->sizeParam->getCurrentValue();
        const float scale = 1.0f - z * (1.0f - ceilingInset);   // higher up looks further in, like the ceiling speakers
        auto a = toScreen (leftX * scale, y * scale), b = toScreen (rightX * scale, y * scale);
        auto centre = (a + b) * 0.5f;

        if (size > 0.01f)
        {
            const float radius = size * room.getWidth() * 0.5f + 8.0f;
            g.setColour (Colours::accentBlue.withAlpha (0.15f));
            g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre));
        }

        g.setColour (Colours::accentBlue.withAlpha (0.7f));
        g.drawLine ({ a, b }, 2.0f);
        const float dot = 6.0f + 4.0f * z;
        auto drawDot = [&] (juce::Point<float> at, const char* text)
        {
            auto box = juce::Rectangle<float> (dot * 2.0f, dot * 2.0f).withCentre (at);
            g.setColour (Colours::accentBlue);
            g.fillEllipse (box);
            g.setColour (Colours::background);
            g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            g.drawText (text, box, juce::Justification::centred);
        };
        if (a.getDistanceFrom (b) < 3.0f)
            drawDot (centre, "");
        else
        {
            drawDot (a, "E");
            drawDot (b, "D");
        }

        if (z > 0.01f)
        {
            g.setColour (Colours::text);
            g.setFont (juce::FontOptions (10.0f));
            g.drawText ("altura "_t + juce::String (juce::roundToInt (z * 100.0f)) + "%",
                        juce::Rectangle<float> (70.0f, 12.0f).withCentre (centre.translated (0.0f, dot + 9.0f)), juce::Justification::centred);
        }
    }
}

void RoomView::moveTo (juce::Point<float> screen)
{
    auto p = getPanner();
    if (p == nullptr) return;
    const float z = p->zParam->getCurrentValue();
    const float scale = 1.0f - z * (1.0f - ceilingInset);
    auto at = toRoom (screen);
    p->xParam->setParameter (juce::jlimit (-1.0f, 1.0f, at.x / scale), juce::sendNotification);
    p->yParam->setParameter (juce::jlimit (-1.0f, 1.0f, at.y / scale), juce::sendNotification);
    repaint();
}

void RoomView::mouseDown (const juce::MouseEvent& e)
{
    auto p = getPanner();
    if (p == nullptr) return;
    p->edit.getUndoManager().beginNewTransaction();
    p->xParam->parameterChangeGestureBegin();
    p->yParam->parameterChangeGestureBegin();
    dragging = true;
    moveTo (e.position);
}

void RoomView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging) moveTo (e.position);
}

void RoomView::mouseUp (const juce::MouseEvent&)
{
    if (auto p = getPanner(); p != nullptr && dragging)
    {
        p->xParam->parameterChangeGestureEnd();
        p->yParam->parameterChangeGestureEnd();
    }
    dragging = false;
}

void RoomView::mouseDoubleClick (const juce::MouseEvent&)
{
    if (auto p = getPanner())
    {
        p->edit.getUndoManager().beginNewTransaction();
        p->xParam->setParameter (0.0f, juce::sendNotification);
        p->yParam->setParameter (1.0f, juce::sendNotification);
        repaint();
    }
}

//==============================================================================
SurroundCard::SurroundCard (AppState& s, SurroundPanner& p) : plugin (&p), state (s)
{
    addAndMakeVisible (room);
    room.setPanner (&p);
    positionLabel.setJustificationType (juce::Justification::centredLeft);
    positionLabel.setColour (juce::Label::textColourId, Colours::textDim);
    positionLabel.setFont (juce::FontOptions (11.0f));
    addAndMakeVisible (positionLabel);
    update();
}

SurroundCard::~SurroundCard() = default;

void SurroundCard::buildKnobs()
{
    knobs.clear();
    auto p = dynamic_cast<SurroundPanner*> (plugin.get());
    if (p == nullptr) return;
    juce::Array<te::AutomatableParameter*> params { p->widthParam.get(), p->sizeParam.get() };
    if (Surround::hasHeight (shownFormat))
        params.add (p->zParam.get());
    params.add (p->lfeParam.get());
    for (auto param : params)
        addAndMakeVisible (knobs.add (new ParamKnob (*param, state.project.getMidiLearn())));
    resized();
}

void SurroundCard::update()
{
    auto p = dynamic_cast<SurroundPanner*> (plugin.get());
    if (p == nullptr) return;
    const auto f = Surround::getFormat (state.edit());
    if (f != shownFormat)
    {
        shownFormat = f;
        room.setFormat (f);
        buildKnobs();
        repaint();
    }
    for (auto k : knobs) k->update();
    positionLabel.setText (p->xParam->getCurrentValueAsString() + ", " + p->yParam->getCurrentValueAsString(), juce::dontSendNotification);
    room.repaint();
}

int SurroundCard::getPreferredWidth() const
{
    const int roomSide = std::max (140, getHeight() - 40);
    const int columns = (knobs.size() + 1) / 2;
    return roomSide + 24 + columns * 70;
}

void SurroundCard::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    g.setColour (Colours::panelLight);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (Colours::accentBlue);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText ("Surround " + Surround::getShortName (shownFormat), getLocalBounds().removeFromTop (30).reduced (10, 0),
                juce::Justification::centredLeft);
}

void SurroundCard::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto top = r.removeFromTop (24);
    top.removeFromLeft (130);
    positionLabel.setBounds (top);
    const int roomSide = std::min (r.getHeight(), std::max (140, getHeight() - 40));
    room.setBounds (r.removeFromLeft (roomSide).withHeight (roomSide));
    r.removeFromLeft (8);
    for (int i = 0; i < knobs.size(); ++i)
        knobs[i]->setBounds (r.getX() + (i / 2) * 70, r.getY() + (i % 2) * 82, 66, 78);
}

//==============================================================================
SurroundMasterPanel::SurroundMasterPanel (AppState& s) : state (s)
{
    formatLabel.setText ("Formato (caixas de som)"_t, juce::dontSendNotification);
    monitorLabel.setText ("Ouvir a mixagem em"_t, juce::dontSendNotification);
    for (auto* l : { &formatLabel, &monitorLabel, &hintLabel })
    {
        l->setColour (juce::Label::textColourId, Colours::textDim);
        l->setFont (juce::FontOptions (12.0f));
        addAndMakeVisible (l);
    }
    hintLabel.setJustificationType (juce::Justification::topLeft);

    formatBox.addItemList (Surround::getFormatNames(), 1);
    formatBox.setTooltip ("Surround e Atmos: cada faixa ganha um card Surround no fim da cadeia para ser posicionada na sala, "
                          "e a exportação sai com um canal por caixa."_t);
    formatBox.onChange = [this]
    {
        const auto f = (Surround::Format) juce::jmax (0, formatBox.getSelectedItemIndex());
        if (f == Surround::getFormat (state.edit()))
            return;
        state.edit().getTransport().stop (false, false);
        state.edit().getUndoManager().beginNewTransaction();
        Surround::setFormat (state.project, f);
        refresh();
    };
    addAndMakeVisible (formatBox);

    monitorBox.onChange = [this]
    {
        Surround::setMonitor (state.edit(), (Surround::Monitor) juce::jmax (0, monitorBox.getSelectedItemIndex()));
    };
    monitorBox.setTooltip ("Fones: as caixas viram som 3D para fones de ouvido. Estéreo: a mistura que um aparelho estéreo faria. "
                           "Caixas de som: uma saída por caixa (precisa de uma interface com tantas saídas)."_t);
    addAndMakeVisible (monitorBox);
    addAndMakeVisible (room);

    refresh();
    startUiTimer (20);
}

void SurroundMasterPanel::refresh()
{
    const auto f = Surround::getFormat (state.edit());
    const bool on = f != Surround::Format::stereo;
    formatBox.setSelectedItemIndex ((int) f, juce::dontSendNotification);

    const int wanted = (int) Surround::getMonitor (state.edit());
    monitorBox.clear (juce::dontSendNotification);
    monitorBox.addItemList (Surround::getMonitorNames (f), 1);
    monitorBox.setSelectedItemIndex (wanted, juce::dontSendNotification);
    monitorBox.setEnabled (on);
    monitorLabel.setEnabled (on);

    room.setFormat (on ? f : Surround::Format::stereo);
    room.setVisible (on);
    hintLabel.setText (on ? "Cada faixa termina num card Surround: arraste o som pela sala. Loudness, limiter "
                            "e exportação usam todas as caixas."_t
                          : "Para mixar em 5.1, 7.1 ou Dolby Atmos (bed 7.1.4), escolha o formato aqui."_t,
                       juce::dontSendNotification);
    if (auto parent = getParentComponent())
        parent->resized();   // the Master tab makes room for the speakers
    resized();
}

void SurroundMasterPanel::timerCallback()
{
    // The project may have changed (new, open, undo)
    const auto f = Surround::getFormat (state.edit());
    if ((int) f != formatBox.getSelectedItemIndex() || (int) Surround::getMonitor (state.edit()) != monitorBox.getSelectedItemIndex())
        refresh();
    if (f == Surround::Format::stereo || ! isShowing())
        return;

    auto monitor = Surround::getMonitorPlugin (state.edit());
    const int n = Surround::getNumChannels (f);
    for (int c = 0; c < n; ++c)
    {
        const float peak = monitor != nullptr ? monitor->takePeak (c) : 0.0f;
        shown[c] = std::max (peak, shown[c] * 0.82f);
    }
    room.setLevels (shown, n);
}

void SurroundMasterPanel::paint (juce::Graphics&) {}

void SurroundMasterPanel::resized()
{
    auto r = getLocalBounds();
    if (room.isVisible())
    {
        const int side = std::min (r.getHeight(), r.getWidth() - 170);
        room.setBounds (r.removeFromRight (std::max (0, side)).withHeight (side));
        r.removeFromRight (8);
    }
    formatLabel.setBounds (r.removeFromTop (18));
    formatBox.setBounds (r.removeFromTop (26));
    r.removeFromTop (6);
    monitorLabel.setBounds (r.removeFromTop (18));
    monitorBox.setBounds (r.removeFromTop (26));
    r.removeFromTop (6);
    hintLabel.setBounds (r);
}

int SurroundMasterPanel::getPreferredWidth() const
{
    return Surround::isOn (state.edit()) ? 400 : 220;
}
}
