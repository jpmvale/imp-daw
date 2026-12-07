#include "model/AtmosExport.h"
#include "model/Project.h"
#include "model/Exporter.h"
#include "model/Surround.h"

namespace imp::Atmos
{
static juce::String tr (const char* utf8)   { return juce::String::fromUTF8 (utf8); }

static juce::String hex (juce::int64 v, int digits)
{
    return juce::String::toHexString (v).toLowerCase().paddedLeft ('0', digits);
}

static constexpr int firstObjectId = 0x100b;   // Dolby keeps 0x1001-0x100a for a bed
static juce::String objectHex (int i)          { return hex (firstObjectId + i, 4); }

juce::String formatTime (double seconds)
{
    const auto total = (juce::int64) std::llround (std::max (0.0, seconds) * 100000.0);
    const auto h = total / (3600 * (juce::int64) 100000), m = (total / (60 * 100000)) % 60, s = (total / 100000) % 60, z = total % 100000;
    return juce::String (h).paddedLeft ('0', 2) + ":" + juce::String (m).paddedLeft ('0', 2) + ":"
         + juce::String (s).paddedLeft ('0', 2) + "." + juce::String (z).paddedLeft ('0', 5);
}

static juce::String escape (const juce::String& s)
{
    return s.replace ("&", "&amp;").replace ("<", "&lt;").replace (">", "&gt;").replace ("\"", "&quot;");
}

static juce::String number (float v)
{
    return juce::String (juce::jlimit (-1.0f, 1.0f, v), 6);
}

juce::String buildAdmXml (const juce::String& programmeName, const std::vector<Object>& objects,
                          const juce::StringArray& contentNames, const std::vector<int>& contentOfObject,
                          double lengthSeconds, int bitDepth)
{
    juce::String x;
    x.preallocateBytes (4096 + objects.size() * 2048);
    x << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      << "<ebuCoreMain xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns=\"urn:ebu:metadata-schema:ebuCore_2014\" "
         "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" schema=\"EBU_CORE_20140201.xsd\" xml:lang=\"en\">\n"
      << "<coreMetadata>\n<format>\n<audioFormatExtended>\n";

    const auto end = formatTime (lengthSeconds);
    x << "<audioProgramme audioProgrammeID=\"APR_1001\" audioProgrammeName=\"" << escape (programmeName)
      << "\" start=\"00:00:00.00000\" end=\"" << end << "\">\n";
    for (int c = 0; c < contentNames.size(); ++c)
        x << "  <audioContentIDRef>ACO_" << hex (0x1001 + c, 4) << "</audioContentIDRef>\n";
    x << "</audioProgramme>\n";

    for (int c = 0; c < contentNames.size(); ++c)
    {
        x << "<audioContent audioContentID=\"ACO_" << hex (0x1001 + c, 4) << "\" audioContentName=\"" << escape (contentNames[c]) << "\">\n";
        for (size_t i = 0; i < objects.size(); ++i)
            if (contentOfObject[i] == c)
                x << "  <audioObjectIDRef>AO_" << objectHex ((int) i) << "</audioObjectIDRef>\n";
        x << "  <dialogue mixedContentKind=\"0\">2</dialogue>\n</audioContent>\n";
    }

    for (size_t i = 0; i < objects.size(); ++i)
    {
        const auto id = objectHex ((int) i);
        x << "<audioObject audioObjectID=\"AO_" << id << "\" audioObjectName=\"" << escape (objects[i].name)
          << "\" start=\"00:00:00.00000\" duration=\"" << end << "\">\n"
          << "  <audioPackFormatIDRef>AP_0003" << id << "</audioPackFormatIDRef>\n"
          << "  <audioTrackUIDRef>ATU_" << hex ((juce::int64) i + 1, 8) << "</audioTrackUIDRef>\n"
          << "</audioObject>\n";
    }

    for (size_t i = 0; i < objects.size(); ++i)
    {
        const auto id = objectHex ((int) i);
        x << "<audioPackFormat audioPackFormatID=\"AP_0003" << id << "\" audioPackFormatName=\"" << escape (objects[i].name)
          << "\" typeLabel=\"0003\" typeDefinition=\"Objects\">\n"
          << "  <audioChannelFormatIDRef>AC_0003" << id << "</audioChannelFormatIDRef>\n</audioPackFormat>\n";
    }

    for (size_t i = 0; i < objects.size(); ++i)
    {
        const auto id = objectHex ((int) i);
        x << "<audioChannelFormat audioChannelFormatID=\"AC_0003" << id << "\" audioChannelFormatName=\"" << escape (objects[i].name)
          << "\" typeLabel=\"0003\" typeDefinition=\"Objects\">\n";
        int n = 1;
        for (auto& b : objects[i].blocks)
        {
            x << "  <audioBlockFormat audioBlockFormatID=\"AB_0003" << id << "_" << hex (n, 8) << "\" rtime=\"" << formatTime (b.start)
              << "\" duration=\"" << formatTime (b.duration) << "\">\n"
              << "    <cartesian>1</cartesian>\n"
              << "    <position coordinate=\"X\">" << number (b.x) << "</position>\n"
              << "    <position coordinate=\"Y\">" << number (b.y) << "</position>\n"
              << "    <position coordinate=\"Z\">" << number (b.z) << "</position>\n";
            if (b.size > 0.0005f)   // the three must be there together, and equal
                x << "    <width>" << number (b.size) << "</width>\n    <depth>" << number (b.size)
                  << "</depth>\n    <height>" << number (b.size) << "</height>\n";
            // The first block starts there; later ones glide over 250 samples, as Dolby's profile asks
            x << "    <jumpPosition interpolationLength=\"" << (n == 1 ? juce::String ("0") : juce::String (250.0 / sampleRate, 6)) << "\">1</jumpPosition>\n"
              << "  </audioBlockFormat>\n";
            ++n;
        }
        x << "</audioChannelFormat>\n";
    }

    for (size_t i = 0; i < objects.size(); ++i)
    {
        const auto id = objectHex ((int) i);
        x << "<audioStreamFormat audioStreamFormatID=\"AS_0003" << id << "\" audioStreamFormatName=\"PCM_" << escape (objects[i].name)
          << "\" formatLabel=\"0001\" formatDefinition=\"PCM\">\n"
          << "  <audioChannelFormatIDRef>AC_0003" << id << "</audioChannelFormatIDRef>\n"
          << "  <audioPackFormatIDRef>AP_0003" << id << "</audioPackFormatIDRef>\n"
          << "  <audioTrackFormatIDRef>AT_0003" << id << "_01</audioTrackFormatIDRef>\n"
          << "</audioStreamFormat>\n";
    }

    for (size_t i = 0; i < objects.size(); ++i)
    {
        const auto id = objectHex ((int) i);
        x << "<audioTrackFormat audioTrackFormatID=\"AT_0003" << id << "_01\" audioTrackFormatName=\"PCM_" << escape (objects[i].name)
          << "\" formatLabel=\"0001\" formatDefinition=\"PCM\">\n"
          << "  <audioStreamFormatIDRef>AS_0003" << id << "</audioStreamFormatIDRef>\n</audioTrackFormat>\n";
    }

    for (size_t i = 0; i < objects.size(); ++i)
    {
        const auto id = objectHex ((int) i);
        x << "<audioTrackUID UID=\"ATU_" << hex ((juce::int64) i + 1, 8) << "\" sampleRate=\"" << (int) sampleRate
          << "\" bitDepth=\"" << bitDepth << "\">\n"
          << "  <audioTrackFormatIDRef>AT_0003" << id << "_01</audioTrackFormatIDRef>\n"
          << "  <audioPackFormatIDRef>AP_0003" << id << "</audioPackFormatIDRef>\n</audioTrackUID>\n";
    }

    x << "</audioFormatExtended>\n</format>\n</coreMetadata>\n</ebuCoreMain>\n";
    return x;
}

juce::MemoryBlock buildChna (int numObjects)
{
    juce::MemoryOutputStream out;
    out.writeShort ((short) numObjects);   // tracks
    out.writeShort ((short) numObjects);   // UIDs in use
    auto fixed = [&out] (const juce::String& s, int size)
    {
        char buffer[16] {};
        s.copyToUTF8 (buffer, (size_t) size + 1);
        out.write (buffer, (size_t) size);
    };
    for (int i = 0; i < numObjects; ++i)
    {
        const auto id = objectHex (i);
        out.writeShort ((short) (i + 1));             // trackIndex, from 1
        fixed ("ATU_" + hex (i + 1, 8), 12);
        fixed ("AT_0003" + id + "_01", 14);
        fixed ("AP_0003" + id, 11);
        out.writeByte (0);                            // pad
    }
    return out.getMemoryBlock();
}

//==============================================================================
/** Writes the BW64 (or plain RIFF, when it fits) header, the chna and axml chunks and the data. */
class Writer
{
public:
    Writer (juce::OutputStream& o, int channels, juce::int64 frames, const juce::MemoryBlock& chna, const juce::String& axml)
        : out (o), numChannels (channels), numFrames (frames)
    {
        const auto xml = axml.toUTF8();
        const auto xmlSize = (juce::uint64) xml.sizeInBytes() - 1;
        const auto dataSize = (juce::uint64) frames * (juce::uint64) channels * 3;
        const auto pad = [] (juce::uint64 v) { return v + (v & 1); };
        const auto riffSize = 4 + (8 + 16) + (8 + pad (chna.getSize())) + (8 + pad (xmlSize)) + (8 + pad (dataSize));
        const bool big = riffSize + 36 > 0xFFFFFFF0ull;

        out.write (big ? "BW64" : "RIFF", 4);
        out.writeInt (big ? -1 : (int) (juce::uint32) riffSize);
        out.write ("WAVE", 4);
        if (big)
        {
            out.write ("ds64", 4);
            out.writeInt (28);
            out.writeInt64 ((juce::int64) (riffSize + 36));
            out.writeInt64 ((juce::int64) dataSize);
            out.writeInt64 (frames);
            out.writeInt (0);
        }
        out.write ("fmt ", 4);
        out.writeInt (16);
        out.writeShort (1);                                   // PCM
        out.writeShort ((short) channels);
        out.writeInt ((int) sampleRate);
        out.writeInt ((int) sampleRate * channels * 3);
        out.writeShort ((short) (channels * 3));
        out.writeShort (24);

        out.write ("chna", 4);
        out.writeInt ((int) chna.getSize());
        out.write (chna.getData(), chna.getSize());
        if (chna.getSize() & 1) out.writeByte (0);

        out.write ("axml", 4);
        out.writeInt ((int) xmlSize);
        out.write (xml.getAddress(), (size_t) xmlSize);
        if (xmlSize & 1) out.writeByte (0);

        out.write ("data", 4);
        out.writeInt (big ? -1 : (int) (juce::uint32) dataSize);
        oddData = (dataSize & 1) != 0;
    }

    /** Interleaves one block: channels[c][i] for i < numSamples. */
    void write (const float* const* channels, int numSamples)
    {
        buffer.resize ((size_t) numSamples * (size_t) numChannels * 3);
        auto* p = buffer.data();
        for (int i = 0; i < numSamples; ++i)
            for (int c = 0; c < numChannels; ++c)
            {
                const float v = channels[c] != nullptr ? channels[c][i] : 0.0f;
                const auto s = (int) juce::jlimit (-8388608.0f, 8388607.0f, std::round (v * 8388607.0f));
                *p++ = (char) (s & 0xff);
                *p++ = (char) ((s >> 8) & 0xff);
                *p++ = (char) ((s >> 16) & 0xff);
            }
        out.write (buffer.data(), buffer.size());
    }

    void finish()
    {
        if (oddData) out.writeByte (0);
        out.flush();
    }

private:
    juce::OutputStream& out;
    int numChannels;
    juce::int64 numFrames;
    bool oddData = false;
    std::vector<char> buffer;
};

//==============================================================================
juce::Result exportMaster (Project& project, const juce::File& destIn, Report* report)
{
    auto& edit = project.getEdit();
    Report info;
    if (! Surround::isOn (edit))
        return juce::Result::fail (tr ("O master Atmos usa a posição de cada faixa na sala: escolha um formato surround na aba Master primeiro."));

    auto tracks = Export::getStemTracks (project);
    if (tracks.isEmpty())
        return juce::Result::fail (tr ("Nenhuma faixa tem clipes para exportar."));

    edit.getTransport().stop (false, true);
    const bool wasChanged = edit.hasChangedSinceSaved();

    // The whole song plus up to 10 s of tails (reverbs, delays, releases), cut where every track
    // has fallen silent: all objects need the same length
    const auto songLength = project.getSongLength();
    if (songLength.inSeconds() <= 0.0)
        return juce::Result::fail (tr ("O projeto está vazio."));
    const te::TimeRange range { te::TimePosition(), songLength + te::TimeDuration::fromSeconds (10.0) };

    // The panners step aside: each track renders in stereo, before the room
    struct Aside
    {
        juce::Array<SurroundPanner*> panners;
        ~Aside() { for (auto p : panners) p->setBypassedForObjects (false); }
    } aside;
    for (auto t : project.getTracks())
        if (auto p = Surround::getPanner (*t))
        {
            p->setBypassedForObjects (true);
            aside.panners.add (p);
        }

    auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("imp-atmos-" + juce::Uuid().toString());
    temp.createDirectory();
    struct Cleanup { juce::File dir; ~Cleanup() { dir.deleteRecursively(); } } cleanup { temp };

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    struct Rendered
    {
        te::AudioTrack* track;
        SurroundPanner* panner;
        bool mono;
        juce::File file;
    };
    std::vector<Rendered> rendered;
    int numObjects = 0;
    juce::int64 frames = (juce::int64) std::ceil (songLength.inSeconds() * sampleRate);
    const auto songFrames = frames;

    for (auto t : tracks)
    {
        auto panner = Surround::getPanner (*t);
        auto width = panner != nullptr ? panner->widthParam.get() : nullptr;
        const bool mono = width != nullptr && ! width->hasAutomationPoints() && width->getCurrentBaseValue() < 0.001f;
        const int needed = mono ? 1 : 2;

        if (numObjects + needed > maxObjects)
        {
            info.skipped.add (t->getName());
            continue;
        }
        if (panner != nullptr && (panner->lfeParam->getCurrentBaseValue() > 0.001f || panner->lfeParam->hasAutomationPoints()))
            info.lfeLeftOut = true;

        auto file = temp.getChildFile (juce::String ((int) rendered.size()) + ".wav");
        if (auto r = Export::renderTrack (project, *t, range, sampleRate, file); r.failed())
            return r;

        // Where its tail ends
        if (std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file)); reader != nullptr)
        {
            juce::AudioBuffer<float> buffer ((int) reader->numChannels, 8192);
            for (auto pos = songFrames; pos < reader->lengthInSamples; pos += buffer.getNumSamples())
            {
                const int n = (int) std::min<juce::int64> (buffer.getNumSamples(), reader->lengthInSamples - pos);
                reader->read (&buffer, 0, n, pos, true, true);
                for (int c = 0; c < buffer.getNumChannels(); ++c)
                    for (int i = n; --i >= 0;)
                        if (std::abs (buffer.getSample (c, i)) > 1.0e-4f)   // -80 dB
                        {
                            frames = std::max (frames, pos + i + 1);
                            break;
                        }
            }
        }

        rendered.push_back ({ t, panner, mono, file });
        numObjects += needed;
        ++info.numTracks;
    }

    // A little room after the last sound, within what was rendered
    const auto renderedFrames = (juce::int64) std::floor (range.getLength().inSeconds() * sampleRate);
    if (frames > songFrames)
        frames = std::min (renderedFrames, frames + (juce::int64) (0.05 * sampleRate));
    const double length = (double) frames / sampleRate;

    struct Source { int file; int channel; };   // channel -1: left and right together (one object)
    std::vector<Object> objects;
    std::vector<Source> sources;
    std::vector<int> contentOf;
    juce::StringArray contents;

    for (size_t r = 0; r < rendered.size(); ++r)
    {
        auto& [t, panner, mono, file] = rendered[r];
        auto param = [&] (te::AutomatableParameter::Ptr SurroundPanner::* member)
        {
            return panner != nullptr ? (panner->*member).get() : nullptr;
        };
        auto px = param (&SurroundPanner::xParam), py = param (&SurroundPanner::yParam), pz = param (&SurroundPanner::zParam),
             pw = param (&SurroundPanner::widthParam), ps = param (&SurroundPanner::sizeParam);
        auto valueAt = [] (te::AutomatableParameter* p, double seconds, float fallback)
        {
            return p != nullptr ? te::getValueAt (*p, te::TimePosition::fromSeconds (seconds)) : fallback;
        };
        auto automated = [] (te::AutomatableParameter* p) { return p != nullptr && p->hasAutomationPoints(); };
        const bool moves = automated (px) || automated (py) || automated (pz) || automated (pw) || automated (ps);
        const int content = contents.size();
        contents.add (t->getName());

        // Where it is, every 10 ms while anything moves (Dolby asks for under 20 ms), merged where it stays
        const double step = moves ? 0.01 : length;
        for (int side = 0; side < (mono ? 1 : 2); ++side)
        {
            Object o;
            o.name = mono ? t->getName() : t->getName() + (side == 0 ? " E" : " D");
            for (double at = 0.0; at < length - 1.0e-9; at += step)
            {
                const float x = valueAt (px, at, 0.0f), w = mono ? 0.0f : valueAt (pw, at, 1.0f);
                Block b;
                b.start = at;
                b.duration = std::min (step, length - at);
                b.x = juce::jlimit (-1.0f, 1.0f, side == 0 ? x - w : x + w);
                b.y = juce::jlimit (-1.0f, 1.0f, valueAt (py, at, 1.0f));
                b.z = juce::jlimit (0.0f, 1.0f, valueAt (pz, at, 0.0f));
                b.size = juce::jlimit (0.0f, 1.0f, valueAt (ps, at, 0.0f));
                if (! o.blocks.empty())
                {
                    auto& last = o.blocks.back();
                    if (std::abs (last.x - b.x) < 1.0e-4f && std::abs (last.y - b.y) < 1.0e-4f
                        && std::abs (last.z - b.z) < 1.0e-4f && std::abs (last.size - b.size) < 1.0e-4f)
                    {
                        last.duration = at + b.duration - last.start;
                        continue;
                    }
                }
                o.blocks.push_back (b);
            }
            objects.push_back (std::move (o));
            sources.push_back ({ (int) r, mono ? -1 : side });
            contentOf.push_back (content);
        }
    }

    if (objects.empty())
        return juce::Result::fail (tr ("Nenhuma faixa para exportar."));

    // The file: header and metadata, then the objects' audio, a block at a time
    auto dest = destIn.withFileExtension (".wav");
    dest.deleteFile();
    std::unique_ptr<juce::FileOutputStream> out (dest.createOutputStream());
    if (out == nullptr || ! out->openedOk())
        return juce::Result::fail (tr ("Não foi possível escrever ") + dest.getFullPathName());

    const int numChannels = (int) objects.size();
    Writer writer (*out, numChannels, frames, buildChna (numChannels),
                   buildAdmXml (project.getName(), objects, contents, contentOf, (double) frames / sampleRate, 24));

    juce::OwnedArray<juce::AudioFormatReader> readers;
    for (auto& r : rendered)
        readers.add (formats.createReaderFor (r.file));

    constexpr int blockSize = 8192;
    juce::OwnedArray<juce::AudioBuffer<float>> blocks;
    for (size_t i = 0; i < rendered.size(); ++i)
        blocks.add (new juce::AudioBuffer<float> (2, blockSize));
    juce::AudioBuffer<float> monoSums (numChannels, blockSize);
    std::vector<const float*> channels ((size_t) numChannels);

    for (juce::int64 pos = 0; pos < frames; pos += blockSize)
    {
        const int n = (int) std::min<juce::int64> (blockSize, frames - pos);
        for (int i = 0; i < blocks.size(); ++i)
        {
            blocks[i]->clear();
            if (auto r = readers[i])
                r->read (blocks[i], 0, n, pos, true, true);
        }
        for (int o = 0; o < numChannels; ++o)
        {
            const auto& s = sources[(size_t) o];
            auto& b = *blocks[s.file];
            if (s.channel >= 0)
            {
                channels[(size_t) o] = b.getReadPointer (s.channel);
            }
            else
            {
                // Narrowed to a point: one object, with the power of a centred stereo sound
                auto* m = monoSums.getWritePointer (o);
                for (int i = 0; i < n; ++i)
                    m[i] = 0.70710678f * (b.getSample (0, i) + b.getSample (1, i));
                channels[(size_t) o] = m;
            }
        }
        writer.write (channels.data(), n);
    }
    writer.finish();
    out.reset();

    if (! wasChanged)
        edit.resetChangedStatus();

    info.numObjects = numChannels;
    if (report != nullptr)
        *report = info;
    return juce::Result::ok();
}

//==============================================================================
juce::Result read (const juce::File& f, Contents& c)
{
    juce::FileInputStream in (f);
    if (! in.openedOk())
        return juce::Result::fail ("sem arquivo");
    char id[5] {};
    in.read (id, 4);
    c.isBw64 = juce::String (id) == "BW64";
    if (juce::String (id) != "RIFF" && ! c.isBw64)
        return juce::Result::fail ("nem RIFF nem BW64");
    in.readInt();
    in.read (id, 4);
    if (juce::String (id) != "WAVE")
        return juce::Result::fail ("sem WAVE");

    juce::int64 bigData = -1;
    while (! in.isExhausted())
    {
        in.read (id, 4);
        auto size = (juce::int64) (juce::uint32) in.readInt();
        const auto start = in.getPosition();
        const juce::String name (id);
        if (name == "ds64")
        {
            in.readInt64();
            bigData = in.readInt64();
        }
        else if (name == "fmt ")
        {
            in.readShort();
            c.numChannels = in.readShort();
            c.sampleRate = in.readInt();
            in.readInt();
            in.readShort();
            c.bitsPerSample = in.readShort();
        }
        else if (name == "chna")
        {
            in.readShort();
            const int uids = in.readShort();
            for (int i = 0; i < uids; ++i)
            {
                Contents::Entry e;
                e.track = in.readShort();
                char uid[13] {}, track[15] {}, pack[12] {};
                in.read (uid, 12);
                in.read (track, 14);
                in.read (pack, 11);
                in.readByte();
                e.uid = uid; e.trackFormat = track; e.packFormat = pack;
                c.chna.push_back (e);
            }
        }
        else if (name == "axml")
        {
            juce::MemoryBlock mb;
            in.readIntoMemoryBlock (mb, (size_t) size);
            c.axml = juce::String::fromUTF8 (static_cast<const char*> (mb.getData()), (int) mb.getSize());
        }
        else if (name == "data")
        {
            if (c.isBw64 && bigData >= 0) size = bigData;
            if (c.numChannels > 0 && c.bitsPerSample > 0)
                c.numFrames = size / (c.numChannels * c.bitsPerSample / 8);
        }
        in.setPosition (start + size + (size & 1));
    }
    return juce::Result::ok();
}
}
