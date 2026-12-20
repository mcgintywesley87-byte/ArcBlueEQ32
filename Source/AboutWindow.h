#pragma once
// "About Arc Blue EQ32" - rolling credits window (Standalone Options menu). Paint-only, no audio involvement.
// Static layers (walnut trim, glass, logo, version text, fades) are cached; a ~60 fps timer repaints only the roll area.
#include "PluginEditor.h"
#include "Walnut.h"
#include <BinaryData.h>

namespace arcblue::about
{
    struct Credit { const char* name; const char* title; };
    inline constexpr Credit credits[] {
        { "Wes McGinty", "Creator and Founder, Tejas Blue Labs" },
        { "Atom Stites", "Co-Founder and Advisory" },
        { "Gem",         "Oversight Manager" },
        { "Kate",        "Project Lead" },
        { "Lovable",     "Project Lead" },
    };

    class AboutComponent final : public juce::Component, private juce::Timer
    {
    public:
        static constexpr int kWidth = 520, kHeight = 600;
        static constexpr float kPixelsPerSecond = 26.0f;
        static constexpr int kEntryHeight = 92;

        explicit AboutComponent (juce::String versionText) : version (std::move (versionText))
        {
            setOpaque (true);
            setWantsKeyboardFocus (true);
            logo = juce::ImageFileFormat::loadFrom (BinaryData::logo_png, (size_t) BinaryData::logo_pngSize);
            closeButton.onClick = [this] { closeWindow(); };
            addAndMakeVisible (closeButton);
            setSize (kWidth, kHeight);
            lastTick = juce::Time::getMillisecondCounterHiRes();
            startTimerHz (60);
        }

        /** Total scroll distance of one loop: credits roll in from the bottom and fully out of the top. */
        float cycleLength() const { return (float) (contentHeight() + rollArea.getHeight()); }
        int contentHeight() const { return (int) std::size (credits) * kEntryHeight; }
        void setScrollOffset (float px) { offset = std::fmod (juce::jmax (0.0f, px), juce::jmax (1.0f, cycleLength())); repaint (rollArea); }
        float getScrollOffset() const { return offset; }
        juce::Rectangle<int> getRollArea() const { return rollArea; }
        void setAnimating (bool on) { if (on) { lastTick = juce::Time::getMillisecondCounterHiRes(); startTimerHz (60); } else stopTimer(); }

        void resized() override
        {
            const auto b = getLocalBounds();
            logoArea = juce::Rectangle<int> (0, 22, 440, 112).withCentre ({ b.getCentreX(), 22 + 56 });
            rollArea = juce::Rectangle<int> (44, 200, b.getWidth() - 88, b.getHeight() - 200 - 76);
            closeButton.setBounds (juce::Rectangle<int> (120, 34).withCentre ({ b.getCentreX(), b.getBottom() - 42 }));
            staticLayer = {};
            creditsLayer = {};
        }

        void paint (juce::Graphics& g) override
        {
            const float scale = walnut::pixelScale (g);
            if (! staticLayer.isValid() || staticScale != scale)
                renderStatic (scale);
            g.drawImage (staticLayer, getLocalBounds().toFloat());

            if (! g.getClipBounds().intersects (rollArea))
                return;

            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (rollArea.reduced (2));
            if (! creditsLayer.isValid() || creditsScale != scale)
                renderCredits (scale);
            const float y = (float) rollArea.getBottom() - offset;
            g.drawImageTransformed (creditsLayer, juce::AffineTransform::scale (1.0f / scale)
                                                      .translated ((float) rollArea.getX(), y));
            // Soft fades at the top and bottom of the roll (like film credits).
            const auto r = rollArea.toFloat();
            g.setGradientFill (juce::ColourGradient (colours::glass, 0.0f, r.getY(), colours::glass.withAlpha (0.0f), 0.0f, r.getY() + 36.0f, false));
            g.fillRect (r.withHeight (36.0f));
            g.setGradientFill (juce::ColourGradient (colours::glass.withAlpha (0.0f), 0.0f, r.getBottom() - 36.0f, colours::glass, 0.0f, r.getBottom(), false));
            g.fillRect (r.withTop (r.getBottom() - 36.0f));
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k == juce::KeyPress::escapeKey) { closeWindow(); return true; }
            return false;
        }

    private:
        void timerCallback() override
        {
            const double now = juce::Time::getMillisecondCounterHiRes();
            const float dt = (float) juce::jlimit (0.0, 0.25, (now - lastTick) / 1000.0);
            lastTick = now;
            offset = std::fmod (offset + kPixelsPerSecond * dt, juce::jmax (1.0f, cycleLength()));
            repaint (rollArea);
        }

        void closeWindow()
        {
            stopTimer();
            if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
            {
                if (dw->isCurrentlyModal()) dw->exitModalState (0);
                else dw->setVisible (false);
            }
        }

        void renderStatic (float scale)
        {
            staticScale = scale;
            staticLayer = juce::Image (juce::Image::ARGB, juce::roundToInt ((float) getWidth() * scale), juce::roundToInt ((float) getHeight() * scale), true);
            juce::Graphics g (staticLayer);
            g.addTransform (juce::AffineTransform::scale (scale));
            const auto b = getLocalBounds().toFloat();

            g.setGradientFill (juce::ColourGradient (colours::chassis.brighter (0.08f), 0.0f, 0.0f, colours::chassis.darker (0.3f), 0.0f, b.getHeight(), false));
            g.fillAll();
            walnut::Cache frame;
            walnut::paintWindowFrame (g, frame, getLocalBounds(), 14.0f, 8.0f, 12.0f);

            if (logo.isValid())
            {
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.drawImage (logo, logoArea.toFloat(), juce::RectanglePlacement::centred);
            }
            g.setColour (colours::arc.withAlpha (0.6f));
            g.fillRect (40.0f, 146.0f, b.getWidth() - 80.0f, 1.0f);
            g.setColour (colours::chrome);
            g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
            g.drawText ("Version " + version, 0, 154, getWidth(), 20, juce::Justification::centred);
            g.setColour (colours::textSecondary);
            g.setFont (juce::FontOptions (13.0f));
            g.drawText (juce::String (juce::CharPointer_UTF8 ("\xc2\xa9 2026 Tejas Blue Labs")), 0, 174, getWidth(), 18, juce::Justification::centred);

            // Smoked-glass roll window with a neon hairline.
            g.setColour (colours::glass);
            g.fillRoundedRectangle (rollArea.toFloat(), 8.0f);
            g.setColour (colours::arc.withAlpha (0.35f));
            g.drawRoundedRectangle (rollArea.toFloat().reduced (0.5f), 8.0f, 1.0f);
        }

        void renderCredits (float scale)
        {
            creditsScale = scale;
            const int w = rollArea.getWidth(), h = contentHeight();
            creditsLayer = juce::Image (juce::Image::ARGB, juce::roundToInt ((float) w * scale), juce::roundToInt ((float) h * scale), true);
            juce::Graphics g (creditsLayer);
            g.addTransform (juce::AffineTransform::scale (scale));
            int y = 0;
            for (const auto& c : credits)
            {
                // Name: big chrome lettering (light top, cooler bottom) with a faint neon glow.
                const auto nameBox = juce::Rectangle<float> (0.0f, (float) y + 8.0f, (float) w, 38.0f);
                const juce::Font nameFont (juce::FontOptions (32.0f, juce::Font::bold));
                juce::GlyphArrangement ga;
                ga.addFittedText (nameFont, c.name, nameBox.getX(), nameBox.getY(), nameBox.getWidth(), nameBox.getHeight(), juce::Justification::centred, 1);
                juce::Path p; ga.createPath (p);
                g.setColour (colours::arc.withAlpha (0.18f));
                g.strokePath (p, juce::PathStrokeType (3.0f));
                g.setGradientFill (juce::ColourGradient (juce::Colours::white, 0.0f, nameBox.getY(), juce::Colour (0xff9fb3c8), 0.0f, nameBox.getBottom(), false));
                g.fillPath (p);

                g.setColour (colours::arc);
                g.setFont (juce::FontOptions (16.0f));
                g.drawText (c.title, 0, y + 50, w, 22, juce::Justification::centred);
                y += kEntryHeight;
            }
        }

        juce::String version;
        juce::Image logo, staticLayer, creditsLayer;
        float staticScale = 0.0f, creditsScale = 0.0f;
        juce::Rectangle<int> logoArea, rollArea;
        juce::TextButton closeButton { "Close" };
        float offset = 0.0f;
        double lastTick = 0.0;
    };

    /** Opens the About window (themed title bar, Esc closes). */
    inline void show (const juce::String& versionText, juce::Component* centreAround = nullptr)
    {
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (new AboutComponent (versionText));
        o.dialogTitle = "About Arc Blue EQ32";
        o.dialogBackgroundColour = colours::chassis;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = false;
        o.resizable = false;
        o.componentToCentreAround = centreAround;
        if (auto* w = o.launchAsync())
            if (auto* c = w->getContentComponent())
                c->grabKeyboardFocus();
    }
}
