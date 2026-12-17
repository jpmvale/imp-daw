#include "model/Takes.h"
#include "model/Language.h"

namespace imp::Takes
{
static juce::ValueTree takesTree (te::Clip& c)    { return c.state.getChildWithName (te::IDs::TAKES); }

static juce::File takeFile (te::WaveAudioClip& c, int index)
{
    auto take = takesTree (c).getChild (index);
    if (! take.isValid())
        return {};
    return te::SourceFileReference::findFileFromString (c.edit, take[te::IDs::source].toString());
}

int getNumTakes (te::Clip& c)
{
    if (auto mc = dynamic_cast<te::MidiClip*> (&c))
        return mc->hasAnyTakes() ? mc->getNumTakes (true) : 0;
    if (auto wc = dynamic_cast<te::WaveAudioClip*> (&c))
        return wc->hasAnyTakes() ? takesTree (c).getNumChildren() : 0;
    return 0;
}

int getCurrentTake (te::Clip& c)
{
    if (getNumTakes (c) == 0)
        return -1;

    if (auto mc = dynamic_cast<te::MidiClip*> (&c))
        return mc->getCurrentTake();

    if (auto wc = dynamic_cast<te::WaveAudioClip*> (&c))
    {
        auto current = wc->getSourceFileReference().getFile();
        for (int i = 0; i < getNumTakes (c); ++i)
            if (takeFile (*wc, i) == current)
                return i;
    }
    return -1;
}

bool setCurrentTake (te::Clip& c, int index)
{
    if (! juce::isPositiveAndBelow (index, getNumTakes (c)))
        return false;

    if (auto mc = dynamic_cast<te::MidiClip*> (&c))
    {
        mc->setCurrentTake (index);
        return mc->getCurrentTake() == index;
    }

    if (auto wc = dynamic_cast<te::WaveAudioClip*> (&c))
    {
        auto f = takeFile (*wc, index);
        if (! f.existsAsFile())
            return false;
        if (f != wc->getSourceFileReference().getFile())
            wc->getSourceFileReference().setToFile (f, te::SourceFileReference::PathStyle::chooseBest, false);
        return true;
    }
    return false;
}

juce::StringArray getTakeNames (te::Clip& c)
{
    juce::StringArray names;
    for (int i = 0; i < getNumTakes (c); ++i)
        names.add ("Tomada "_t + juce::String (i + 1));
    return names;
}

void keepOnlyCurrentTake (te::Clip& c)
{
    if (getNumTakes (c) > 0)
        c.clearTakes();
}

void selectLastTakes (const juce::ReferenceCountedArray<te::Clip>& clips)
{
    for (auto c : clips)
        if (c != nullptr)
            if (auto n = getNumTakes (*c); n > 1)
                setCurrentTake (*c, n - 1);
}
}
