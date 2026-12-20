#include "PluginEditor.h"
#include "Walnut.h"
#include <BinaryData.h>

namespace arcblue
{
namespace
{
    // Header logo placement (logical px). The artwork is 1972 x 503 (wide one-line), drawn at 423 x 108.
    constexpr int kLogoX = 12, kLogoY = 2, kLogoW = 423, kLogoH = 108;

    /** Exact-area (box) resample of a premultiplied ARGB image. Sharp and alias-free for any downscale. */
    juce::Image areaResample (const juce::Image& src, int ow, int oh)
    {
        const int iw = src.getWidth(), ih = src.getHeight();
        juce::Image::BitmapData sb (src, juce::Image::BitmapData::readOnly);
        std::vector<float> tmp ((size_t) ow * (size_t) ih * 4u, 0.0f);

        const double sx = (double) iw / (double) ow, sy = (double) ih / (double) oh;
        for (int y = 0; y < ih; ++y)
            for (int x = 0; x < ow; ++x)
            {
                const double a0 = x * sx, a1 = (x + 1) * sx;
                float acc[4] = { 0, 0, 0, 0 };
                for (int i = (int) a0; i < std::min (iw, (int) std::ceil (a1)); ++i)
                {
                    const float w = (float) (std::min (a1, (double) i + 1.0) - std::max (a0, (double) i));
                    const auto* p = reinterpret_cast<const juce::PixelARGB*> (sb.getPixelPointer (i, y));
                    acc[0] += w * p->getAlpha(); acc[1] += w * p->getRed();
                    acc[2] += w * p->getGreen(); acc[3] += w * p->getBlue();
                }
                for (int c = 0; c < 4; ++c)
                    tmp[((size_t) y * (size_t) ow + (size_t) x) * 4u + (size_t) c] = acc[c] / (float) sx;
            }

        juce::Image out (juce::Image::ARGB, ow, oh, true);
        juce::Image::BitmapData ob (out, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < oh; ++y)
            for (int x = 0; x < ow; ++x)
            {
                const double a0 = y * sy, a1 = (y + 1) * sy;
                float acc[4] = { 0, 0, 0, 0 };
                for (int j = (int) a0; j < std::min (ih, (int) std::ceil (a1)); ++j)
                {
                    const float w = (float) (std::min (a1, (double) j + 1.0) - std::max (a0, (double) j));
                    for (int c = 0; c < 4; ++c)
                        acc[c] += w * tmp[((size_t) j * (size_t) ow + (size_t) x) * 4u + (size_t) c];
                }
                const auto q = [sy] (float v) { return (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (v / (float) sy)); };
                const auto a = q (acc[0]);
                reinterpret_cast<juce::PixelARGB*> (ob.getPixelPointer (x, y))->setARGB (a, std::min (a, q (acc[1])), std::min (a, q (acc[2])), std::min (a, q (acc[3])));
            }
        return out;
    }

    juce::String bandLabelText (float f)
    {
        if (f >= 1000.0f)
        {
            const float k = f / 1000.0f;
            const bool whole = std::abs (k - std::round (k)) < 0.001f;
            return juce::String (k, whole ? 0 : (std::abs (k * 10.0f - std::round (k * 10.0f)) < 0.001f ? 1 : 2)) + "k";
        }

        const bool whole = std::abs (f - std::round (f)) < 0.001f;
        return juce::String (f, whole ? 0 : 1);
    }
}

//==============================================================================
ArcBlueLookAndFeel::ArcBlueLookAndFeel()
{
    // Base scheme first so every stock JUCE widget (file browser, audio settings, dialogs, lists)
    // starts out glossy black / neon instead of the default gray; specific colours follow.
    setColourScheme (LookAndFeel_V4::ColourScheme (
        colours::chassis,                   // windowBackground
        colours::glass,                     // widgetBackground
        colours::glass,                     // menuBackground
        colours::steel,                     // outline
        colours::chrome,                    // defaultText
        juce::Colour (0xFF0B3A52),          // defaultFill (deep neon)
        juce::Colours::white,               // highlightedText
        juce::Colour (0xFF00587D),          // highlightedFill
        colours::chrome));                  // menuText

    setColour (juce::PopupMenu::headerTextColourId, colours::arc);
    setColour (juce::ComboBox::buttonColourId, colours::glass);
    setColour (juce::ComboBox::focusedOutlineColourId, colours::arc);
    setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xFF0B3A52));
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::AlertWindow::backgroundColourId, colours::glass);
    setColour (juce::AlertWindow::textColourId, colours::chrome);
    setColour (juce::AlertWindow::outlineColourId, colours::arc);
    setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xFF06080B));
    setColour (juce::TextEditor::textColourId, colours::chrome);
    setColour (juce::TextEditor::outlineColourId, colours::steel);
    setColour (juce::TextEditor::focusedOutlineColourId, colours::arc);
    setColour (juce::TextEditor::highlightColourId, colours::arc.withAlpha (0.35f));
    setColour (juce::TextEditor::highlightedTextColourId, juce::Colours::white);
    setColour (juce::CaretComponent::caretColourId, colours::arc);
    setColour (juce::ListBox::backgroundColourId, colours::glass);
    setColour (juce::ListBox::outlineColourId, colours::steel);
    setColour (juce::ListBox::textColourId, colours::chrome);
    setColour (juce::ScrollBar::thumbColourId, colours::arc.withAlpha (0.5f));
    setColour (juce::TooltipWindow::backgroundColourId, colours::glass);
    setColour (juce::TooltipWindow::textColourId, colours::chrome);
    setColour (juce::TooltipWindow::outlineColourId, colours::arc.withAlpha (0.6f));
    setColour (juce::DocumentWindow::textColourId, colours::chrome);
    setColour (juce::DirectoryContentsDisplayComponent::highlightColourId, colours::arc.withAlpha (0.32f));
    setColour (juce::DirectoryContentsDisplayComponent::textColourId, colours::chrome);
    setColour (juce::DirectoryContentsDisplayComponent::highlightedTextColourId, juce::Colours::white);
    setColour (juce::FileBrowserComponent::currentPathBoxBackgroundColourId, colours::glass);
    setColour (juce::FileBrowserComponent::currentPathBoxTextColourId, colours::chrome);
    setColour (juce::FileBrowserComponent::currentPathBoxArrowColourId, colours::arc);
    setColour (juce::FileBrowserComponent::filenameBoxBackgroundColourId, colours::glass);
    setColour (juce::FileBrowserComponent::filenameBoxTextColourId, colours::chrome);
    setColour (juce::TreeView::backgroundColourId, colours::glass);
    setColour (juce::TreeView::linesColourId, colours::steel);
    setColour (juce::TreeView::selectedItemBackgroundColourId, colours::arc.withAlpha (0.3f));
    setColour (juce::Label::outlineWhenEditingColourId, colours::arc);
    setColour (juce::ToggleButton::tickColourId, colours::arc);

    setColour (juce::ResizableWindow::backgroundColourId, colours::chassis);
    setColour (juce::Label::textColourId, colours::chrome);
    setColour (juce::Slider::textBoxTextColourId, colours::chrome);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, colours::glass);
    setColour (juce::ComboBox::backgroundColourId, colours::glass);
    setColour (juce::ComboBox::textColourId, colours::chrome);
    setColour (juce::ComboBox::outlineColourId, colours::steel);
    setColour (juce::ComboBox::arrowColourId, colours::arc);
    setColour (juce::PopupMenu::backgroundColourId, colours::glass);
    setColour (juce::PopupMenu::textColourId, colours::chrome);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::arc.withAlpha (0.35f));
    setColour (juce::PopupMenu::highlightedTextColourId, colours::chrome);
    setColour (juce::TextButton::buttonColourId, colours::glass);
    setColour (juce::TextButton::textColourOffId, colours::chrome);
    setColour (juce::ToggleButton::textColourId, colours::chrome);
    setColour (juce::ToggleButton::tickColourId, colours::arc);
    setColour (juce::ToggleButton::tickDisabledColourId, colours::steel);
}

void ArcBlueLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPos, float, float,
                                           juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style == juce::Slider::LinearHorizontal)
    {
        const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
        const float cy = bounds.getCentreY();
        const auto slot = juce::Rectangle<float> (bounds.getX(), cy - 2.0f, bounds.getWidth(), 4.0f);
        g.setColour (colours::steel);
        g.fillRoundedRectangle (slot, 2.0f);

        const auto glow = juce::Rectangle<float>::leftTopRightBottom (bounds.getX(), cy - 2.0f,
                                                                       juce::jlimit (bounds.getX(), bounds.getRight(), sliderPos), cy + 2.0f);
        g.setColour (colours::arc.withAlpha (0.85f));
        g.fillRoundedRectangle (glow, 2.0f);

        const auto cap = juce::Rectangle<float> (sliderPos - 5.0f, cy - 7.0f, 10.0f, 14.0f);
        g.setColour (colours::faderCap);
        g.fillRoundedRectangle (cap, 2.0f);
        g.setColour (colours::arc);
        g.drawRoundedRectangle (cap, 2.0f, 1.1f);
        return;
    }

    if (style != juce::Slider::LinearVertical)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, 0.0f, 0.0f, style, slider);
        return;
    }

    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
    const float cx = bounds.getCentreX();

    // Track slot
    const auto slot = juce::Rectangle<float> (cx - 2.0f, bounds.getY(), 4.0f, bounds.getHeight());
    g.setColour (colours::steel);
    g.fillRoundedRectangle (slot, 2.0f);

    // Glow from the 0 dB centre line to the thumb
    const float zeroY = bounds.getCentreY();
    const auto glow = juce::Rectangle<float>::leftTopRightBottom (cx - 2.0f, juce::jmin (zeroY, sliderPos),
                                                                   cx + 2.0f, juce::jmax (zeroY, sliderPos));
    g.setColour (colours::arc.withAlpha (0.8f));
    g.fillRoundedRectangle (glow, 2.0f);

    // 0 dB tick
    g.setColour (colours::textSecondary.withAlpha (0.5f));
    g.drawHorizontalLine (juce::roundToInt (zeroY), cx - 8.0f, cx + 8.0f);

    // Matte black fader cap with a neon-blue LED centre slit
    const auto cap = juce::Rectangle<float> (cx - 9.0f, sliderPos - 7.0f, 18.0f, 14.0f);
    g.setColour (colours::faderCap);
    g.fillRoundedRectangle (cap, 2.5f);
    g.setColour (colours::steel);
    g.drawRoundedRectangle (cap, 2.5f, 1.0f);
    g.setColour (colours::arc);
    g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 6.0f, 2.0f));
}

void ArcBlueLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                           float pos, float startAngle, float endAngle, juce::Slider& slider)
{
    const bool isMaster = slider.getMaximum() > 150.0;
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat()
                            .reduced (isMaster ? 22.0f : 8.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float lineW = juce::jmax (3.0f, radius * 0.12f);
    const float arcRadius = radius - lineW * 0.5f;

    // Background ring
    juce::Path bg;
    bg.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::steel);
    g.strokePath (bg, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Value ring: neon blue up to unity (half way on the master dial), amber-to-red above it.
    const float angle = startAngle + pos * (endAngle - startAngle);
    const float unityAngle = isMaster ? startAngle + 0.5f * (endAngle - startAngle) : endAngle;

    juce::Path blue;
    blue.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, juce::jmin (angle, unityAngle), true);
    g.setColour (colours::arc);
    g.strokePath (blue, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (angle > unityAngle)
    {
        juce::Path hot;
        hot.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, unityAngle, angle, true);
        const float over = (angle - unityAngle) / juce::jmax (0.001f, endAngle - unityAngle);
        g.setColour (colours::meterAmber.interpolatedWith (colours::meterRed, over));
        g.strokePath (hot, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Knob body + pointer
    const float knobR = radius - lineW * 2.2f;
    g.setColour (colours::glass);
    g.fillEllipse (centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f);
    g.setColour (colours::steel);
    g.drawEllipse (centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f, 1.5f);

    if (isMaster)
    {
        g.setColour (colours::chrome);
        g.setFont (juce::FontOptions (knobR * 0.42f));
        g.drawText (juce::String (juce::roundToInt (slider.getValue())) + "%",
                    juce::Rectangle<float> (centre.x - knobR, centre.y - knobR * 0.45f, knobR * 2.0f, knobR * 0.55f),
                    juce::Justification::centred);
        g.setColour (colours::textSecondary);
        auto masterFont = juce::Font { juce::FontOptions (juce::jmax (9.0f, knobR * 0.18f)) };
        masterFont.setExtraKerningFactor (0.18f);
        g.setFont (masterFont);
        g.drawText ("MASTER",
                    juce::Rectangle<float> (centre.x - knobR, centre.y + knobR * 0.08f, knobR * 2.0f, knobR * 0.35f),
                    juce::Justification::centred);

        auto labelAt = [&] (float ang, const juce::String& text, juce::Colour c, juce::Justification just)
        {
            const auto p = centre.getPointOnCircumference (radius + 12.0f, ang);
            g.setColour (c);
            g.setFont (juce::FontOptions (10.0f));
            g.drawText (text, juce::Rectangle<float> (p.x - 20.0f, p.y - 8.0f, 40.0f, 16.0f), just);
        };
        labelAt (startAngle, "0", colours::textSecondary, juce::Justification::centredRight);
        labelAt (unityAngle, "100", colours::textSecondary, juce::Justification::centred);
        labelAt (endAngle, "200", colours::meterRed, juce::Justification::centredLeft);
    }

    juce::Path pointer;
    pointer.addRoundedRectangle (-1.5f, -knobR + 4.0f, 3.0f, knobR * 0.45f, 1.5f);
    g.setColour (colours::chrome);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
}


//==============================================================================
// Themed menus, dropdowns, dialogs and window chrome
//==============================================================================
void ArcBlueLookAndFeel::fillGlossyPanel (juce::Graphics& g, juce::Rectangle<float> r, float corner, bool neonEdge)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xFF1B2029), r.getX(), r.getY(),
                                             colours::glass, r.getX(), r.getBottom(), false));
    if (corner > 0.0f) g.fillRoundedRectangle (r, corner); else g.fillRect (r);

    // Gloss: a soft white sheen over the top of the panel.
    const auto sheen = r.withHeight (juce::jmin (r.getHeight() * 0.5f, 30.0f));
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.075f), sheen.getX(), sheen.getY(),
                                             juce::Colours::white.withAlpha (0.0f), sheen.getX(), sheen.getBottom(), false));
    if (corner > 0.0f) g.fillRoundedRectangle (sheen, corner); else g.fillRect (sheen);

    if (neonEdge)
    {
        g.setColour (colours::arc.withAlpha (0.6f));
        if (corner > 0.0f) g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f);
        else g.drawRect (r, 1.0f);
    }
}

void ArcBlueLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    fillGlossyPanel (g, { 0.0f, 0.0f, (float) width, (float) height }, 0.0f, true);
}

juce::Font ArcBlueLookAndFeel::getPopupMenuFont()
{
    return juce::Font (juce::FontOptions (15.0f));
}

void ArcBlueLookAndFeel::getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                                    int& idealWidth, int& idealHeight)
{
    LookAndFeel_V4::getIdealPopupMenuItemSize (text, isSeparator, standardMenuItemHeight, idealWidth, idealHeight);
    idealHeight = isSeparator ? 9 : juce::jmax (idealHeight, 26);
    idealWidth += 12;
}

void ArcBlueLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area,
                                            bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                                            const juce::String& text, const juce::String& shortcutKeyText,
                                            const juce::Drawable* icon, const juce::Colour* textColourToUse)
{
    if (isSeparator)
    {
        const auto r = area.reduced (10, 0).toFloat();
        const float y = r.getCentreY();
        juce::ColourGradient grad (colours::arc.withAlpha (0.0f), r.getX(), y, colours::arc.withAlpha (0.0f), r.getRight(), y, false);
        grad.addColour (0.5, colours::arc.withAlpha (0.55f));
        g.setGradientFill (grad);
        g.fillRect (r.getX(), y - 0.5f, r.getWidth(), 1.0f);
        return;
    }

    auto r = area.reduced (3, 1).toFloat();
    if (isHighlighted && isActive)
    {
        g.setGradientFill (juce::ColourGradient (colours::arc.withAlpha (0.36f), r.getX(), r.getY(),
                                                 colours::arc.withAlpha (0.10f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (colours::arc.withAlpha (0.8f));
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (colours::arc);
        g.fillRoundedRectangle (r.getX() + 1.5f, r.getY() + 4.0f, 3.0f, r.getHeight() - 8.0f, 1.5f);
    }

    const auto textColour = ! isActive ? colours::textSecondary.withAlpha (0.45f)
                          : isHighlighted ? juce::Colours::white
                          : (textColourToUse != nullptr ? *textColourToUse : colours::chrome);

    auto font = getPopupMenuFont();
    const float maxFontHeight = r.getHeight() / 1.35f;
    if (font.getHeight() > maxFontHeight)
        font.setHeight (maxFontHeight);
    g.setFont (font);

    const float gutter = r.getHeight();
    const auto tickArea = r.withWidth (gutter);
    if (icon != nullptr)
    {
        icon->drawWithin (g, tickArea.reduced (6.0f), juce::RectanglePlacement::centred, isActive ? 1.0f : 0.4f);
    }
    else if (isTicked)
    {
        const auto c = tickArea.getCentre();
        g.setColour (colours::arc.withAlpha (0.25f));
        g.fillEllipse (c.x - 7.0f, c.y - 7.0f, 14.0f, 14.0f);
        g.setColour (colours::arc);
        g.fillEllipse (c.x - 4.0f, c.y - 4.0f, 8.0f, 8.0f);
    }

    auto textArea = r.withTrimmedLeft (gutter).withTrimmedRight (hasSubMenu ? 22.0f : 10.0f);

    if (hasSubMenu)
    {
        const float ax = r.getRight() - 14.0f, ay = r.getCentreY();
        juce::Path arrow;
        arrow.startNewSubPath (ax - 3.0f, ay - 5.0f);
        arrow.lineTo (ax + 2.0f, ay);
        arrow.lineTo (ax - 3.0f, ay + 5.0f);
        g.setColour (isActive ? colours::arc : colours::steel);
        g.strokePath (arrow, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    if (shortcutKeyText.isNotEmpty())
    {
        g.setColour (colours::textSecondary.withAlpha (isActive ? 0.9f : 0.4f));
        g.setFont (font.withHeight (font.getHeight() * 0.8f));
        g.drawText (shortcutKeyText, textArea, juce::Justification::centredRight, true);
        g.setFont (font);
    }

    g.setColour (textColour);
    g.drawFittedText (text, textArea.toNearestInt(), juce::Justification::centredLeft, 1);
}

void ArcBlueLookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& text)
{
    auto f = juce::Font (juce::FontOptions (11.5f, juce::Font::bold));
    f.setExtraKerningFactor (0.14f);
    g.setFont (f);
    g.setColour (colours::arc);
    auto r = area.reduced (12, 0);
    g.drawFittedText (text.toUpperCase(), r.withTrimmedBottom (3), juce::Justification::bottomLeft, 1);
    g.setColour (colours::arc.withAlpha (0.25f));
    g.fillRect (r.getX(), r.getBottom() - 1, r.getWidth(), 1);
}

void ArcBlueLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                       int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    fillGlossyPanel (g, r, 4.0f, false);
    const bool hot = box.isMouseOver (true) || box.hasKeyboardFocus (true) || box.isPopupActive();
    g.setColour (colours::arc.withAlpha ((hot ? 0.95f : 0.5f) * (box.isEnabled() ? 1.0f : 0.4f)));
    g.drawRoundedRectangle (r, 4.0f, hot ? 1.4f : 1.1f);

    const float cx = (float) width - 15.0f, cy = (float) height * 0.5f;
    juce::Path chevron;
    chevron.startNewSubPath (cx - 5.0f, cy - 2.5f);
    chevron.lineTo (cx, cy + 2.5f);
    chevron.lineTo (cx + 5.0f, cy - 2.5f);
    g.setColour (colours::arc.withAlpha (box.isEnabled() ? 1.0f : 0.4f));
    g.strokePath (chevron, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font ArcBlueLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return juce::Font (juce::FontOptions (juce::jmin (15.0f, (float) box.getHeight() * 0.52f)));
}

void ArcBlueLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (4, 1, box.getWidth() - 30, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

void ArcBlueLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                               bool over, bool down)
{
    const auto r = button.getLocalBounds().toFloat().reduced (0.5f);
    const float alpha = button.isEnabled() ? 1.0f : 0.4f;
    if (down)
    {
        g.setColour (colours::steel);
        g.fillRoundedRectangle (r, 4.0f);
    }
    else
    {
        fillGlossyPanel (g, r, 4.0f, false);
    }
    if (button.getToggleState())
    {
        g.setColour (colours::arc.withAlpha (0.28f));
        g.fillRoundedRectangle (r, 4.0f);
    }
    g.setColour (colours::arc.withAlpha ((over || button.getToggleState() ? 0.95f : 0.5f) * alpha));
    g.drawRoundedRectangle (r, 4.0f, over ? 1.4f : 1.1f);
}

juce::Font ArcBlueLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    auto f = juce::Font (juce::FontOptions (juce::jmin (13.5f, (float) buttonHeight * 0.5f), juce::Font::bold));
    f.setExtraKerningFactor (0.06f);
    return f;
}

void ArcBlueLookAndFeel::drawAlertBox (juce::Graphics& g, juce::AlertWindow& alert, const juce::Rectangle<int>& textArea, juce::TextLayout& textLayout)
{
    fillGlossyPanel (g, alert.getLocalBounds().toFloat(), 0.0f, true);
    g.setColour (colours::arc);
    g.fillRect (1, 1, alert.getWidth() - 2, 2);
    textLayout.draw (g, textArea.toFloat());
}

juce::Font ArcBlueLookAndFeel::getAlertWindowTitleFont()   { return juce::Font (juce::FontOptions (17.0f, juce::Font::bold)); }
juce::Font ArcBlueLookAndFeel::getAlertWindowMessageFont() { return juce::Font (juce::FontOptions (14.5f)); }
juce::Font ArcBlueLookAndFeel::getAlertWindowFont()        { return juce::Font (juce::FontOptions (14.0f)); }

void ArcBlueLookAndFeel::drawDocumentWindowTitleBar (juce::DocumentWindow& window, juce::Graphics& g, int w, int h,
                                                     int titleSpaceX, int titleSpaceW, const juce::Image*, bool drawTitleTextOnLeft)
{
    g.setGradientFill (juce::ColourGradient (colours::chassis.brighter (0.14f), 0.0f, 0.0f,
                                             juce::Colour (0xFF0B0D11), 0.0f, (float) h, false));
    g.fillAll();
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.06f), 0.0f, 0.0f,
                                             juce::Colours::white.withAlpha (0.0f), 0.0f, (float) h * 0.5f, false));
    g.fillRect (0, 0, w, h / 2);
    g.setColour (colours::arc.withAlpha (0.6f));
    g.fillRect (0, h - 1, w, 1);

    auto f = juce::Font (juce::FontOptions ((float) h * 0.5f, juce::Font::bold));
    f.setExtraKerningFactor (0.08f);
    g.setFont (f);
    g.setColour (window.isActiveWindow() ? colours::chrome : colours::textSecondary);
    g.drawText (window.getName(), titleSpaceX + 4, 0, titleSpaceW - 8, h,
                drawTitleTextOnLeft ? juce::Justification::centredLeft : juce::Justification::centred, true);
}

namespace
{
    class TitleBarButton final : public juce::Button
    {
    public:
        TitleBarButton (const juce::String& name, int t) : juce::Button (name), type (t) {}

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (3.0f);
            const bool isClose = type == juce::DocumentWindow::closeButton;
            const auto hot = isClose ? colours::meterRed : colours::arc;
            if (over || down)
            {
                g.setColour (hot.withAlpha (down ? 0.45f : 0.25f));
                g.fillRoundedRectangle (r, 3.0f);
            }
            const auto c = r.getCentre();
            const float s = juce::jmin (r.getWidth(), r.getHeight()) * 0.26f;
            g.setColour (over ? juce::Colours::white : colours::chrome.withAlpha (0.85f));
            juce::Path p;
            if (isClose)
            {
                p.startNewSubPath (c.x - s, c.y - s); p.lineTo (c.x + s, c.y + s);
                p.startNewSubPath (c.x + s, c.y - s); p.lineTo (c.x - s, c.y + s);
            }
            else if (type == juce::DocumentWindow::minimiseButton)
            {
                p.startNewSubPath (c.x - s, c.y + s * 0.6f); p.lineTo (c.x + s, c.y + s * 0.6f);
            }
            else
            {
                p.addRectangle (c.x - s, c.y - s, s * 2.0f, s * 2.0f);
            }
            g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

    private:
        int type;
    };
}

juce::Button* ArcBlueLookAndFeel::createDocumentWindowButton (int buttonType)
{
    const auto name = buttonType == juce::DocumentWindow::closeButton ? "close"
                    : buttonType == juce::DocumentWindow::minimiseButton ? "minimise" : "maximise";
    return new TitleBarButton (name, buttonType);
}

void ArcBlueLookAndFeel::drawResizableWindowBorder (juce::Graphics& g, int w, int h, const juce::BorderSize<int>& border, juce::ResizableWindow&)
{
    juce::RectangleList<int> frame (juce::Rectangle<int> (0, 0, w, h));
    frame.subtract (border.subtractedFrom (juce::Rectangle<int> (0, 0, w, h)));
    g.setColour (juce::Colour (0xFF0B0D11));
    g.fillRectList (frame);
    g.setColour (colours::arc.withAlpha (0.35f));
    g.drawRect (0, 0, w, h, 1);
}

void ArcBlueLookAndFeel::drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool dragging)
{
    const float lineThickness = juce::jmin ((float) w, (float) h) * 0.075f;
    g.setColour (colours::arc.withAlpha (over || dragging ? 1.0f : 0.55f));
    for (float i = 0.0f; i < 1.0f; i += 0.3f)
        g.drawLine ((float) w * i, (float) h + 1.0f, (float) w + 1.0f, (float) h * i, juce::jmax (1.2f, lineThickness));
}

void ArcBlueLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    g.setColour (colours::glass);
    g.fillRect (r);
    g.setColour (colours::arc.withAlpha (0.6f));
    g.drawRect (r, 1.0f);
    g.setColour (colours::chrome);
    g.setFont (juce::FontOptions (13.0f));
    g.drawFittedText (text, r.reduced (6.0f, 2.0f).toNearestInt(), juce::Justification::centredLeft, 4);
}

void ArcBlueLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height, bool vertical,
                                        int thumbStart, int thumbSize, bool over, bool down)
{
    g.setColour (colours::glass);
    g.fillRect (x, y, width, height);
    const auto thumb = vertical ? juce::Rectangle<int> (x, thumbStart, width, thumbSize)
                                : juce::Rectangle<int> (thumbStart, y, thumbSize, height);
    g.setColour (colours::arc.withAlpha (down ? 0.85f : over ? 0.7f : 0.45f));
    g.fillRoundedRectangle (thumb.reduced (2).toFloat(), 3.0f);
}

void ArcBlueLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    g.setColour (editor.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height), 3.0f);
}

void ArcBlueLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    if (! editor.isEnabled() || editor.isReadOnly())
        return;
    const bool focused = editor.hasKeyboardFocus (true);
    g.setColour (focused ? colours::arc : colours::steel);
    g.drawRoundedRectangle (juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f), 3.0f, focused ? 1.5f : 1.0f);
}

//==============================================================================
StereoLevelsComponent::StereoLevelsComponent (ArcBlueEQ32AudioProcessor& p)
    : processor (p)
{
    setInterceptsMouseClicks (true, false);
    setTooltip ("TRUE PEAK shows the held maximum at the output. Click the readout to reset it.");
}

float StereoLevelsComponent::toDb (float linear) noexcept
{
    return linear > 1.0e-8f ? juce::Decibels::gainToDecibels (linear) : -100.0f;
}

juce::Rectangle<float> StereoLevelsComponent::barBounds (int channel, juce::Rectangle<float> area) const noexcept
{
    const float titleH = 22.0f;
    const float scaleH = 18.0f;
    const float readoutH = 56.0f;
    auto bars = area.withTrimmedTop (titleH).withTrimmedBottom (scaleH + readoutH);
    const float rowH = bars.getHeight() * 0.5f;
    auto row = bars.withY (bars.getY() + rowH * (float) channel).withHeight (rowH).reduced (0.0f, 6.0f);
    row.removeFromLeft (22.0f); // L / R label
    row.removeFromRight (40.0f); // room for the "0 dBFS" label
    return row;
}

void StereoLevelsComponent::pullLevels (float dtSeconds)
{
    const auto take = [] (std::atomic<float>& slot)
    {
        return slot.exchange (0.0f, std::memory_order_relaxed);
    };

    const float dbL = toDb (take (processor.meterPeakL));
    const float dbR = toDb (take (processor.meterPeakR));
    const float decay = 30.0f * dtSeconds;

    barDbL = dbL > barDbL ? dbL : barDbL - decay;
    barDbR = dbR > barDbR ? dbR : barDbR - decay;

    const auto updateHold = [dtSeconds] (float db, float& hold, float& timer)
    {
        if (db >= hold - 0.01f)
        {
            hold = db;
            timer = 1.5f;
        }
        else if (timer > 0.0f)
        {
            timer -= dtSeconds;
        }
        else
        {
            hold -= 20.0f * dtSeconds;
        }
        hold = juce::jmax (hold, db, -100.0f);
    };
    updateHold (barDbL, holdDbL, holdTimerL);
    updateHold (barDbR, holdDbR, holdTimerR);

    heldTpLin = processor.outputTruePeak.load (std::memory_order_relaxed);
    lamp = processor.limiterLamp.load (std::memory_order_relaxed);
}

void StereoLevelsComponent::mouseDown (const juce::MouseEvent& e)
{
    if (tpBox.contains (e.position))
    {
        processor.resetTruePeakHold();
        heldTpLin = 0.0f;
        if (lamp >= 2)
            lamp = 0;
        repaint();
    }
}

void StereoLevelsComponent::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (tpBox.contains (e.position) ? juce::MouseCursor::PointingHandCursor
                                                : juce::MouseCursor::NormalCursor);
}

void StereoLevelsComponent::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (8.0f, 6.0f);

    auto titleFont = juce::Font { juce::FontOptions (11.0f, juce::Font::bold) };
    titleFont.setExtraKerningFactor (0.16f);
    g.setFont (titleFont);
    g.setColour (colours::textSecondary);
    g.drawText ("STEREO LEVELS", area.removeFromTop (20.0f), juce::Justification::centredLeft);

    const float scaleH = 18.0f;
    const float readoutH = 56.0f;
    auto readout = area.removeFromBottom (readoutH);
    auto scale = area.removeFromBottom (scaleH);

    const auto dbToX = [] (float db, juce::Rectangle<float> bar)
    {
        const float t = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        return bar.getX() + t * bar.getWidth();
    };

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto bar = barBounds (ch, getLocalBounds().toFloat().reduced (8.0f, 6.0f));
        auto labelBox = juce::Rectangle<float> (bar.getX() - 22.0f, bar.getY(), 20.0f, bar.getHeight());
        g.setColour (colours::chrome);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (ch == 0 ? "L" : "R", labelBox, juce::Justification::centredLeft);

        g.setColour (colours::glass);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (colours::steel);
        g.drawRoundedRectangle (bar, 3.0f, 1.0f);

        const float db = ch == 0 ? barDbL : barDbR;
        const float hold = ch == 0 ? holdDbL : holdDbR;
        const float fillR = dbToX (db, bar);
        if (fillR > bar.getX() + 1.0f)
        {
            auto fill = bar.reduced (2.0f).withRight (fillR);
            juce::ColourGradient grad (colours::meterAmber, bar.getX(), bar.getY(),
                                       colours::meterRed, bar.getRight(), bar.getY(), false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (fill, 2.0f);
        }

        if (hold > -60.0f)
        {
            const float hx = dbToX (hold, bar);
            g.setColour (colours::chrome);
            g.fillRect (hx, bar.getY() + 2.0f, 3.0f, bar.getHeight() - 4.0f);
        }
    }

    // dBFS scale under the bars, using the L bar as the reference width
    const auto scaleBar = barBounds (0, getLocalBounds().toFloat().reduced (8.0f, 6.0f));
    const float marks[] = { -60.0f, -36.0f, -18.0f, -6.0f, 0.0f };
    g.setFont (juce::FontOptions (9.5f));
    for (int i = 0; i < 5; ++i)
    {
        const float x = dbToX (marks[i], scaleBar);
        g.setColour (colours::steel.withAlpha (0.8f));
        g.drawVerticalLine (juce::roundToInt (x), scale.getY(), scale.getY() + 4.0f);
        g.setColour (colours::textSecondary);
        if (i == 4)
        {
            g.drawText ("0 dBFS", x - 4.0f, scale.getY() + 3.0f, 48.0f, scale.getHeight() - 3.0f,
                        juce::Justification::centredLeft);
        }
        else
        {
            const juce::String lab (juce::roundToInt (marks[i]));
            const float tw = 40.0f;
            auto just = (i == 0 ? juce::Justification::centredLeft : juce::Justification::centred);
            g.drawText (lab, x - tw * 0.5f, scale.getY() + 3.0f, tw, scale.getHeight() - 3.0f, just);
        }
    }

    // TRUE PEAK / CEILING / LIMITER row
    auto row = readout.reduced (0.0f, 2.0f);
    auto headerFont = juce::Font { juce::FontOptions (10.0f, juce::Font::bold) };
    headerFont.setExtraKerningFactor (0.12f);

    auto drawBox = [&] (juce::Rectangle<float> col, const juce::String& heading,
                        const juce::String& value, juce::Colour valueColour, juce::Rectangle<float>* store)
    {
        g.setFont (headerFont);
        g.setColour (colours::textSecondary);
        g.drawText (heading, col.removeFromTop (14.0f), juce::Justification::centredLeft);
        col = col.removeFromTop (28.0f);
        g.setColour (colours::glass);
        g.fillRoundedRectangle (col, 3.0f);
        g.setColour (colours::steel);
        g.drawRoundedRectangle (col, 3.0f, 1.0f);
        g.setColour (valueColour);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (value, col, juce::Justification::centred);
        if (store != nullptr)
            *store = col;
    };

    auto tpCol = row.removeFromLeft (130.0f);
    const juce::String tpText = heldTpLin > 1.0e-8f
                                    ? juce::String (toDb (heldTpLin), 1) + " dBTP"
                                    : "-inf dBTP";
    drawBox (tpCol, "TRUE PEAK", tpText, colours::arc, &tpBox);

    row.removeFromLeft (16.0f);
    auto ceilCol = row.removeFromLeft (130.0f);
    drawBox (ceilCol, "CEILING", "-1.0 dBTP", colours::chrome, nullptr);

    row.removeFromLeft (16.0f);
    auto lampCol = row;
    g.setFont (headerFont);
    g.setColour (colours::textSecondary);
    auto lampTitle = lampCol.removeFromTop (14.0f);
    g.drawText ("LIMITER", lampTitle, juce::Justification::centredLeft);

    const auto lampCentre = juce::Point<float> (lampCol.getX() + 14.0f, lampCol.getY() + 14.0f);
    const float lampR = 9.0f;
    const auto lampC = lamp == 2 ? colours::meterRed
                                 : lamp == 1 ? colours::meterAmber
                                             : colours::steel;
    g.setColour (colours::glass);
    g.fillEllipse (lampCentre.x - lampR, lampCentre.y - lampR, lampR * 2.0f, lampR * 2.0f);
    g.setColour (lampC);
    g.drawEllipse (lampCentre.x - lampR, lampCentre.y - lampR, lampR * 2.0f, lampR * 2.0f, 1.5f);
    if (lamp > 0)
    {
        g.setColour (lampC.withAlpha (0.28f));
        g.fillEllipse (lampCentre.x - lampR - 3.0f, lampCentre.y - lampR - 3.0f, (lampR + 3.0f) * 2.0f, (lampR + 3.0f) * 2.0f);
        g.setColour (lampC);
        g.fillEllipse (lampCentre.x - lampR + 2.5f, lampCentre.y - lampR + 2.5f, (lampR - 2.5f) * 2.0f, (lampR - 2.5f) * 2.0f);
    }

    g.setColour (colours::textSecondary.withAlpha (0.9f));
    g.setFont (juce::FontOptions (9.0f));
    const auto cap = juce::Rectangle<float> (lampCentre.x + 18.0f, lampCol.getY() + 2.0f,
                                             juce::jmax (0.0f, lampCol.getRight() - (lampCentre.x + 18.0f)), 24.0f);
    g.drawFittedText ("lights amber when limiting, red when ceiling hit",
                      cap.toNearestInt(), juce::Justification::centredLeft, 2);
}

//==============================================================================
FullPanel::FullPanel (ArcBlueEQ32AudioProcessor& p)
    : presetBox (p), processorRef (p), stereoLevels (p)
{

    for (int b = 0; b < kNumBands; ++b)
    {
        auto& s = bandSliders[(size_t) b];
        s.setSliderStyle (juce::Slider::LinearVertical);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setDoubleClickReturnValue (true, 0.0);
        s.setPopupDisplayEnabled (true, true, this);
        addAndMakeVisible (s);
        bandAttachments.push_back (std::make_unique<SliderAttachment> (processorRef.apvts, ids::bandGain (b), s));

        auto& l = bandLabels[(size_t) b];
        l.setText (bandLabelText (kBandFrequencies[(size_t) b]), juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centred);
        l.setFont (juce::FontOptions (10.5f));
        l.setColour (juce::Label::textColourId, colours::textSecondary);
        l.setMinimumHorizontalScale (0.6f);
        addAndMakeVisible (l);
    }

    presetBox.setTooltip ("Pick a preset. The same menu saves, renames, deletes and resets presets.");
    addAndMakeVisible (presetBox);

    compactButton.setTooltip ("Shrink to a small strip you can park at the side of the screen");
    compactButton.onClick = [this] { if (onCompactClicked) onCompactClicked(); };
    addAndMakeVisible (compactButton);

    flatButton.setTooltip ("Set the active EQ bands to 0 dB");
    flatButton.onClick = [this]
    {
        processorRef.flattenActiveEq();
        processorRef.clearPresetSelection();
        presetBox.setSelectedId (0, juce::dontSendNotification);
    };
    addAndMakeVisible (flatButton);

    eqModeButton.setTooltip ("Switch between the 32-band graphic EQ and the 6-band parametric EQ");
    eqModeButton.onClick = [this]
    {
        processorRef.setParametricMode (! processorRef.isParametricMode());
        syncEqModeUi();
    };
    addAndMakeVisible (eqModeButton);

    addAndMakeVisible (bypassButton);
    bypassAttachment = std::make_unique<ButtonAttachment> (processorRef.apvts, ids::bypass, bypassButton);

    parametricPanel = std::make_unique<ParametricPanel> (processorRef);
    addChildComponent (*parametricPanel);
    syncEqModeUi();

    masterDial.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    masterDial.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    masterDial.setDoubleClickReturnValue (true, 100.0);
    masterDial.setTooltip ("Master volume. 100% = 0 dB, 200% = +6 dB. Double-click resets to 100%.");
    addAndMakeVisible (masterDial);
    masterAttachment = std::make_unique<SliderAttachment> (processorRef.apvts, ids::masterVolume, masterDial);

    masterCaption.setText ("OVERDRIVE ZONE\n101-200%", juce::dontSendNotification);
    masterCaption.setFont (juce::FontOptions (10.0f));
    masterCaption.setColour (juce::Label::textColourId, colours::meterAmber);
    masterCaption.setJustificationType (juce::Justification::centredLeft);
    masterCaption.setMinimumHorizontalScale (1.0f);
    addAndMakeVisible (masterCaption);

    trimDial.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    trimDial.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
    trimDial.setTextValueSuffix (" dB");
    trimDial.setDoubleClickReturnValue (true, 0.0);
    addAndMakeVisible (trimDial);
    trimAttachment = std::make_unique<SliderAttachment> (processorRef.apvts, ids::inputTrim, trimDial);

    trimLabel.setText ("INPUT TRIM", juce::dontSendNotification);
    trimLabel.setFont (juce::FontOptions (11.0f));
    trimLabel.setColour (juce::Label::textColourId, colours::textSecondary);
    trimLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (trimLabel);

    addAndMakeVisible (stereoLevels);

    if (AudioBridge::factory != nullptr)
    {
        audioBridge = AudioBridge::factory();

        outputButton.setTooltip ("Choose which speakers or headset the sound plays on");
        outputButton.onClick = [this] { showOutputMenu(); };
        addAndMakeVisible (outputButton);
    }

    if (MediaDeckComponent::factory != nullptr)
    {
        mediaDeck = MediaDeckComponent::factory (processorRef);
        mediaDeck->onPreferredHeightChanged = [this]
        {
            setSize (kEditorWidth, designHeight());
            if (onDesignSizeChanged)
                onDesignSizeChanged();
        };
        addAndMakeVisible (*mediaDeck);
    }

    logoSource = juce::ImageFileFormat::loadFrom (BinaryData::logo_png, (size_t) BinaryData::logo_pngSize)
                     .convertedToFormat (juce::Image::ARGB);

    startTimerHz (30);
    setSize (kEditorWidth, designHeight());
}

FullPanel::~FullPanel()
{
    stopTimer();
    mediaDeck.reset();
    audioBridge.reset();
}

void FullPanel::showOutputMenu()
{
    if (audioBridge == nullptr)
        return;

    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    menu.addSectionHeader ("Play sound on");

    const auto outs = audioBridge->getSelectableOutputs();
    const auto cur = audioBridge->getCurrentOutput();
    for (int i = 0; i < outs.size(); ++i)
        menu.addItem (100 + i, outs[i], true, outs[i] == cur);

    menu.addSeparator();
    menu.addItem (1, "Audio settings...");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (outputButton),
                        [this, outs, safe = juce::Component::SafePointer<juce::Component> (this)] (int result)
                        {
                            if (safe == nullptr || audioBridge == nullptr)
                                return;
                            if (result == 1)
                                audioBridge->showSettings();
                            else if (result >= 100 && result - 100 < outs.size())
                                audioBridge->selectOutput (outs[result - 100]);
                        });
}

void FullPanel::syncEqModeUi()
{
    const bool parametric = processorRef.isParametricMode();
    eqModeButton.setButtonText (parametric ? "PARAMETRIC 6" : "GRAPHIC 32");
    eqModeButton.setToggleState (parametric, juce::dontSendNotification);

    for (int b = 0; b < kNumBands; ++b)
    {
        bandSliders[(size_t) b].setVisible (! parametric);
        bandLabels[(size_t) b].setVisible (! parametric);
    }

    if (parametricPanel != nullptr)
    {
        parametricPanel->setVisible (parametric);
        if (parametric)
            parametricPanel->setBounds (glassPanel);
    }

    flatButton.setTooltip (parametric ? "Set all 6 parametric gains to 0 dB"
                                      : "Set all 32 bands to 0 dB");
    repaint();
}

void FullPanel::timerCallback()
{
    presetBox.refreshFromProcessor();
    syncEqModeUi();
    if (! isShowing())
        return; // compact mode: the strip pulls the meters

    stereoLevels.pullLevels (1.0f / 30.0f);
    stereoLevels.repaint();

    if (audioBridge == nullptr)
        return;

    const auto decay = [] (float level, float peak) { return juce::jmax (peak, level * 0.85f); };
    inLevel = decay (inLevel, processorRef.inputPeak.exchange (0.0f));
    outLevel = decay (outLevel, processorRef.outputPeak.exchange (0.0f));

    const auto cur = audioBridge->getCurrentOutput();
    const auto rate = audioBridge->getSampleRate();
    auto text = "OUTPUT:  " + (cur.isEmpty() ? juce::String ("none") : cur);
    if (rate > 0.0)
        text << "  (" << juce::String (rate / 1000.0, 1) << " kHz)";
    outputButton.setButtonText (text);
    warningText = audioBridge->getWarning();
    repaint (inLed.getUnion (outLed).expanded (30, 6));
    repaint (outputButton.getX(), outputButton.getBottom() + 2, outputButton.getWidth(), 20); // whole hint / warning line
}

void FullPanel::paint (juce::Graphics& g)
{
    // Brushed gunmetal chassis
    g.setGradientFill (juce::ColourGradient (colours::chassis.brighter (0.08f), 0.0f, 0.0f,
                                             colours::chassis.darker (0.25f), 0.0f, (float) getHeight(), false));
    g.fillAll();

    // Glossy dark walnut trim around the whole window (sides 20, top 8, bottom 14 - inside the existing margins,
    // so no control moves). Everything else below paints over it where they overlap.
    walnut::paintWindowFrame (g, walnutFrame, getLocalBounds(), 20.0f, 8.0f, 14.0f);

    // Header logo (Resources/logo.png: Tejas Blue Labs / ARC BLUE EQ32 artwork with the black keyed out).
    // It is area-averaged once per display scale to the exact pixel size, then drawn 1:1.
    if (logoSource.isValid())
    {
        const float scale = juce::jmax (1.0f, std::round ((float) g.getInternalContext().getPhysicalPixelScaleFactor() * 4.0f) / 4.0f);
        if (! logoScaled.isValid() || scale != logoScale)
        {
            logoScaled = areaResample (logoSource, juce::roundToInt ((float) kLogoW * scale), juce::roundToInt ((float) kLogoH * scale));
            logoScale = scale;
        }
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (logoScaled, juce::Rectangle<float> ((float) kLogoX, (float) kLogoY, (float) kLogoW, (float) kLogoH));
    }

    // Standalone: IN / OUT signal lights and warning text
    if (audioBridge != nullptr)
    {
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        const auto led = [&g] (juce::Rectangle<int> r, float level, const juce::String& label)
        {
            const auto c = level > 0.9f ? colours::meterRed : level > 0.5f ? colours::meterAmber : colours::arc;
            const float lit = level > 0.0005f ? juce::jlimit (0.35f, 1.0f, 0.5f + level) : 0.0f;
            g.setColour (colours::glass);
            g.fillEllipse (r.toFloat());
            g.setColour (colours::steel);
            g.drawEllipse (r.toFloat(), 1.0f);
            if (lit > 0.0f)
            {
                g.setColour (c.withAlpha (0.25f * lit));
                g.fillEllipse (r.toFloat().expanded (3.0f));
                g.setColour (c.withAlpha (lit));
                g.fillEllipse (r.toFloat().reduced (2.0f));
            }
            g.setColour (colours::textSecondary);
            g.drawText (label, r.getRight() + 6, r.getY() - 3, 34, r.getHeight() + 6, juce::Justification::centredLeft);
        };
        led (inLed, inLevel, "IN");
        led (outLed, outLevel, "OUT");

        if (warningText.isNotEmpty())
        {
            g.setColour (colours::meterAmber);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (warningText, outputButton.getX(), outputButton.getBottom() + 4, outputButton.getWidth(), 16, juce::Justification::centredLeft);
        }
        else if (inLevel < 0.0005f)
        {
            g.setColour (colours::textSecondary.withAlpha (0.8f));
            g.setFont (juce::FontOptions (11.0f));
            g.drawText ("IN light is dark = nothing is arriving. Set Windows sound output to CABLE Input.",
                        outputButton.getX(), outputButton.getBottom() + 4, outputButton.getWidth(), 16, juce::Justification::centredLeft);
        }
    }

    // Neon arc underline
    g.setColour (colours::arc.withAlpha (0.6f));
    g.fillRect (24, kHeaderHeight - 2, getWidth() - 48, 1);

    // Smoked-glass bays
    for (auto r : { glassPanel, bottomPanel })
    {
        g.setColour (colours::glass);
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
        g.setColour (colours::steel);
        g.drawRoundedRectangle (r.toFloat(), 8.0f, 1.0f);
    }

    // dB scale on the graphic glass bay
    if (! processorRef.isParametricMode())
    {
        g.setColour (colours::textSecondary.withAlpha (0.7f));
        g.setFont (juce::FontOptions (10.0f));
        const auto& s0 = bandSliders[0];
        g.drawText ("+12", glassPanel.getX() + 4, s0.getY() - 6, 28, 12, juce::Justification::centredLeft);
        g.drawText ("0", glassPanel.getX() + 4, s0.getBounds().getCentreY() - 6, 28, 12, juce::Justification::centredLeft);
        g.drawText ("-12", glassPanel.getX() + 4, s0.getBottom() - 6, 28, 12, juce::Justification::centredLeft);
    }
}

void FullPanel::paintOverChildren (juce::Graphics& g)
{
    // Matching walnut border around the media deck (paint only; the deck keeps its size and hit areas).
    if (mediaDeck != nullptr && mediaDeck->isVisible())
        walnut::paintBorderAround (g, walnutDeck, mediaDeck->getBounds(), 6.0f);

    // ...and around the STEREO LEVELS bay, so the EQ and meter bays are separated by walnut too.
    if (! bottomPanel.isEmpty())
        walnut::paintBorderAround (g, walnutMeters, bottomPanel, 6.0f);
}

void FullPanel::resized()
{
    auto area = getLocalBounds().reduced (24, 0);

    auto header = area.removeFromTop (kHeaderHeight);

    // Logo sits at the left (drawn in paint). Controls sit on the right:
    //   Standalone: two rows — preset / FLAT / EQ BYPASS, then IN / OUT + OUTPUT (hint underneath).
    //   VST3: the preset row only, vertically centred (no output picker or lights).
    const int rowH = 30;
    if (audioBridge != nullptr)
    {
        auto row1 = header.withTrimmedTop (18).withHeight (rowH);
        bypassButton.setBounds (row1.removeFromRight (110));
        row1.removeFromRight (10);
        flatButton.setBounds (row1.removeFromRight (70));
        row1.removeFromRight (10);
        presetBox.setBounds (row1.removeFromRight (220));
        row1.removeFromRight (10);
        compactButton.setBounds (row1.removeFromRight (90));
        row1.removeFromRight (10);
        eqModeButton.setBounds (row1.removeFromRight (128));

        const int right = header.getRight();
        const int left = presetBox.getX();
        outputButton.setBounds (left, 58, right - left, 28);
        outLed = { left - 14 - 12 - 40, 66, 12, 12 };   // "OUT" label sits to its right
        inLed  = { outLed.getX() - 48, 66, 12, 12 };
    }
    else
    {
        auto row1 = header.withTrimmedTop ((kHeaderHeight - rowH) / 2).withHeight (rowH);
        bypassButton.setBounds (row1.removeFromRight (110));
        row1.removeFromRight (10);
        flatButton.setBounds (row1.removeFromRight (70));
        row1.removeFromRight (10);
        presetBox.setBounds (row1.removeFromRight (220));
        row1.removeFromRight (10);
        compactButton.setBounds (row1.removeFromRight (90));
        row1.removeFromRight (10);
        eqModeButton.setBounds (row1.removeFromRight (128));
    }

    if (mediaDeck != nullptr)
    {
        mediaDeck->setBounds (area.removeFromTop (mediaDeck->getPreferredHeight()));
        area.removeFromTop (12);
    }

    area.removeFromBottom (16);
    bottomPanel = area.removeFromBottom (kBottomBayHeight);
    area.removeFromBottom (12);
    glassPanel = area;

    if (parametricPanel != nullptr)
        parametricPanel->setBounds (glassPanel);

    // 32 faders
    auto faders = glassPanel.reduced (12, 14).withTrimmedLeft (24);
    auto labels = faders.removeFromBottom (18);
    const float colW = (float) faders.getWidth() / (float) kNumBands;
    for (int b = 0; b < kNumBands; ++b)
    {
        const int x0 = faders.getX() + juce::roundToInt (colW * (float) b);
        const int x1 = faders.getX() + juce::roundToInt (colW * (float) (b + 1));
        bandSliders[(size_t) b].setBounds (x0, faders.getY(), x1 - x0, faders.getHeight());
        bandLabels[(size_t) b].setBounds (x0, labels.getY(), x1 - x0, labels.getHeight());
    }

    // Bottom bay: STEREO LEVELS (left), input trim, oversized master (right)
    auto bottom = bottomPanel.reduced (12, 8);
    auto masterArea = bottom.removeFromRight (260);
    auto trimArea = bottom.removeFromRight (100);
    bottom.removeFromRight (8);
    stereoLevels.setBounds (bottom);

    trimLabel.setBounds (trimArea.removeFromTop (18));
    trimDial.setBounds (trimArea);

    auto caption = masterArea.removeFromRight (90);
    masterCaption.setBounds (caption.removeFromTop (56).withTrimmedTop (18));
    masterDial.setBounds (masterArea);
}

//==============================================================================
// Themed dialogs
//==============================================================================
namespace
{
    /** AlertWindow that holds a reference to the shared look-and-feel for as long as it is open. */
    class ThemedAlert final : public juce::AlertWindow
    {
    public:
        ThemedAlert (const juce::String& title, const juce::String& message, juce::Component* near)
            : juce::AlertWindow (title, message, juce::MessageBoxIconType::NoIcon, near)
        {
            setLookAndFeel (&lnf.get());
        }
        ~ThemedAlert() override { setLookAndFeel (nullptr); }

    private:
        juce::SharedResourcePointer<ArcBlueLookAndFeel> lnf;
    };
}

void dialogs::confirm (juce::Component* near, const juce::String& title, const juce::String& message,
                       const juce::String& okText, std::function<void()> onOk)
{
    if (testResponder)
    {
        juce::String unused;
        if (testResponder (title, unused) == 1 && onOk)
            onOk();
        return;
    }
    auto* w = new ThemedAlert (title, message, near);
    w->addButton (okText, 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([onOk] (int r) { if (r == 1 && onOk) onOk(); }), true);
}

void dialogs::askText (juce::Component* near, const juce::String& title, const juce::String& message,
                       const juce::String& initialText, const juce::String& okText,
                       std::function<juce::String (const juce::String&)> onOk)
{
    if (testResponder)
    {
        juce::String text = initialText;
        if (testResponder (title, text) == 1 && onOk)
        {
            const auto err = onOk (text);
            if (err.isNotEmpty())
            {
                juce::String unused = err;
                testResponder ("error: " + title, unused);
            }
        }
        return;
    }
    auto* w = new ThemedAlert (title, message, near);
    w->addTextEditor ("text", initialText, {});
    if (auto* ed = w->getTextEditor ("text"))
    {
        ed->setFont (juce::FontOptions (15.0f));
        ed->setSelectAllWhenFocused (true);
        ed->setInputRestrictions (60);
    }
    w->addButton (okText, 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<juce::Component> safeNear (near);
    w->enterModalState (true, juce::ModalCallbackFunction::create (
        [w, safeNear, title, message, okText, onOk] (int r)
        {
            if (r != 1 || ! onOk)
                return;
            const auto text = w->getTextEditorContents ("text");
            const auto err = onOk (text);
            if (err.isNotEmpty())
                juce::MessageManager::callAsync ([safeNear, title, err, message, text, okText, onOk]
                {
                    askText (safeNear.getComponent(), title, err + "\n\n" + message, text, okText, onOk);
                });
        }), true);
}

void dialogs::inform (juce::Component* near, const juce::String& title, const juce::String& message)
{
    if (testResponder)
    {
        juce::String unused;
        testResponder (title, unused);
        return;
    }
    auto* w = new ThemedAlert (title, message, near);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->enterModalState (true, nullptr, true);
}

//==============================================================================
// PresetSelector
//==============================================================================
PresetSelector::PresetSelector (ArcBlueEQ32AudioProcessor& p) : processor (p)
{
    setTextWhenNothingSelected ("Select preset...");
    setTextWhenNoChoicesAvailable ("No presets");
    onChange = [this]
    {
        const int id = getSelectedId();
        if (id > 0 && id < saveId)
            processor.applyPreset (id - 1);
    };
    processor.presetListChanged.addChangeListener (this);
    rebuildItems();
}

PresetSelector::~PresetSelector()
{
    processor.presetListChanged.removeChangeListener (this);
}

void PresetSelector::changeListenerCallback (juce::ChangeBroadcaster*)
{
    rebuildItems();
}

void PresetSelector::rebuildItems()
{
    clear (juce::dontSendNotification);
    shownNames.clear();
    const auto& ps = processor.getPresets();
    for (size_t i = 0; i < ps.size(); ++i)
    {
        addItem (ps[i].name, (int) i + 1);
        shownNames.add (ps[i].name);
    }
    setSelectedId (processor.getCurrentPresetIndex() + 1, juce::dontSendNotification);
}

void PresetSelector::refreshFromProcessor()
{
    const auto& ps = processor.getPresets();
    bool same = (int) ps.size() == shownNames.size();
    for (size_t i = 0; same && i < ps.size(); ++i)
        same = ps[i].name == shownNames[(int) i];
    if (! same)
    {
        rebuildItems();
        return;
    }
    const int want = processor.getCurrentPresetIndex() + 1;
    if (getSelectedId() != want && ! isPopupActive())
        setSelectedId (want, juce::dontSendNotification);
}

void PresetSelector::showPopup()
{
    refreshFromProcessor();
    const auto& ps = processor.getPresets();
    const int cur = processor.getCurrentPresetIndex();
    const bool valid = juce::isPositiveAndBelow (cur, (int) ps.size());
    const auto curName = valid ? ps[(size_t) cur].name : juce::String();

    juce::PopupMenu m;
    m.setLookAndFeel (&getLookAndFeel());
    m.addSectionHeader ("Factory presets");
    bool anyUser = false;
    for (size_t i = 0; i < ps.size(); ++i)
    {
        if (ps[i].isUser()) { anyUser = true; continue; }
        m.addItem ((int) i + 1, ps[i].name + (ps[i].userEdited ? "   (your version)" : ""), true, (int) i == cur);
    }
    if (anyUser)
    {
        m.addSectionHeader ("My presets");
        for (size_t i = 0; i < ps.size(); ++i)
            if (ps[i].isUser())
                m.addItem ((int) i + 1, ps[i].name, true, (int) i == cur);
    }

    m.addSeparator();
    const bool isFactory = valid && ps[(size_t) cur].isFactory();
    m.addItem (saveId, valid ? "Save changes to \"" + curName + "\"" : juce::String ("Save changes  (pick a preset first)"), valid);
    m.addItem (saveAsId, "Save as new preset...");
    m.addItem (renameId, valid ? "Rename \"" + curName + "\"..." : juce::String ("Rename..."), valid);
    m.addItem (deleteId, valid && ! isFactory ? "Delete \"" + curName + "\"..." : juce::String ("Delete...  (only presets you made)"),
               valid && ! isFactory);
    m.addItem (resetId, isFactory ? "Reset \"" + curName + "\" to factory" : juce::String ("Reset to factory"),
               isFactory && ps[(size_t) cur].userEdited);
    m.addItem (resetAllId, "Reset all presets to factory...", processor.hasFactoryOverrides());

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                                               .withMinimumWidth (juce::jmax (getWidth(), 300))
                                               .withMaximumNumColumns (1)
                                               .withStandardItemHeight (26),
                     [safe = juce::Component::SafePointer<PresetSelector> (this)] (int r)
                     {
                         if (safe == nullptr)
                             return;
                         safe->hidePopup();
                         if (r <= 0)
                             return;
                         if (r >= saveId)
                             safe->performAction (r);
                         else
                         {
                             // Re-picking the current preset reloads it (undoes fader tweaks).
                             safe->processor.applyPreset (r - 1);
                             safe->setSelectedId (r, juce::dontSendNotification);
                         }
                     });
}

void PresetSelector::performAction (int actionId)
{
    const auto& ps = processor.getPresets();
    const int cur = processor.getCurrentPresetIndex();
    const bool valid = juce::isPositiveAndBelow (cur, (int) ps.size());
    const auto curName = valid ? ps[(size_t) cur].name : juce::String();
    const bool isFactory = valid && ps[(size_t) cur].isFactory();
    juce::Component::SafePointer<PresetSelector> safe (this);
    auto* top = this;

    switch (actionId)
    {
        case saveId:
            if (! valid) return;
            dialogs::confirm (top, "Save preset",
                              "Save your current settings (all 32 bands, input trim, master" + juce::String (processor.onQueryDeckVolume ? " and deck volume" : "")
                                  + ") into \"" + curName + "\"?\n\n"
                                  + (isFactory ? "You can bring back the factory version any time with Reset."
                                               : "This replaces what was saved in it."),
                              "Save", [safe, cur]
                              {
                                  if (safe == nullptr) return;
                                  if (! safe->processor.saveCurrentToPreset (cur))
                                      dialogs::inform (safe, "Save preset", "The preset file could not be written.");
                                  safe->rebuildItems();
                              });
            break;

        case saveAsId:
        {
            juce::String suggestion = valid ? curName + " (mine)" : juce::String ("My preset");
            for (int n = 2; processor.isPresetNameTaken (suggestion); ++n)
                suggestion = (valid ? curName + " (mine " : juce::String ("My preset (")) + juce::String (n) + ")";
            dialogs::askText (top, "Save as new preset", "Name for the new preset (it goes under My presets):",
                              suggestion, "Save", [safe] (const juce::String& text) -> juce::String
                              {
                                  if (safe == nullptr) return {};
                                  const auto name = text.trim();
                                  if (name.isEmpty()) return "Please type a name.";
                                  if (safe->processor.isPresetNameTaken (name)) return "\"" + name + "\" is already used. Pick another name.";
                                  if (safe->processor.saveCurrentAsNewPreset (name) < 0) return "The preset file could not be written.";
                                  safe->rebuildItems();
                                  return {};
                              });
            break;
        }

        case renameId:
            if (! valid) return;
            dialogs::askText (top, "Rename preset",
                              isFactory ? "New name for \"" + curName + "\" (Reset brings the factory name back):"
                                        : "New name for \"" + curName + "\":",
                              curName, "Rename", [safe, cur] (const juce::String& text) -> juce::String
                              {
                                  if (safe == nullptr) return {};
                                  const auto name = text.trim();
                                  if (name.isEmpty()) return "Please type a name.";
                                  if (safe->processor.isPresetNameTaken (name, cur)) return "\"" + name + "\" is already used. Pick another name.";
                                  if (! safe->processor.renamePreset (cur, name)) return "The preset could not be renamed.";
                                  safe->rebuildItems();
                                  return {};
                              });
            break;

        case deleteId:
            if (! valid || isFactory) return;
            dialogs::confirm (top, "Delete preset", "Delete \"" + curName + "\"? This can't be undone.\n\nThe sound you hear now doesn't change.",
                              "Delete", [safe, cur]
                              {
                                  if (safe == nullptr) return;
                                  safe->processor.deletePreset (cur);
                                  safe->rebuildItems();
                              });
            break;

        case resetId:
            if (! isFactory) return;
            dialogs::confirm (top, "Reset preset", "Put \"" + curName + "\" back to its factory settings" + juce::String (ps[(size_t) cur].name != ps[(size_t) cur].factoryId ? " and name (\"" + ps[(size_t) cur].factoryId + "\")" : juce::String()) + "?\n\nYour saved version of it will be removed.",
                              "Reset", [safe, cur]
                              {
                                  if (safe == nullptr) return;
                                  safe->processor.resetPresetToFactory (cur);
                                  safe->rebuildItems();
                              });
            break;

        case resetAllId:
            dialogs::confirm (top, "Reset all presets",
                              "Put every factory preset back to its factory settings and name?\n\nPresets you made yourself (My presets) are kept.",
                              "Reset all", [safe]
                              {
                                  if (safe == nullptr) return;
                                  safe->processor.resetAllPresetsToFactory();
                                  safe->rebuildItems();
                              });
            break;

        default:
            break;
    }
}

//==============================================================================
// Compact strip
//==============================================================================
void MiniMeters::pullLevels (float dt)
{
    const auto toDb = [] (float lin) { return lin > 1.0e-8f ? juce::Decibels::gainToDecibels (lin) : -100.0f; };
    const float l = toDb (processor.meterPeakL.exchange (0.0f, std::memory_order_relaxed));
    const float r = toDb (processor.meterPeakR.exchange (0.0f, std::memory_order_relaxed));
    dbL = l > dbL ? l : dbL - 30.0f * dt;
    dbR = r > dbR ? r : dbR - 30.0f * dt;
    lamp = processor.limiterLamp.load (std::memory_order_relaxed);
}

void MiniMeters::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    auto lampArea = area.removeFromRight (34.0f);
    const float rowH = area.getHeight() / 2.0f;
    for (int ch = 0; ch < 2; ++ch)
    {
        auto row = area.withY (area.getY() + rowH * (float) ch).withHeight (rowH).reduced (0.0f, 5.0f);
        g.setColour (colours::chrome);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (ch == 0 ? "L" : "R", row.removeFromLeft (16.0f), juce::Justification::centredLeft);
        g.setColour (colours::glass);
        g.fillRoundedRectangle (row, 3.0f);
        g.setColour (colours::steel);
        g.drawRoundedRectangle (row, 3.0f, 1.0f);
        const float db = ch == 0 ? dbL : dbR;
        const float t = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        if (t > 0.0f)
        {
            juce::ColourGradient grad (colours::meterAmber, row.getX(), 0.0f, colours::meterRed, row.getRight(), 0.0f, false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (row.reduced (2.0f).withWidth ((row.getWidth() - 4.0f) * t), 2.0f);
        }
    }
    const auto c = lampArea.getCentre();
    const auto lampC = lamp == 2 ? colours::meterRed : lamp == 1 ? colours::meterAmber : colours::steel;
    g.setColour (colours::glass);
    g.fillEllipse (c.x - 8.0f, c.y - 14.0f, 16.0f, 16.0f);
    g.setColour (lampC);
    g.drawEllipse (c.x - 8.0f, c.y - 14.0f, 16.0f, 16.0f, 1.5f);
    if (lamp > 0)
        g.fillEllipse (c.x - 5.0f, c.y - 11.0f, 10.0f, 10.0f);
    g.setColour (colours::textSecondary);
    g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
    g.drawText ("LIMIT", juce::Rectangle<float> (lampArea.getX() - 4.0f, c.y + 4.0f, lampArea.getWidth() + 8.0f, 12.0f), juce::Justification::centred);
}

class CompactPanel::TransportButton final : public juce::Button
{
public:
    enum class Icon { prev, play, pause, stop, next };
    TransportButton (const juce::String& name, Icon i, bool big) : juce::Button (name), icon (i), isBig (big) {}
    void setIcon (Icon i) { if (icon != i) { icon = i; repaint(); } }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const float alpha = isEnabled() ? 1.0f : 0.35f;
        auto b = getLocalBounds().toFloat().reduced (2.0f);
        const float d = juce::jmin (b.getWidth(), b.getHeight());
        b = b.withSizeKeepingCentre (d, d);
        if (isBig)
        {
            g.setColour (colours::arc.withAlpha (0.18f * alpha));
            g.fillEllipse (b);
            b = b.reduced (3.0f);
        }
        g.setColour ((down ? colours::steel : colours::glass).withAlpha (alpha));
        g.fillEllipse (b);
        g.setColour (colours::arc.withAlpha ((over ? 1.0f : (isBig ? 0.9f : 0.55f)) * alpha));
        g.drawEllipse (b, isBig ? 2.0f : 1.3f);

        const auto c = b.getCentre();
        const float s = d * 0.2f;
        g.setColour ((isBig || over ? colours::arc : colours::chrome).withAlpha (alpha));
        juce::Path p;
        switch (icon)
        {
            case Icon::play:  p.addTriangle (c.x - s * 0.7f, c.y - s, c.x - s * 0.7f, c.y + s, c.x + s, c.y); break;
            case Icon::pause: p.addRectangle (c.x - s * 0.8f, c.y - s, s * 0.55f, s * 2.0f);
                              p.addRectangle (c.x + s * 0.25f, c.y - s, s * 0.55f, s * 2.0f); break;
            case Icon::stop:  p.addRectangle (c.x - s * 0.8f, c.y - s * 0.8f, s * 1.6f, s * 1.6f); break;
            case Icon::prev:  p.addRectangle (c.x - s, c.y - s, s * 0.35f, s * 2.0f);
                              p.addTriangle (c.x + s * 0.9f, c.y - s, c.x + s * 0.9f, c.y + s, c.x - s * 0.55f, c.y); break;
            case Icon::next:  p.addRectangle (c.x + s * 0.65f, c.y - s, s * 0.35f, s * 2.0f);
                              p.addTriangle (c.x - s * 0.9f, c.y - s, c.x - s * 0.9f, c.y + s, c.x + s * 0.55f, c.y); break;
        }
        g.fillPath (p);
    }

private:
    Icon icon;
    bool isBig;
};

CompactPanel::CompactPanel (ArcBlueEQ32AudioProcessor& p, FullPanel& f)
    : presetBox (p), processorRef (p), full (f), meters (p)
{
    using TB = TransportButton;
    prevButton = std::make_unique<TB> ("compact prev", TB::Icon::prev, false);
    playButton = std::make_unique<TB> ("compact play", TB::Icon::play, true);
    stopButton = std::make_unique<TB> ("compact stop", TB::Icon::stop, false);
    nextButton = std::make_unique<TB> ("compact next", TB::Icon::next, false);
    const auto send = [this] (MediaDeckComponent::Transport t) { if (auto* d = full.getMediaDeck()) d->transport (t); };
    prevButton->onClick = [send] { send (MediaDeckComponent::Transport::previous); };
    playButton->onClick = [send] { send (MediaDeckComponent::Transport::playPause); };
    stopButton->onClick = [send] { send (MediaDeckComponent::Transport::stop); };
    nextButton->onClick = [send] { send (MediaDeckComponent::Transport::next); };
    prevButton->setTooltip ("Previous");
    playButton->setTooltip ("Play / pause the media deck");
    stopButton->setTooltip ("Stop");
    nextButton->setTooltip ("Next");
    const bool hasDeck = full.getMediaDeck() != nullptr;
    for (auto* b : { prevButton.get(), playButton.get(), stopButton.get(), nextButton.get() })
        addChildComponent (b), b->setVisible (hasDeck);

    presetBox.setTooltip ("Pick a preset (the same menu saves, renames and resets presets)");
    addAndMakeVisible (presetBox);

    fullButton.setTooltip ("Back to the full-size window");
    fullButton.onClick = [this] { if (onFullClicked) onFullClicked(); };
    addAndMakeVisible (fullButton);

    masterDial.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    masterDial.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    masterDial.setDoubleClickReturnValue (true, 100.0);
    masterDial.setTooltip ("Master volume. 100% = 0 dB, 200% = +6 dB. Double-click resets to 100%.");
    addAndMakeVisible (masterDial);
    masterAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processorRef.apvts, ids::masterVolume, masterDial);

    addAndMakeVisible (meters);

    logoSource = juce::ImageFileFormat::loadFrom (BinaryData::logo_png, (size_t) BinaryData::logo_pngSize)
                     .convertedToFormat (juce::Image::ARGB);
    setSize (kWidth, kHeight);
    startTimerHz (30);
}

CompactPanel::~CompactPanel()
{
    stopTimer();
}

void CompactPanel::visibilityChanged()
{
    if (isVisible())
        presetBox.refreshFromProcessor();
}

void CompactPanel::resized()
{
    logoArea = { 12, 8, 200, 51 };
    fullButton.setBounds (kWidth - 12 - 108, 16, 108, 30);
    presetBox.setBounds (12, 64, kWidth - 24, 30);

    const bool hasDeck = full.getMediaDeck() != nullptr;
    masterDial.setBounds (kWidth - 12 - 118, 80, 118, 116);
    if (hasDeck)
    {
        textArea = { 12, 100, kWidth - 12 - 130 - 12, 18 };
        prevButton->setBounds (12, 124, 34, 34);
        playButton->setBounds (50, 120, 42, 42);
        stopButton->setBounds (96, 124, 34, 34);
        nextButton->setBounds (134, 124, 34, 34);
        meters.setBounds (178, 118, kWidth - 130 - 178 - 4, 62);
    }
    else
    {
        textArea = {};
        meters.setBounds (12, 112, kWidth - 130 - 12 - 4, 66);
    }
}

void CompactPanel::paint (juce::Graphics& g)
{
    ArcBlueLookAndFeel::fillGlossyPanel (g, getLocalBounds().toFloat().reduced (0.5f), 10.0f, true);

    if (logoSource.isValid())
    {
        const float scale = juce::jmax (1.0f, std::round ((float) g.getInternalContext().getPhysicalPixelScaleFactor() * 4.0f) / 4.0f);
        if (! logoScaled.isValid() || scale != logoScale)
        {
            logoScaled = areaResample (logoSource, juce::roundToInt ((float) logoArea.getWidth() * scale), juce::roundToInt ((float) logoArea.getHeight() * scale));
            logoScale = scale;
        }
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (logoScaled, logoArea.toFloat());
    }

    if (! textArea.isEmpty())
    {
        g.setFont (juce::FontOptions (12.5f));
        g.setColour (colours::chrome);
        auto t = textArea;
        if (timeText.isNotEmpty())
        {
            g.setColour (colours::arc);
            g.drawText (timeText, t.removeFromRight (96), juce::Justification::centredRight);
            g.setColour (colours::chrome);
        }
        g.drawFittedText (nowPlaying.isNotEmpty() ? nowPlaying : juce::String ("Media deck"), t, juce::Justification::centredLeft, 1);
    }

    // Thin walnut trim.
    walnut::paintWindowFrame (g, walnutFrame, getLocalBounds(), 4.0f, 4.0f, 4.0f);
}

void CompactPanel::timerCallback()
{
    presetBox.refreshFromProcessor();
    if (! isShowing())
        return;

    meters.pullLevels (1.0f / 30.0f);
    meters.repaint();

    if (auto* d = full.getMediaDeck())
    {
        playButton->setIcon (d->isPlaying() ? TransportButton::Icon::pause : TransportButton::Icon::play);
        stopButton->setEnabled (d->hasMedia());
        const auto np = d->getNowPlayingText(), tt = d->getTimeText();
        if (np != nowPlaying || tt != timeText)
        {
            nowPlaying = np;
            timeText = tt;
            repaint (textArea);
        }
    }
}

//==============================================================================
// Editor: hosts the panels and scales them to the window
//==============================================================================
ArcBlueEQ32AudioProcessorEditor::ArcBlueEQ32AudioProcessorEditor (ArcBlueEQ32AudioProcessor& p)
    : AudioProcessorEditor (&p), processorRef (p), full (p), compactPanel (p, full)
{
    setLookAndFeel (&lookAndFeel.get());
    addAndMakeVisible (full);
    addChildComponent (compactPanel);

    full.onDesignSizeChanged = [this]
    {
        if (compact)
            return;
        updateConstrainer();
        applySizeForScale (currentScale);
        if (onViewChanged)
            onViewChanged();
    };
    full.onCompactClicked = [this] { setCompact (true); };
    compactPanel.onFullClicked = [this] { setCompact (false); };

    setResizable (true, true);   // after the panels so the neon corner grip sits on top

    compact = processorRef.uiCompact.load();
    full.setVisible (! compact);
    compactPanel.setVisible (compact);
    currentScale = compact ? juce::jlimit (kMinScaleCompact, kMaxScaleCompact, processorRef.uiScaleCompact.load())
                           : juce::jlimit (kMinScaleFull, kMaxScaleFull, processorRef.uiScaleFull.load());
    applyingSize = true;
    updateConstrainer();
    applyingSize = false;
    applySizeForScale (currentScale);
}

ArcBlueEQ32AudioProcessorEditor::~ArcBlueEQ32AudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

juce::Point<int> ArcBlueEQ32AudioProcessorEditor::designSize() const
{
    return compact ? juce::Point<int> (CompactPanel::kWidth, CompactPanel::kHeight)
                   : juce::Point<int> (kEditorWidth, full.designHeight());
}

void ArcBlueEQ32AudioProcessorEditor::updateConstrainer()
{
    const auto d = designSize();
    const float lo = compact ? kMinScaleCompact : kMinScaleFull;
    const float hi = compact ? kMaxScaleCompact : kMaxScaleFull;
    const juce::ScopedValueSetter<bool> svs (applyingSize, true);
    setResizeLimits (juce::roundToInt ((float) d.x * lo), juce::roundToInt ((float) d.y * lo),
                     juce::roundToInt ((float) d.x * hi), juce::roundToInt ((float) d.y * hi));
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) d.x / (double) d.y);
}

void ArcBlueEQ32AudioProcessorEditor::applySizeForScale (float s)
{
    const auto d = designSize();
    const juce::ScopedValueSetter<bool> svs (applyingSize, true);
    currentScale = s;
    setSize (juce::roundToInt ((float) d.x * s), juce::roundToInt ((float) d.y * s));
    resized();
}

float ArcBlueEQ32AudioProcessorEditor::scaleToFit (juce::Rectangle<int> area) const
{
    const auto d = designSize();
    const float s = juce::jmin ((float) area.getWidth() / (float) d.x, (float) area.getHeight() / (float) d.y);
    return compact ? juce::jlimit (kMinScaleCompact, kMaxScaleCompact, s)
                   : juce::jlimit (kMinScaleFull, kMaxScaleFull, s);
}

void ArcBlueEQ32AudioProcessorEditor::setScale (float s)
{
    s = compact ? juce::jlimit (kMinScaleCompact, kMaxScaleCompact, s) : juce::jlimit (kMinScaleFull, kMaxScaleFull, s);
    (compact ? processorRef.uiScaleCompact : processorRef.uiScaleFull).store (s);
    applySizeForScale (s);
}

void ArcBlueEQ32AudioProcessorEditor::setCompact (bool shouldBeCompact)
{
    if (compact == shouldBeCompact)
        return;
    {
        const juce::ScopedValueSetter<bool> svs (applyingSize, true);
        compact = shouldBeCompact;
        processorRef.uiCompact.store (compact);
        full.setVisible (! compact);
        compactPanel.setVisible (compact);
        updateConstrainer();
    }
    applySizeForScale (compact ? juce::jlimit (kMinScaleCompact, kMaxScaleCompact, processorRef.uiScaleCompact.load())
                               : juce::jlimit (kMinScaleFull, kMaxScaleFull, processorRef.uiScaleFull.load()));
    if (onViewChanged)
        onViewChanged();
}

void ArcBlueEQ32AudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (compact ? juce::Colour (0xFF07080B) : colours::chassis.darker (0.25f));
}

void ArcBlueEQ32AudioProcessorEditor::resized()
{
    const auto d = designSize();
    if (getWidth() <= 0 || getHeight() <= 0)
        return;
    float s = juce::jmin ((float) getWidth() / (float) d.x, (float) getHeight() / (float) d.y);
    s = juce::jmax (0.05f, s);
    if (! applyingSize)
    {
        currentScale = s;
        (compact ? processorRef.uiScaleCompact : processorRef.uiScaleFull)
            .store (compact ? juce::jlimit (kMinScaleCompact, kMaxScaleCompact, s) : juce::jlimit (kMinScaleFull, kMaxScaleFull, s));
    }

    juce::Component& panel = compact ? static_cast<juce::Component&> (compactPanel) : static_cast<juce::Component&> (full);
    panel.setBounds (0, 0, d.x, d.y);
    const float tx = ((float) getWidth() - (float) d.x * s) * 0.5f;
    const float ty = ((float) getHeight() - (float) d.y * s) * 0.5f;
    panel.setTransform (juce::AffineTransform::scale (s).translated (tx, ty));
}

} // namespace arcblue
