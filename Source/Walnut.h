#pragma once
// High-gloss dark walnut veneer trim, drawn procedurally (no image files): dark walnut grain + a gloss highlight.
// Used for the frame around the window and the border around the media deck. Paint-only: it never takes mouse clicks.
#include <juce_graphics/juce_graphics.h>
#include <cmath>

namespace arcblue::walnut
{
    inline constexpr int texW = 512, texH = 256;

    inline float hash01 (int x, int y) noexcept
    {
        std::uint32_t h = (std::uint32_t) x * 374761393u + (std::uint32_t) y * 668265263u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return (float) ((h ^ (h >> 16)) & 0xffffu) / 65535.0f;
    }

    /** Grain runs along x (horizontal) or along y (vertical). Seamlessly tiles. Built once. */
    inline const juce::Image& texture (bool vertical)
    {
        static const juce::Image horiz = []
        {
            juce::Image img (juce::Image::RGB, texW, texH, false);
            constexpr float tau = juce::MathConstants<float>::twoPi;
            const juce::Colour deep (0xff260f06), mid (0xff5c2c14), warm (0xff93502a);
            for (int y = 0; y < texH; ++y)
                for (int x = 0; x < texW; ++x)
                {
                    const float fx = (float) x / texW, fy = (float) y / texH;
                    const float a = std::sin (tau * (23.0f * fy + 0.9f * std::sin (tau * 2.0f * fx)));
                    const float b = std::sin (tau * (57.0f * fy + 0.6f * std::sin (tau * 3.0f * fx + 1.0f)));
                    const float c = std::sin (tau * (11.0f * fy + 0.35f * std::sin (tau * 1.0f * fx + 2.0f)));
                    float grain = 0.5f + 0.5f * (0.5f * a + 0.3f * b + 0.2f * c);
                    grain = grain * grain * (3.0f - 2.0f * grain);                       // contrast
                    const float pores = hash01 (x / 3, y) * 0.18f;                      // fine open-grain flecks
                    auto col = deep.interpolatedWith (mid, juce::jlimit (0.0f, 1.0f, grain * 1.1f))
                                   .interpolatedWith (warm, juce::jlimit (0.0f, 1.0f, (grain - 0.72f) * 2.2f));
                    img.setPixelAt (x, y, col.darker (pores));
                }
            return img;
        }();
        static const juce::Image vert = []
        {
            juce::Image img (juce::Image::RGB, texH, texW, false);
            for (int y = 0; y < texH; ++y)
                for (int x = 0; x < texW; ++x)
                    img.setPixelAt (y, x, horiz.getPixelAt (x, y));
            return img;
        }();
        return vertical ? vert : horiz;
    }

    /** Fills the ring between `outer` and `inner` with glossy walnut. Sides use vertical grain, top/bottom horizontal. */
    inline void paintRing (juce::Graphics& g, juce::Rectangle<float> outer, juce::Rectangle<float> inner,
                           float outerCorner, float innerCorner)
    {
        if (outer.isEmpty() || inner.isEmpty())
            return;
        juce::Path ring;
        ring.addRoundedRectangle (outer, outerCorner);
        ring.addRoundedRectangle (inner, innerCorner);
        ring.setUsingNonZeroWinding (false);

        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (ring);

        auto fillRegion = [&] (juce::Rectangle<float> r, bool vertical)
        {
            juce::Graphics::ScopedSaveState s2 (g);
            g.reduceClipRegion (r.getSmallestIntegerContainer());
            g.setFillType (juce::FillType (texture (vertical), juce::AffineTransform::translation (outer.getX(), outer.getY())));
            g.fillRect (r);
        };
        fillRegion (outer.withBottom (inner.getY()), false);                                           // top
        fillRegion (outer.withTop (inner.getBottom()), false);                                         // bottom
        fillRegion ({ outer.getX(), inner.getY(), inner.getX() - outer.getX(), inner.getHeight() }, true);              // left
        fillRegion ({ inner.getRight(), inner.getY(), outer.getRight() - inner.getRight(), inner.getHeight() }, true);   // right

        // Gloss: the same lacquer profile on every rail, measured from the rail's outer edge inwards, so all four
        // sides (and the deck border) read as the same dark glossy walnut. No light source from one side.
        auto glossAcross = [&g] (juce::Rectangle<float> r, juce::Point<float> outerEdge, juce::Point<float> innerEdge)
        {
            juce::ColourGradient cg (juce::Colours::black.withAlpha (0.30f), outerEdge, juce::Colours::black.withAlpha (0.22f), innerEdge, false);
            cg.addColour (0.18, juce::Colours::black.withAlpha (0.0f));
            cg.addColour (0.38, juce::Colours::white.withAlpha (0.13f));    // thin even lacquer highlight
            cg.addColour (0.55, juce::Colours::white.withAlpha (0.0f));
            cg.addColour (0.85, juce::Colours::black.withAlpha (0.08f));
            g.setGradientFill (cg);
            g.fillRect (r);
        };
        const auto top = outer.withBottom (inner.getY()), bottom = outer.withTop (inner.getBottom());
        const auto left = outer.withRight (inner.getX()), right = outer.withLeft (inner.getRight());
        glossAcross (top,    { 0.0f, top.getY() },       { 0.0f, top.getBottom() });
        glossAcross (bottom, { 0.0f, bottom.getBottom() }, { 0.0f, bottom.getY() });
        glossAcross (left,   { left.getX(), 0.0f },      { left.getRight(), 0.0f });
        glossAcross (right,  { right.getRight(), 0.0f }, { right.getX(), 0.0f });
    }

    /** Thin metal bevel lines hugging the ring (silver outside, dark + faint silver inside), like the mockup. */
    inline void paintBevel (juce::Graphics& g, juce::Rectangle<float> outer, juce::Rectangle<float> inner,
                            float outerCorner, float innerCorner)
    {
        g.setColour (juce::Colour (0xffc9ced6).withAlpha (0.55f));
        g.drawRoundedRectangle (outer.reduced (0.5f), outerCorner, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.75f));
        g.drawRoundedRectangle (inner.expanded (0.5f), innerCorner + 0.5f, 1.0f);
        g.setColour (juce::Colour (0xffb8bec8).withAlpha (0.35f));
        g.drawRoundedRectangle (inner.expanded (1.5f), innerCorner + 1.5f, 1.0f);
    }

    /** A trim rendered once into a transparent image (at the display's pixel density) and re-blitted on repaint,
        so frequent repaints of the panel stay cheap. Re-rendered only when the size or display scale changes. */
    struct Cache
    {
        juce::Image image;
        juce::Rectangle<int> area;
        float scale = 0.0f;
    };

    inline float pixelScale (juce::Graphics& g)
    {
        return juce::jmax (1.0f, std::round ((float) g.getInternalContext().getPhysicalPixelScaleFactor() * 4.0f) / 4.0f);
    }

    template <typename RenderFn>
    inline void drawCached (juce::Graphics& g, Cache& c, juce::Rectangle<int> area, const juce::Array<juce::Rectangle<int>>& strips, RenderFn render)
    {
        const float scale = pixelScale (g);
        if (! c.image.isValid() || c.area != area || c.scale != scale)
        {
            c.image = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt ((float) area.getWidth() * scale)),
                                   juce::jmax (1, juce::roundToInt ((float) area.getHeight() * scale)), true);
            juce::Graphics ig (c.image);
            ig.addTransform (juce::AffineTransform::scale (scale).translated (0.0f, 0.0f));
            render (ig);
            c.area = area;
            c.scale = scale;
        }
        for (auto strip : strips)
        {
            juce::Graphics::ScopedSaveState ss (g);
            if (g.reduceClipRegion (strip))
                g.drawImage (c.image, area.toFloat());
        }
    }

    /** Frame around a whole panel (window trim): thick sides, thin top, medium bottom. Drawn at the panel's local (0,0). */
    inline void paintWindowFrame (juce::Graphics& g, Cache& cache, juce::Rectangle<int> bounds,
                                  float side, float top, float bottom)
    {
        const int s = (int) std::ceil (side), t = (int) std::ceil (top), b = (int) std::ceil (bottom);
        const juce::Array<juce::Rectangle<int>> strips {
            bounds.withHeight (t), bounds.withTrimmedTop (bounds.getHeight() - b),
            bounds.withTrimmedTop (t).withTrimmedBottom (b).withWidth (s),
            bounds.withTrimmedTop (t).withTrimmedBottom (b).withTrimmedLeft (bounds.getWidth() - s) };
        drawCached (g, cache, bounds, strips, [&] (juce::Graphics& ig)
        {
            const auto outer = bounds.toFloat().withZeroOrigin();
            const auto inner = juce::Rectangle<float> (side, top, outer.getWidth() - 2.0f * side, outer.getHeight() - top - bottom);
            paintRing (ig, outer, inner, 5.0f, 9.0f);
            paintBevel (ig, outer, inner, 5.0f, 9.0f);
        });
    }

    /** Border hugging a rectangle (media deck): wood sits `thickness` wide, centred on the rectangle's edge. */
    inline void paintBorderAround (juce::Graphics& g, Cache& cache, juce::Rectangle<int> r, float thickness)
    {
        const int pad = (int) std::ceil (thickness * 0.5f) + 1;
        const auto area = r.expanded (pad);
        const int w = pad * 2 + 2;
        const juce::Array<juce::Rectangle<int>> strips {
            area.withHeight (w), area.withTrimmedTop (area.getHeight() - w),
            area.withTrimmedTop (w).withTrimmedBottom (w).withWidth (w),
            area.withTrimmedTop (w).withTrimmedBottom (w).withTrimmedLeft (area.getWidth() - w) };
        drawCached (g, cache, area, strips, [&] (juce::Graphics& ig)
        {
            const auto local = r.toFloat().withPosition ((float) pad, (float) pad);
            const auto outer = local.expanded (thickness * 0.5f), inner = local.reduced (thickness * 0.5f);
            paintRing (ig, outer, inner, 11.0f, 8.0f);
            paintBevel (ig, outer, inner, 11.0f, 8.0f);
        });
    }
}
