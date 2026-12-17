#pragma once
#include <JuceHeader.h>

namespace imp
{
    /** The sound library: the Imp's own sounds (made by the Imp the first time, so it ships
        without third-party content) plus the user's folders, indexed with tags so they can
        be found by name, kind, tempo and key. */
    namespace SampleLibrary
    {
        //==============================================================================
        enum class Kind { oneShot, loop, midi };

        /** A category: its id (stored), its name (Portuguese, shown translated) and the
            words in file names that mean it, in both languages. */
        struct Category
        {
            juce::String id;
            juce::String label;
            juce::StringArray words;
        };
        const std::vector<Category>& getCategories();
        const Category* findCategory (const juce::String& id);
        juce::String getCategoryName (const juce::String& id);   // in the current language

        struct Entry
        {
            juce::File file;
            juce::String label;        // Imp's sounds: Portuguese, shown translated; the user's: the file name
            juce::String suffix;       // shown as is after the label ("01", "90 BPM")
            juce::String category;     // a Category id, or empty
            Kind kind = Kind::oneShot;
            double bpm = 0.0;          // 0: unknown
            int key = -1;              // pitch class 0 (C) .. 11, -1: unknown
            bool minor = false;
            double seconds = 0.0;
            bool builtIn = false;
            juce::int64 size = 0, modified = 0;   // to know when to read the file again

            juce::String getName() const;          // label (translated) + suffix
            juce::String describe() const;         // "Bumbo · one-shot · 0,4 s", "Loop · 90 BPM · Lá menor"
        };

        /** What a file name says about the sound: category, tempo, key, loop or not. */
        struct Guess
        {
            juce::String category;
            double bpm = 0.0;
            int key = -1;
            bool minor = false;
            bool loopWord = false;
        };
        Guess guessFromPath (const juce::String& path);

        /** Reads a file's tags (name and header); false if it isn't audio or MIDI the Imp can read. */
        bool describe (const juce::File&, juce::AudioFormatManager&, Entry&);

        /** "dó", "Lá menor"... for the key, in the current language. */
        juce::String describeKey (int key, bool minor);

        /** Lower case and without accents, for searching ("Música" -> "musica"). */
        juce::String normalise (const juce::String&);

        //==============================================================================
        /** The Imp's sounds: one-shots, 808s, basses, synths, FX and audio loops. */
        juce::File getBuiltInFolder();
        bool isBuiltInReady (const juce::File& folder);
        /** Makes them (a few seconds; progress 0..1 returns false to stop). Writes biblioteca.xml
            with each sound's tags last, so a folder without it is made again. */
        bool createBuiltIn (const juce::File& folder, std::function<bool (float)> progress = {});
        juce::Array<Entry> readBuiltIn (const juce::File& folder);
        constexpr int builtInVersion = 1;

        //==============================================================================
        struct Query
        {
            juce::String text;
            juce::String category;     // empty: all
            int kind = -1;             // -1: all, else (int) Kind
            bool favouritesOnly = false;
        };

        /** The library: the Imp's sounds, the user's folders and the favourites. Reading the
            folders runs on a background thread; listeners hear when the list changes. */
        class Library : private juce::Thread,
                        private juce::AsyncUpdater
        {
        public:
            /** settings: folders, favourites and the index of the user's files. */
            Library (const juce::File& settingsFile, const juce::File& builtInFolder);
            ~Library() override;

            /** Reads everything again in the background (makes the Imp's sounds first if needed). */
            void refresh();
            bool isBusy() const;
            juce::String getStatus() const;        // "Preparando os sons do Imp (40%)", "312 sons"
            void waitUntilReady (int timeoutMs);   // tests

            juce::Array<Entry> getEntries() const;
            juce::Array<Entry> search (const Query&) const;

            juce::Array<juce::File> getFolders() const;
            void addFolder (const juce::File&);
            void removeFolder (const juce::File&);

            bool isFavourite (const juce::File&) const;
            void setFavourite (const juce::File&, bool);

            std::function<void()> onChange;   // message thread

        private:
            juce::File settingsFile, builtInFolder;
            mutable juce::CriticalSection lock;
            juce::Array<Entry> entries;
            juce::Array<juce::File> folders;
            juce::StringArray favourites;
            juce::String status;
            std::atomic<bool> busy { false }, again { false };

            void run() override;
            void handleAsyncUpdate() override;
            void load();
            void save() const;
            void setStatus (const juce::String&);
        };

        /** Score of an entry for a search (0: doesn't match). */
        int match (const Entry&, const Query&, bool favourite);

        /** A loop's audio stretched to another tempo, same pitch (the preview "in tempo"). */
        juce::AudioBuffer<float> stretch (const juce::AudioBuffer<float>&, double ratio, double sampleRate);
    }
}
