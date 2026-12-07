#pragma once
#include "model/Notation.h"

namespace imp::Notation
{
    /** Bravura (SMuFL music font by Steinberg, SIL Open Font License), built into the app. */
    juce::Typeface::Ptr getMusicTypeface();

    struct LayoutOptions
    {
        float width = 1000.0f;          ///< px
        float space = 8.0f;             ///< px between two staff lines
        float margin = 30.0f;           ///< px left and right
        float top = 20.0f;              ///< px above the title
        bool showTitle = true;
        bool justifyLast = false;       ///< stretch the last line too
    };

    struct ScoreColours
    {
        juce::Colour paper { 0xfffdfcf8 }, ink { 0xff1d1d1f }, selected { 0xff2f7de1 }, faint { 0xff8a8a8e };
    };

    /** The score engraved into lines (systems) of the given width: a list of glyphs,
        lines and curves to draw, plus where each note head is, for clicking. */
    class ScoreLayout
    {
    public:
        ScoreLayout (const Score&, const LayoutOptions&);

        float getHeight() const noexcept                 { return height; }
        const Score& getScore() const noexcept           { return score; }
        const LayoutOptions& getOptions() const noexcept { return options; }

        using Colours = ScoreColours;
        /** Draws what intersects `visible` (everything if empty). */
        void paint (juce::Graphics&, juce::Rectangle<float> visible = {}, const std::function<bool (int)>& isSelected = {},
                    const Colours& = ScoreColours()) const;
        /** Only lines [first, last], shifted up so that `first` starts at yOffset (pages). */
        void paintSystems (juce::Graphics&, int first, int last, float yOffset, const Colours& = ScoreColours()) const;

        struct System
        {
            float top = 0.0f, bottom = 0.0f;     ///< px, including room above and below the staves
            float staffTop[2] {};                ///< px of the top line of each staff
            float left = 0.0f, right = 0.0f;     ///< px of the staff lines
            int firstMeasure = 0, lastMeasure = 0;
        };
        const std::vector<System>& getSystems() const noexcept   { return systems; }
        float getTitleBottom() const noexcept   { return titleBottom; }

        struct NoteHit { int source = -1; int pitch = 60; double start = 0.0; int staff = 0; juce::Rectangle<float> bounds; };
        std::optional<NoteHit> noteAt (juce::Point<float>) const;
        const std::vector<NoteHit>& getNoteHeads() const noexcept   { return heads; }

        /** Where a click would put a note: beat (on the grid) and pitch (in the key). */
        struct Place { double beat = 0.0; int pitch = 60; int staff = 0; int diatonic = 0; int system = 0; float y = 0.0f; };
        std::optional<Place> placeAt (juce::Point<float>) const;

        /** The x of a beat and the line it is on (for the playhead), if inside the score. */
        struct BeatPoint { int system; float x; };
        std::optional<BeatPoint> pointForBeat (double beat) const;

        /** Splits the lines into pages of this height (the first page also holds the title). */
        std::vector<juce::Range<int>> paginate (float pageHeight, float bottomMargin) const;

    private:
        Score score;
        LayoutOptions options;
        float sp = 8.0f, height = 0.0f, titleBottom = 0.0f;

        struct Item
        {
            enum class Kind { glyph, line, path, text } kind = Kind::glyph;
            juce_wchar glyph = 0;
            juce::Point<float> at;        ///< glyph origin (px)
            float scale = 1.0f;           ///< glyph size (1 = normal)
            juce::Line<float> line;
            float thickness = 1.0f;
            juce::Path path;              ///< filled (px)
            juce::String text;
            juce::Rectangle<float> box;   ///< text box, and bounds for culling
            float fontSize = 12.0f;
            bool bold = false, faint = false;
            juce::Justification just { juce::Justification::centredLeft };
            int source = -1;              ///< note it belongs to (selection colour)
        };
        std::vector<std::vector<Item>> items;   ///< per system; the title is in titleItems
        std::vector<Item> titleItems;
        std::vector<System> systems;
        std::vector<NoteHit> heads;

        struct Slot { double beat; float x; };
        struct MeasureGeometry { int system = 0; float x = 0.0f, width = 0.0f; std::vector<Slot> slots; };
        std::vector<MeasureGeometry> measures;

        void layout();
        void drawItem (juce::Graphics&, const Item&, const std::function<bool (int)>&, const Colours&, float dy) const;
        float lineY (int system, int staff, int line) const;
        int bottomDiatonic (int staff) const;
    };

    /** Draws one SMuFL glyph (Bravura code point) with its origin at `at`, for a staff space of `space` px. */
    void drawGlyph (juce::Graphics&, juce_wchar, juce::Point<float> at, float space);
    /** The glyph's outline box relative to its origin, for that staff space. */
    juce::Rectangle<float> glyphBounds (juce_wchar, float space);

    //==============================================================================
    /** Pages for print: A4 at 150 dpi, the score's lines flowing from page to page. */
    std::vector<juce::Image> renderPages (const Score&, int pageWidth = 1240, int pageHeight = 1754);
    /** Writes the pages as a PDF (one image per page). */
    bool writePdf (const std::vector<juce::Image>& pages, const juce::File&, float pageWidthPoints = 595.0f, float pageHeightPoints = 842.0f);
}
