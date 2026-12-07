#include "model/PadController.h"
#include "model/Project.h"
#include "model/Session.h"

namespace imp
{
namespace
{
    // Novation: F0 00 20 29 02 <device> ...    Ableton Push: F0 00 21 1D 01 01 ...
    juce::uint8 launchpadDevice (PadController::Model m)
    {
        switch (m)
        {
            case PadController::Model::launchpadX:        return 0x0C;
            case PadController::Model::launchpadMiniMk3:  return 0x0D;
            case PadController::Model::launchpadProMk3:   return 0x0E;
            default:                                      return 0x0C;
        }
    }

    juce::MidiMessage sysex (std::initializer_list<int> bytes)   // without F0/F7
    {
        std::vector<juce::uint8> data;
        for (int b : bytes) data.push_back ((juce::uint8) (b & 0x7f));
        return juce::MidiMessage::createSysExMessage (data.data(), (int) data.size());
    }

    // Push: our own palette, programmed at start: 13 hues bright (1..13) and dim (14..26)
    constexpr int pushWhite = 27, pushDimWhite = 28, pushGreen = 29, pushRed = 30;
    constexpr float hues[] = { 0, 25, 45, 75, 115, 150, 175, 195, 215, 235, 260, 285, 320 };
    constexpr int numHues = 13;

    int hueSlot (juce::Colour c)
    {
        const float h = c.getHue() * 360.0f;
        int best = 0;
        float bestDistance = 1000.0f;
        for (int i = 0; i < numHues; ++i)
        {
            const float d = std::min (std::abs (h - hues[i]), 360.0f - std::abs (h - hues[i]));
            if (d < bestDistance) { bestDistance = d; best = i; }
        }
        return best;
    }

    // Launchpad's built-in palette: the brightest of each colour group
    constexpr int lpOff = 0, lpWhite = 3, lpRed = 5, lpGreen = 21;
}

std::optional<PadController::Model> PadController::detect (const juce::String& portName)
{
    const auto n = portName.toLowerCase();
    // Launchpads have a DAW port and a MIDI port: programmer mode lives on the MIDI one
    if (n.contains ("daw"))
        return std::nullopt;
    if (n.contains ("lpx") || n.contains ("launchpad x"))                               return Model::launchpadX;
    if (n.contains ("lpminimk3") || n.contains ("launchpad mini mk3"))                  return Model::launchpadMiniMk3;
    if (n.contains ("lppromk3") || n.contains ("launchpad pro mk3"))                    return Model::launchpadProMk3;
    // Push: the user port (or the only port, on Windows)
    if (n.contains ("live port"))
        return std::nullopt;
    if (n.contains ("push 2"))                                                          return Model::push2;
    if (n.contains ("push 3"))                                                          return Model::push3;
    return std::nullopt;
}

juce::String PadController::getModelName (Model m)
{
    switch (m)
    {
        case Model::launchpadX:       return "Launchpad X";
        case Model::launchpadMiniMk3: return "Launchpad Mini MK3";
        case Model::launchpadProMk3:  return "Launchpad Pro MK3";
        case Model::push2:            return "Push 2";
        case Model::push3:            return "Push 3";
    }
    return {};
}

PadController::PadController (Model m, Project& p, Sender s) : model (m), project (p), send (std::move (s)) {}

PadController::~PadController()
{
    if (running)
        stop();
}

//==============================================================================
int PadController::padNote (int column, int row) const
{
    if (isLaunchpad (model))
        return (8 - row) * 10 + column + 1;     // 11 (bottom left) .. 88 (top right)
    return 36 + (7 - row) * 8 + column;         // 36 (bottom left) .. 99 (top right)
}

std::optional<std::pair<int, int>> PadController::padFromNote (int note) const
{
    if (isLaunchpad (model))
    {
        const int r = note / 10, c = note % 10;
        if (r >= 1 && r <= 8 && c >= 1 && c <= 8)
            return std::make_pair (c - 1, 8 - r);
        return std::nullopt;
    }
    if (note >= 36 && note <= 99)
        return std::make_pair ((note - 36) % 8, 7 - (note - 36) / 8);
    return std::nullopt;
}

int PadController::sceneButton (int row) const
{
    return isLaunchpad (model) ? (8 - row) * 10 + 9    // right column, 89 at the top
                               : 43 - row;             // Push: 1/4 (43) at the top .. 1/32t (36)
}

namespace cc
{
    // Launchpad top row
    constexpr int lpUp = 91, lpDown = 92, lpLeft = 93, lpRight = 94;
    // Push 2/3
    constexpr int pushLeft = 44, pushRight = 45, pushUp = 46, pushDown = 47, pushPlay = 85, pushStopClip = 29, pushMetronome = 9;
}

//==============================================================================
juce::Array<te::AudioTrack*> PadController::getColumns() const
{
    juce::Array<te::AudioTrack*> columns;
    for (auto t : project.getTracks())
        if (getTrackKind (*t) != TrackKind::returnBus)
            columns.add (t);
    return columns;
}

PadController::Light PadController::getPadLight (int column, int row) const
{
    auto columns = getColumns();
    auto track = columns[trackOffset + column];
    if (track == nullptr)
        return Light::off;
    auto slot = Session::getSlot (*track, sceneOffset + row);
    if (slot == nullptr)
        return Light::off;
    switch (Session::getState (*slot))
    {
        case Session::SlotState::empty:    return Light::off;
        case Session::SlotState::stopped:  return Light::colour;
        case Session::SlotState::queued:   return Light::queued;
        case Session::SlotState::playing:  return Light::playing;
        case Session::SlotState::stopping: return Light::stopping;
    }
    return Light::off;
}

//==============================================================================
void PadController::sendModeSysex (bool takeOver)
{
    if (isLaunchpad (model))
        send (sysex ({ 0x00, 0x20, 0x29, 0x02, launchpadDevice (model), 0x0E, takeOver ? 1 : 0 }));
    else
        send (sysex ({ 0x00, 0x21, 0x1D, 0x01, 0x01, 0x0A, takeOver ? 1 : 0 }));   // MIDI mode: user / Live
}

void PadController::sendPushPalette()
{
    auto entry = [this] (int index, juce::Colour c)
    {
        const int r = c.getRed(), g = c.getGreen(), b = c.getBlue(), w = (r + g + b) / 3;
        send (sysex ({ 0x00, 0x21, 0x1D, 0x01, 0x01, 0x03, index, r & 0x7f, r >> 7, g & 0x7f, g >> 7, b & 0x7f, b >> 7, w & 0x7f, w >> 7 }));
    };
    for (int i = 0; i < numHues; ++i)
    {
        entry (1 + i, juce::Colour::fromHSV (hues[i] / 360.0f, 0.9f, 1.0f, 1.0f));
        entry (1 + numHues + i, juce::Colour::fromHSV (hues[i] / 360.0f, 0.9f, 0.22f, 1.0f));
    }
    entry (pushWhite, juce::Colours::white);
    entry (pushDimWhite, juce::Colour (0xff383838));
    entry (pushGreen, juce::Colour (0xff00ff20));
    entry (pushRed, juce::Colour (0xffff1000));
    send (sysex ({ 0x00, 0x21, 0x1D, 0x01, 0x01, 0x05 }));   // reapply the palette
}

void PadController::start()
{
    running = true;
    sendModeSysex (true);
    if (! isLaunchpad (model))
        sendPushPalette();
    invalidate();
    refresh();
}

void PadController::stop()
{
    // Lights off, then back to the controller's own mode
    for (int row = 0; row < 8; ++row)
    {
        for (int col = 0; col < 8; ++col)
            setPad (padNote (col, row), Light::off, {});
        setButton (sceneButton (row), Light::off, {});
    }
    for (int b : isLaunchpad (model) ? std::vector<int> { cc::lpUp, cc::lpDown, cc::lpLeft, cc::lpRight }
                                     : std::vector<int> { cc::pushUp, cc::pushDown, cc::pushLeft, cc::pushRight, cc::pushPlay, cc::pushStopClip })
        setButton (b, Light::off, {});
    sendModeSysex (false);
    running = false;
}

void PadController::invalidate()
{
    sentPads.clear();
    sentButtons.clear();
}

//==============================================================================
int PadController::paletteIndexFor (juce::Colour c, bool dim) const
{
    if (c.getSaturation() < 0.15f)
        return dim ? pushDimWhite : pushWhite;
    return 1 + hueSlot (c) + (dim ? numHues : 0);
}

void PadController::sendLed (bool isPad, int number, Light light, juce::Colour colour)
{
    if (isLaunchpad (model))
    {
        // LED SysEx: type 0 palette, 1 flashing (two colours), 2 pulsing, 3 RGB (0-127)
        std::vector<int> spec;
        switch (light)
        {
            case Light::off:       spec = { 0, number, lpOff }; break;
            case Light::playing:   spec = { 2, number, lpGreen }; break;
            case Light::queued:    spec = { 1, number, lpOff, lpGreen }; break;
            case Light::stopping:  spec = { 1, number, lpOff, lpRed }; break;
            case Light::colour:
            case Light::dimColour:
            {
                const float k = light == Light::dimColour ? 0.18f : 1.0f;
                auto c = colour.getSaturation() < 0.15f ? juce::Colours::white : colour;
                spec = { 3, number, (int) (c.getRed() * k) >> 1, (int) (c.getGreen() * k) >> 1, (int) (c.getBlue() * k) >> 1 };
                break;
            }
        }
        std::vector<juce::uint8> data { 0x00, 0x20, 0x29, 0x02, launchpadDevice (model), 0x03 };
        for (int b : spec) data.push_back ((juce::uint8) (b & 0x7f));
        send (juce::MidiMessage::createSysExMessage (data.data(), (int) data.size()));
        return;
    }

    // Push: the channel picks the animation (1 static, 10 pulsing 1/4, 14 blinking 1/8)
    int channel = 1, value = 0;
    switch (light)
    {
        case Light::off:       value = 0; break;
        case Light::colour:    value = paletteIndexFor (colour, false); break;
        case Light::dimColour: value = paletteIndexFor (colour, true); break;
        case Light::playing:   value = pushGreen; channel = 10; break;
        case Light::queued:    value = pushGreen; channel = 14; break;
        case Light::stopping:  value = pushRed;   channel = 14; break;
    }
    send (isPad ? juce::MidiMessage::noteOn (channel, number, (juce::uint8) value)
                : juce::MidiMessage::controllerEvent (channel, number, value));
}

void PadController::setPad (int note, Light light, juce::Colour colour)
{
    Led led { (int) light, light == Light::colour || light == Light::dimColour ? colour.getARGB() : 0u };
    if (auto it = sentPads.find (note); it != sentPads.end() && it->second == led)
        return;
    sentPads[note] = led;
    sendLed (true, note, light, colour);
}

void PadController::setButton (int number, Light light, juce::Colour colour)
{
    Led led { (int) light, light == Light::colour || light == Light::dimColour ? colour.getARGB() : 0u };
    if (auto it = sentButtons.find (number); it != sentButtons.end() && it->second == led)
        return;
    sentButtons[number] = led;
    sendLed (false, number, light, colour);
}

void PadController::refresh()
{
    if (! running)
        return;

    auto& edit = project.getEdit();
    auto columns = getColumns();
    const int scenes = Session::getNumScenes (edit);

    for (int row = 0; row < 8; ++row)
    {
        bool sceneHasClips = false;
        for (int col = 0; col < 8; ++col)
        {
            auto track = columns[trackOffset + col];
            const auto light = getPadLight (col, row);
            setPad (padNote (col, row), light, track != nullptr ? track->getColour() : juce::Colour());
            sceneHasClips = sceneHasClips || light != Light::off;
        }
        for (int col = 0; col < columns.size() && ! sceneHasClips; ++col)
            if (auto slot = Session::getSlot (*columns[col], sceneOffset + row))
                sceneHasClips = Session::getState (*slot) != Session::SlotState::empty;
        setButton (sceneButton (row), sceneOffset + row < scenes && sceneHasClips ? Light::dimColour : Light::off, juce::Colours::white);
    }

    auto arrow = [this] (int number, bool can) { setButton (number, can ? Light::colour : Light::off, juce::Colours::white); };
    const bool up = sceneOffset > 0, down = sceneOffset + 1 < scenes, left = trackOffset > 0, right = trackOffset + 1 < columns.size();
    if (isLaunchpad (model))
    {
        arrow (cc::lpUp, up); arrow (cc::lpDown, down); arrow (cc::lpLeft, left); arrow (cc::lpRight, right);
    }
    else
    {
        arrow (cc::pushUp, up); arrow (cc::pushDown, down); arrow (cc::pushLeft, left); arrow (cc::pushRight, right);
        setButton (cc::pushPlay, edit.getTransport().isPlaying() ? Light::playing : Light::colour, juce::Colours::white);
        setButton (cc::pushStopClip, Session::isAnyTrackInSession (edit) ? Light::colour : Light::dimColour, juce::Colours::white);
    }
}

void PadController::scroll (int tracks, int scenes)
{
    const int numTracks = getColumns().size();
    const int numScenes = Session::getNumScenes (project.getEdit());
    trackOffset = juce::jlimit (0, std::max (0, numTracks - 1), trackOffset + tracks);
    sceneOffset = juce::jlimit (0, std::max (0, numScenes - 1), sceneOffset + scenes);
    refresh();
}

//==============================================================================
bool PadController::handleIncoming (const juce::MidiMessage& m)
{
    if (! running)
        return false;
    auto& edit = project.getEdit();

    if (m.isNoteOn() && m.getVelocity() > 0)
    {
        auto pad = padFromNote (m.getNoteNumber());
        if (! pad)
            return false;
        auto columns = getColumns();
        auto track = columns[trackOffset + pad->first];
        if (track == nullptr)
            return true;
        const int scene = sceneOffset + pad->second;
        if (auto clip = Session::getClip (*track, scene))
            Session::launchClip (*clip);
        else if (Session::isTrackInSession (*track))
            Session::stopTrack (*track);   // an empty slot stops the column, like in Live
        refresh();
        return true;
    }

    if (m.isNoteOff() || (m.isNoteOn() && m.getVelocity() == 0))
        return padFromNote (m.getNoteNumber()).has_value();

    if (m.isController())
    {
        const int number = m.getControllerNumber();
        if (m.getControllerValue() == 0)
            return true;   // button released

        for (int row = 0; row < 8; ++row)
            if (number == sceneButton (row))
            {
                if (sceneOffset + row < Session::getNumScenes (edit))
                    Session::launchScene (edit, sceneOffset + row);
                refresh();
                return true;
            }

        if (isLaunchpad (model))
        {
            switch (number)
            {
                case cc::lpUp:    scroll (0, -1); return true;
                case cc::lpDown:  scroll (0, 1);  return true;
                case cc::lpLeft:  scroll (-1, 0); return true;
                case cc::lpRight: scroll (1, 0);  return true;
                default: break;
            }
        }
        else
        {
            switch (number)
            {
                case cc::pushUp:        scroll (0, -1); return true;
                case cc::pushDown:      scroll (0, 1);  return true;
                case cc::pushLeft:      scroll (-1, 0); return true;
                case cc::pushRight:     scroll (1, 0);  return true;
                case cc::pushStopClip:  Session::stopAll (edit); refresh(); return true;
                case cc::pushMetronome: project.setMetronome (! project.isMetronomeOn()); return true;
                case cc::pushPlay:
                {
                    auto& t = edit.getTransport();
                    if (t.isPlaying()) t.stop (false, false);
                    else               t.play (false);
                    refresh();
                    return true;
                }
                default: break;
            }
        }
    }
    return false;
}
}
