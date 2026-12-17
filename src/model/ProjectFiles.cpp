#include "model/ProjectFiles.h"
#include "model/Language.h"

namespace imp::ProjectFiles
{
namespace
{
    const juce::Identifier soundID ("sound");

    juce::File appDataImp()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Imp");
    }

    /** Made by Imp itself and remade on any computer: kits, instruments, loops. The audio of
        unsaved projects also lives under Imp's folder, but that one is the user's. */
    bool isGenerated (const juce::File& f)
    {
        const auto imp = appDataImp();
        return f.isAChildOf (imp) && ! f.isAChildOf (imp.getChildFile ("Audio"));
    }

    const juce::Identifier irFileID ("irFile");

    /** The property holding a file for Imp's plugins that play one: the sampler's and the
        granular synth's sound, the convolution reverb's IR. */
    juce::Identifier soundPropertyOf (const juce::ValueTree& v)
    {
        if (! v.hasType (te::IDs::PLUGIN)) return {};
        const auto type = v[te::IDs::type].toString();
        if (type == "impSampler" || type == "impGranular") return soundID;
        if (type == "impConvolution") return irFileID;
        return {};
    }

    /** Calls fn for every file reference in the edit: clip and take sources, and the sounds of
        Imp's sampler and granular synth, the IR of the convolution reverb. */
    void forEachReference (te::Edit& edit, const std::function<void (juce::ValueTree, const juce::Identifier&, const juce::File&)>& fn)
    {
        std::function<void (juce::ValueTree)> walk = [&] (juce::ValueTree v)
        {
            if (auto src = v[te::IDs::source].toString(); src.isNotEmpty() && ! te::ProjectItemID (src).isValid())
            {
                auto f = juce::File::isAbsolutePath (src) ? juce::File (src) : te::SourceFileReference::findFileFromString (edit, src);
                if (f != juce::File() && (f.existsAsFile() || f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3")))
                    fn (v, te::IDs::source, f);
            }
            if (const auto id = soundPropertyOf (v); id.isValid())
                if (auto s = v[id].toString(); s.isNotEmpty() && juce::File::isAbsolutePath (s))
                    fn (v, id, juce::File (s));
            for (auto child : v)
                walk (child);
        };
        walk (edit.state);
    }
}

std::vector<Reference> findReferences (Project& project)
{
    std::vector<Reference> refs;
    auto folder = project.hasFile() ? project.getFile().getParentDirectory() : juce::File();
    forEachReference (project.getEdit(), [&] (juce::ValueTree, const juce::Identifier&, const juce::File& f)
    {
        for (auto& r : refs)
            if (r.file == f) return;
        Reference r;
        r.file = f;
        r.exists = f.existsAsFile();
        r.inProject = folder != juce::File() && f.isAChildOf (folder);
        r.generated = isGenerated (f);
        refs.push_back (r);
    });
    return refs;
}

juce::Result collectAndSave (Project& project, Report& report)
{
    if (! project.hasFile())
        return juce::Result::fail ("Salve o projeto uma vez antes de juntar os sons."_t);

    auto& edit = project.getEdit();
    auto folder = project.getFile().getParentDirectory();
    auto audio = project.getAudioFolder();
    std::map<juce::String, juce::File> copies;   // original path -> copy

    forEachReference (edit, [&] (juce::ValueTree v, const juce::Identifier& id, const juce::File& f)
    {
        if (f.isAChildOf (folder) || isGenerated (f))
            return;
        if (! f.existsAsFile())
        {
            report.missing.addIfNotAlreadyThere (f.getFileName());
            return;
        }

        auto it = copies.find (f.getFullPathName());
        if (it == copies.end())
        {
            if (! audio.createDirectory())
                return;
            auto dest = audio.getChildFile (f.getFileName());
            const bool sameFile = dest.existsAsFile() && dest.getSize() == f.getSize();
            if (! sameFile)
            {
                if (dest.existsAsFile())
                    dest = audio.getNonexistentChildFile (f.getFileNameWithoutExtension(), f.getFileExtension(), false);
                if (! f.copyFileTo (dest))
                {
                    report.missing.addIfNotAlreadyThere (f.getFileName());
                    return;
                }
                ++report.copied;
            }
            it = copies.emplace (f.getFullPathName(), dest).first;
        }

        v.setProperty (id, id == te::IDs::source ? te::SourceFileReference::findPathFromFile (edit, it->second, true)
                                                 : it->second.getFullPathName(), nullptr);
    });

    return project.save();
}

juce::Result unpackZip (const juce::File& zip, juce::File& projectFile)
{
    juce::ZipFile z (zip);
    int project = -1;
    for (int i = 0; i < z.getNumEntries(); ++i)
        if (auto e = z.getEntry (i); e != nullptr && e->filename.endsWithIgnoreCase (Project::fileExtension)
                                     && ! e->filename.startsWith ("__MACOSX/"))
        {
            project = i;
            break;
        }
    if (project < 0)
        return juce::Result::fail ("Este .zip não tem um projeto do Imp (.impdaw)."_t);

    auto folder = zip.getSiblingFile (zip.getFileNameWithoutExtension()).getNonexistentSibling (false);
    if (! folder.createDirectory())
        return juce::Result::fail ("Não deu para criar a pasta %s"_t.replace ("%s", folder.getFullPathName()));
    for (int i = 0; i < z.getNumEntries(); ++i)
    {
        auto e = z.getEntry (i);
        if (e == nullptr || e->filename.startsWith ("__MACOSX/"))
            continue;
        auto r = z.uncompressEntry (i, folder, false);
        if (r.failed())
            return r;
    }
    projectFile = folder.getChildFile (z.getEntry (project)->filename);
    return projectFile.existsAsFile() ? juce::Result::ok() : juce::Result::fail ("O projeto do .zip não saiu inteiro."_t);
}

juce::File findMoved (te::Edit& edit, const juce::File& original)
{
    if (! edit.editFileRetriever)
        return {};
    auto editFile = edit.editFileRetriever();
    if (editFile == juce::File())
        return {};
    auto f = editFile.getSiblingFile (editFile.getFileNameWithoutExtension() + juce::String::fromUTF8 (" - áudio"))
                     .getChildFile (original.getFileName());
    return f.existsAsFile() ? f : juce::File();
}
}
