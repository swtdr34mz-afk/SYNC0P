#pragma once
// SYNC0P's own touches on top of the shared SWTD AUDIO look: blue as the product colour
// (on-states of toggles, the MEASURE buttons), smaller combo boxes, wrapped text.

#include "SwtdTheme.h"

namespace swtd::sync0p
{
    namespace tone
    {
        inline const juce::Colour blueWell { 0xff0f1a27 };
        inline const juce::Colour blueEdge { 0xff2c4b70 };
        inline const juce::Colour blueSoft { 0xffb5d5ff };
    }

    class Look : public swtd::LookAndFeel
    {
    public:
        Look() : swtd::LookAndFeel (colours::blue)
        {
            setColour (juce::PopupMenu::highlightedBackgroundColourId, tone::blueWell);
            setColour (juce::PopupMenu::highlightedTextColourId, tone::blueSoft);
        }

        juce::Font getComboBoxFont (juce::ComboBox&) override { return fonts::ui (13.0f); }
        juce::Font getPopupMenuFont() override               { return fonts::ui (14.0f); }

        void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool over, bool down) override
        {
            if (! b.getProperties().getWithDefault ("blue", false))
            {
                swtd::LookAndFeel::drawButtonBackground (g, b, base, over, down);
                return;
            }
            // Blue: filled when toggled on (or always, for action buttons marked "solid").
            const bool solid = b.getProperties().getWithDefault ("solid", false);
            const bool on = b.getToggleState() || solid;
            auto r = b.getLocalBounds().toFloat().reduced (0.5f);
            auto fill = on ? tone::blueWell : colours::key;
            if (! b.isEnabled()) fill = fill.withMultipliedAlpha (0.5f);
            if (down) fill = fill.darker (0.25f);
            else if (over) fill = fill.brighter (0.1f);
            g.setColour (fill);
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (on ? tone::blueEdge : colours::borderHi);
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
            g.setColour (juce::Colours::white.withAlpha (0.05f));
            g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 4, r.getRight() - 4);
        }

        void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool over, bool down) override
        {
            if (! b.getProperties().getWithDefault ("blue", false))
            {
                swtd::LookAndFeel::drawButtonText (g, b, over, down);
                return;
            }
            const bool on = b.getToggleState() || (bool) b.getProperties().getWithDefault ("solid", false);
            g.setFont (getTextButtonFont (b, b.getHeight()));
            g.setColour ((on ? tone::blueSoft : colours::textMuted).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
            g.drawText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), juce::Justification::centred, false);
        }
    };

    inline void styleBlue (juce::TextButton& b, bool solid)
    {
        b.getProperties().set ("caps", true);
        b.getProperties().set ("blue", true);
        b.getProperties().set ("solid", solid);
    }

    // A square LED switch.
    class LedToggle : public juce::Button
    {
    public:
        LedToggle() : juce::Button ("include") { setClickingTogglesState (true); }

        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (colours::inset);
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (over ? colours::textOff : colours::borderHi);
            g.drawRoundedRectangle (r, 3.0f, 1.0f);
            drawLed (g, r.getCentre(), r.getWidth() * 0.4f, colours::blue, getToggleState());
        }
    };

    // Word-wrapped text; returns the height it used.
    inline int drawWrapped (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> r, juce::Font f, juce::Colour c,
                            float lineSpacing = 2.0f)
    {
        juce::AttributedString s;
        s.setText (text);
        s.setFont (f);
        s.setColour (c);
        s.setWordWrap (juce::AttributedString::byWord);
        s.setLineSpacing (lineSpacing);
        juce::TextLayout layout;
        layout.createLayout (s, (float) r.getWidth());
        layout.draw (g, r.toFloat().withHeight (juce::jmax ((float) r.getHeight(), layout.getHeight())));
        return (int) std::ceil (layout.getHeight());
    }
}
