#include "ui/WarpView.h"
#include "ui/Theme.h"
#include "ui/Strings.h"
#include "model/Language.h"

namespace imp
{
namespace W = AudioWarp;

WarpView::WarpView (AppState& s) : state (s)
{
    setRepaintsOnMouseActivity (false);
    setTooltip ("Arraste um marcador para levar aquele momento do som a outro tempo; duplo clique cria ou tira um marcador; Alt solta da grade"_t);
}

WarpView::~WarpView() = default;

void WarpView::setClip (te::WaveAudioClip* c)
{
    if (c != clip.get())
        markers.clear();
    clip = c;
    syncFromClip();
}

void WarpView::syncFromClip()
{
    if (clip == nullptr)
    {
        markers.clear();
        thumbnail.reset();
        thumbnailFile = juce::File();
        repaint();
        return;
    }

    bpm = W::getBpm (*clip);
    auto fromClip = W::getMarkers (*clip);

    // Markers added here and not moved yet don't change the audio, so the clip doesn't keep
    // them: keep them while the clip still plays its original at this tempo
    bool keepLocal = ! W::isWarped (*clip) && markers.size() > 2 && ! fromClip.empty()
                     && std::abs (markers.back().source - fromClip.back().source) < 1.0e-6;
    for (auto& m : markers)
        keepLocal = keepLocal && std::abs (m.beat - m.source * bpm / 60.0) < 1.0e-6;
    if (! keepLocal)
        markers = fromClip;

    const auto file = W::getOriginalFile (*clip);
    if (file != thumbnailFile)
    {
        thumbnailFile = file;
        auto& engine = state.edit().engine;
        thumbnail = std::make_unique<te::SmartThumbnail> (engine, te::AudioFile (engine, file), *this, &state.edit());
    }
    repaint();
}

double WarpView::totalBeats() const
{
    return markers.empty() ? 4.0 : std::max (1.0, markers.back().beat);
}

float WarpView::xForBeat (double beat) const
{
    return (float) (beat / totalBeats() * getWidth());
}

double WarpView::beatForX (float x) const
{
    return juce::jlimit (0.0, totalBeats(), (double) x / std::max (1, getWidth()) * totalBeats());
}

int WarpView::markerAt (float x) const
{
    int best = -1;
    float bestDist = 6.0f;
    for (int i = 0; i < (int) markers.size(); ++i)
    {
        const float d = std::abs (xForBeat (markers[(size_t) i].beat) - x);
        if (d < bestDist) { best = i; bestDist = d; }
    }
    return best;
}

W::Markers WarpView::shownMarkers() const
{
    auto shown = markers;
    if (juce::isPositiveAndBelow (dragging, (int) shown.size()))
        shown[(size_t) dragging].beat = dragBeat;
    return shown;
}

void WarpView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Colours::background);
    g.fillRoundedRectangle (r, 4.0f);
    if (clip == nullptr || markers.size() < 2)
        return;

    // Beat grid: bars brighter, numbered
    const double beats = totalBeats();
    const double pxPerBeat = getWidth() / beats;
    const int step = pxPerBeat < 6.0 ? 4 : 1;
    g.setFont (juce::FontOptions (10.0f));
    for (int b = 0; b <= (int) beats; b += step)
    {
        const float x = xForBeat (b);
        const bool bar = b % 4 == 0;
        g.setColour (bar ? Colours::gridStrong.brighter (0.3f) : Colours::gridStrong);
        g.drawVerticalLine ((int) x, 14.0f, r.getBottom());
        if (bar && (pxPerBeat * 4.0 > 18.0 || b % 16 == 0))
        {
            g.setColour (Colours::textDim);
            g.drawText (juce::String (b / 4 + 1), (int) x + 2, 14, 24, 12, juce::Justification::left);
        }
    }

    // The original audio, each stretch between two markers drawn over its beats
    const auto shown = shownMarkers();
    if (thumbnail != nullptr)
    {
        auto wave = getLocalBounds().withTrimmedTop (16).reduced (0, 4);
        g.setColour (Colours::accentBlue);
        for (size_t i = 0; i + 1 < shown.size(); ++i)
        {
            const float x1 = xForBeat (shown[i].beat), x2 = xForBeat (shown[i + 1].beat);
            if (x2 - x1 < 1.0f || shown[i + 1].source <= shown[i].source) continue;
            auto seg = juce::Rectangle<int>::leftTopRightBottom ((int) x1, wave.getY(), (int) std::ceil (x2), wave.getBottom());
            thumbnail->drawChannels (g, seg, te::TimeRange (te::TimePosition::fromSeconds (shown[i].source),
                                                            te::TimePosition::fromSeconds (shown[i + 1].source)), 1.0f);
        }
        if (thumbnail->isGeneratingProxy())
        {
            g.setColour (Colours::textDim);
            g.drawText ("Lendo o arquivo..."_t, getLocalBounds(), juce::Justification::centred);
        }
    }

    // Markers: a handle on top and a line down
    for (int i = 0; i < (int) shown.size(); ++i)
    {
        const float x = xForBeat (shown[(size_t) i].beat);
        const bool active = i == hovered || i == dragging;
        const auto colour = i == 0 ? Colours::textDim : (active ? Colours::text : Colours::mute);
        g.setColour (colour.withAlpha (active ? 1.0f : 0.8f));
        g.drawVerticalLine ((int) x, 14.0f, r.getBottom());
        juce::Path handle;
        handle.addTriangle (x - 6.0f, 1.0f, x + 6.0f, 1.0f, x, 13.0f);
        g.fillPath (handle);
    }

    // Readout while dragging, help otherwise
    g.setFont (juce::FontOptions (10.5f));
    g.setColour (Colours::text);
    if (dragging > 0)
    {
        const double b = dragBeat;
        g.drawText ("Tempo "_t + juce::String (b / 4.0 + 1.0, 2) + "  (" + juce::String (b, 2) + " tempos)"_t,
                    getLocalBounds().reduced (8, 18), juce::Justification::topRight);
    }
    else
    {
        g.setColour (Colours::textDim);
        if (getHeight() >= 90)
            g.drawText ("Arraste um marcador para levar aquele momento do som a outro tempo; duplo clique cria ou tira um marcador; Alt solta da grade"_t,
                        getLocalBounds().reduced (8, 4), juce::Justification::bottomLeft);
    }
}

void WarpView::mouseMove (const juce::MouseEvent& e)
{
    const int m = markerAt (e.position.x);
    setMouseCursor (m > 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    if (m != hovered) { hovered = m; repaint(); }
}

void WarpView::mouseExit (const juce::MouseEvent&)
{
    if (hovered >= 0) { hovered = -1; repaint(); }
}

void WarpView::mouseDown (const juce::MouseEvent& e)
{
    dragging = -1;
    if (clip == nullptr) return;
    const int m = markerAt (e.position.x);

    if (e.mods.isPopupMenu())
    {
        if (m <= 0 || m >= (int) markers.size() - 1) return;
        juce::PopupMenu menu;
        juce::Component::SafePointer<WarpView> safe (this);
        menu.addItem ("Tirar este marcador"_t, [safe, m] { if (safe != nullptr) safe->removeMarker (m); });
        menu.showMenuAsync ({});
        return;
    }

    if (m > 0)   // the first marker stays at the start of the audio
    {
        dragging = m;
        dragBeat = markers[(size_t) m].beat;
    }
}

void WarpView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging <= 0) return;
    double beat = beatForX (e.position.x);
    if (! e.mods.isAltDown())
        beat = std::round (beat * 4.0) / 4.0;   // 1/16 grid
    const double gap = 1.0 / 32.0;
    const double lo = markers[(size_t) dragging - 1].beat + gap;
    const double hi = dragging + 1 < (int) markers.size() ? markers[(size_t) dragging + 1].beat - gap : beat + 1.0e6;
    dragBeat = juce::jlimit (lo, std::max (lo, hi), beat);
    repaint();
}

void WarpView::mouseUp (const juce::MouseEvent&)
{
    const int m = dragging;
    dragging = -1;
    if (m <= 0 || clip == nullptr) { repaint(); return; }
    if (std::abs (markers[(size_t) m].beat - dragBeat) < 1.0e-9) { repaint(); return; }
    markers[(size_t) m].beat = dragBeat;
    applyMarkers();
}

void WarpView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (clip == nullptr || markers.size() < 2) return;
    const int m = markerAt (e.position.x);
    if (m >= 0)
    {
        if (m > 0 && m < (int) markers.size() - 1)
            removeMarker (m);
        return;
    }

    // A new marker at the audio that plays there now (nothing changes until it is moved)
    const double beat = beatForX (e.position.x);
    const double source = W::beatToSource (markers, beat);
    auto it = std::lower_bound (markers.begin(), markers.end(), beat, [] (const W::Marker& a, double b) { return a.beat < b; });
    markers.insert (it, { source, beat });
    repaint();
}

void WarpView::removeMarker (int index)
{
    if (index <= 0 || index >= (int) markers.size() - 1) return;
    markers.erase (markers.begin() + index);
    applyMarkers();
}

bool WarpView::applyMarkers()
{
    if (clip == nullptr) return false;
    juce::MouseCursor::showWaitCursor();
    state.edit().getUndoManager().beginNewTransaction();
    const bool ok = W::apply (*clip, markers, bpm, state.project.getAudioFolder());
    juce::MouseCursor::hideWaitCursor();
    syncFromClip();
    return ok;
}
}
