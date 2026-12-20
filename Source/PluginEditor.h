#pragma once

#include "Walnut.h"
#include "AudioBridge.h"
#include "MediaDeckApi.h"
#include "PluginProcessor.h"
#include "ParametricPanel.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace arcblue
{
namespace colours
{
    inline const juce::Colour chassis { 0xFF121418 };    // brushed dark gunmetal
    inline const juce::Colour glass { 0xFF0A0C10 };      // smoked black glass
    inline const juce::Colour arc { 0xFF00B4FF };        // neon-blue arc
    inline const juce::Colour meterAmber { 0xFFFFB000 };
    inline const juce::Colour meterRed { 0xFFFF2A2A };
    inline const juce::Colour chrome { 0xFFE8EEF5 };
    inline const juce::Colour steel { 0xFF2A303C };
    inline const juce::Colour faderCap { 0xFF07080A };
    inline const juce::Colour textSecondary { 0xFF9AA6B8 };
}

inline constexpr int kEditorWidth = 1200;
inline constexpr int kHeaderHeight = 112;        // wide one-line Tejas logo + controls (was 204 with the stacked logo)
inline constexpr int kEditorBaseHeight = 596 + (kHeaderHeight - 70);   // 520 + (226 - 150) for the taller STEREO LEVELS bay, + header delta
inline constexpr int kBottomBayHeight = 226;

class ArcBlueLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    ArcBlueLookAndFeel();

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider&) override;

    // Glossy black + neon blue menus, dropdowns, dialogs and window chrome (no default gray anywhere).
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area,
                            bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                            const juce::String& text, const juce::String& shortcutKeyText,
                            const juce::Drawable* icon, const juce::Colour* textColour) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;
    juce::Font getPopupMenuFont() override;
    int getPopupMenuBorderSize() override { return 3; }
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                    int& idealWidth, int& idealHeight) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool isMouseOverButton, bool isButtonDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    void drawAlertBox (juce::Graphics&, juce::AlertWindow&, const juce::Rectangle<int>& textArea, juce::TextLayout&) override;
    juce::Font getAlertWindowTitleFont() override;
    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowFont() override;

    void drawDocumentWindowTitleBar (juce::DocumentWindow&, juce::Graphics&, int w, int h,
                                     int titleSpaceX, int titleSpaceW, const juce::Image* icon, bool drawTitleTextOnLeft) override;
    juce::Button* createDocumentWindowButton (int buttonType) override;
    void drawResizableWindowBorder (juce::Graphics&, int w, int h, const juce::BorderSize<int>&, juce::ResizableWindow&) override;
    void drawCornerResizer (juce::Graphics&, int w, int h, bool isMouseOver, bool isMouseDragging) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isScrollbarVertical,
                        int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown) override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;

    /** Shared glossy smoked-glass panel fill (used by menus, dialogs and the compact strip). */
    static void fillGlossyPanel (juce::Graphics&, juce::Rectangle<float>, float cornerSize, bool withNeonEdge);
};

//==============================================================================
/** Themed (glossy black / neon) message boxes. All are asynchronous and keep the look-and-feel alive. */
namespace dialogs
{
    /** OK / Cancel. `onOk` runs only when the user confirms. */
    void confirm (juce::Component* near, const juce::String& title, const juce::String& message,
                  const juce::String& okText, std::function<void()> onOk);

    /** Single text field. `onOk` returns an error message to show (dialog re-opens) or {} when accepted. */
    void askText (juce::Component* near, const juce::String& title, const juce::String& message,
                  const juce::String& initialText, const juce::String& okText,
                  std::function<juce::String (const juce::String&)> onOk);

    /** Just an OK button. */
    void inform (juce::Component* near, const juce::String& title, const juce::String& message);

    /** Headless tests: when set, dialogs are not shown; this answers them instead
        (return 1 = OK / 0 = Cancel; `text` holds the text field and may be changed). */
    using TestResponder = std::function<int (const juce::String& title, juce::String& text)>;
    inline TestResponder testResponder;
}

//==============================================================================
/** Preset dropdown: factory + user presets, plus Save / Save as / Rename / Delete / Reset in the same menu. */
class PresetSelector final : public juce::ComboBox,
                             private juce::ChangeListener
{
public:
    explicit PresetSelector (ArcBlueEQ32AudioProcessor&);
    ~PresetSelector() override;

    void showPopup() override;

    /** Re-read the processor's list / selection (cheap; call from a timer). */
    void refreshFromProcessor();

    // Menu actions (also used by tests).
    enum Action { saveId = 10001, saveAsId, renameId, deleteId, resetId, resetAllId };
    void performAction (int actionId);

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void rebuildItems();

    ArcBlueEQ32AudioProcessor& processor;
    juce::StringArray shownNames;
};

//==============================================================================
//==============================================================================
/** Left half of the bottom bay: L/R peak bars, true-peak / ceiling readouts, limiter lamp. */
class StereoLevelsComponent final : public juce::Component,
                                  public juce::SettableTooltipClient
{
public:
    explicit StereoLevelsComponent (ArcBlueEQ32AudioProcessor&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    /** Pull atomics from the audio thread and update ballistics. Call at ~30 Hz. */
    void pullLevels (float dtSeconds);

private:
    static float toDb (float linear) noexcept;
    juce::Rectangle<float> barBounds (int channel, juce::Rectangle<float> area) const noexcept;

    ArcBlueEQ32AudioProcessor& processor;

    float barDbL = -100.0f, barDbR = -100.0f;
    float holdDbL = -100.0f, holdDbR = -100.0f;
    float holdTimerL = 0.0f, holdTimerR = 0.0f;
    float heldTpLin = 0.0f;
    int lamp = 0;

    juce::Rectangle<float> tpBox;
};

/** The full-size panel: header, media deck (Standalone), 32 faders, levels + master bay.
    Always laid out at its design size (1200 wide); the editor scales it with a transform. */
class FullPanel final : public juce::Component,
                        private juce::Timer
{
public:
    explicit FullPanel (ArcBlueEQ32AudioProcessor&);
    ~FullPanel() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    int designHeight() const { return kEditorBaseHeight + deckSpace(); }
    MediaDeckComponent* getMediaDeck() const noexcept { return mediaDeck.get(); }

    std::function<void()> onDesignSizeChanged;   // deck expanded / collapsed
    std::function<void()> onCompactClicked;

    PresetSelector presetBox;

private:
    void timerCallback() override;
    void showOutputMenu();

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    ArcBlueEQ32AudioProcessor& processorRef;

    std::array<juce::Slider, kNumBands> bandSliders;
    std::array<juce::Label, kNumBands> bandLabels;
    std::vector<std::unique_ptr<SliderAttachment>> bandAttachments;

    juce::TextButton flatButton { "FLAT" };
    juce::TextButton compactButton { "COMPACT" };
    juce::TextButton eqModeButton { "GRAPHIC 32" };
    juce::ToggleButton bypassButton { "EQ BYPASS" };
    std::unique_ptr<ButtonAttachment> bypassAttachment;
    std::unique_ptr<ParametricPanel> parametricPanel;
    void syncEqModeUi();

    juce::Slider masterDial;
    juce::Label masterCaption;
    std::unique_ptr<SliderAttachment> masterAttachment;

    juce::Slider trimDial;
    juce::Label trimLabel;
    std::unique_ptr<SliderAttachment> trimAttachment;

    StereoLevelsComponent stereoLevels;

    // Standalone only: output picker + IN / OUT signal lights (null / hidden inside a plugin host)
    std::unique_ptr<AudioBridge> audioBridge;
    juce::TextButton outputButton;
    juce::Rectangle<int> inLed, outLed;
    juce::Image logoSource;       // Resources/logo.png (RGBA, black keyed out), decoded once
    juce::Image logoScaled;       // logoSource area-averaged to the exact pixel size of this display
    float logoScale = 0.0f;
    float inLevel = 0.0f, outLevel = 0.0f;
    juce::String warningText;

    juce::Rectangle<int> glassPanel, bottomPanel;

    // Standalone only: top-bay media deck (hidden inside a plugin host)
    walnut::Cache walnutFrame, walnutDeck, walnutMeters;
    std::unique_ptr<MediaDeckComponent> mediaDeck;
    int deckSpace() const { return mediaDeck != nullptr ? mediaDeck->getPreferredHeight() + 12 : 0; }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FullPanel)
};

//==============================================================================
/** Small L/R bars + limiter lamp for the compact strip. */
class MiniMeters final : public juce::Component
{
public:
    explicit MiniMeters (ArcBlueEQ32AudioProcessor& p) : processor (p) {}
    void paint (juce::Graphics&) override;
    void pullLevels (float dtSeconds);

private:
    ArcBlueEQ32AudioProcessor& processor;
    float dbL = -100.0f, dbR = -100.0f;
    int lamp = 0;
};

/** COMPACT strip (~460 x 196 at 100 %): logo, preset selector, deck transport, L/R meters, master dial. */
class CompactPanel final : public juce::Component,
                           private juce::Timer
{
public:
    static constexpr int kWidth = 460;
    static constexpr int kHeight = 196;

    CompactPanel (ArcBlueEQ32AudioProcessor&, FullPanel&);
    ~CompactPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

    std::function<void()> onFullClicked;

    PresetSelector presetBox;

private:
    walnut::Cache walnutFrame;
    void timerCallback() override;

    class TransportButton;

    ArcBlueEQ32AudioProcessor& processorRef;
    FullPanel& full;
    juce::TextButton fullButton { "FULL VIEW" };
    std::unique_ptr<TransportButton> prevButton, playButton, stopButton, nextButton;
    juce::Slider masterDial;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> masterAttachment;
    MiniMeters meters;
    juce::Image logoSource, logoScaled;
    float logoScale = 0.0f;
    juce::String nowPlaying, timeText;
    juce::Rectangle<int> logoArea, textArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CompactPanel)
};

//==============================================================================
/** The plugin editor: hosts the full panel and the compact strip and scales them to the window. */
class ArcBlueEQ32AudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ArcBlueEQ32AudioProcessorEditor (ArcBlueEQ32AudioProcessor&);
    ~ArcBlueEQ32AudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Scale limits relative to the design size. Full view: 1200 wide at 100 %, drag down to 50 % (600 wide).
    static constexpr float kMinScaleFull = 0.5f, kMaxScaleFull = 2.0f;
    static constexpr float kMinScaleCompact = 0.75f, kMaxScaleCompact = 2.0f;

    bool isCompact() const noexcept { return compact; }
    void setCompact (bool shouldBeCompact);
    float getScale() const noexcept { return currentScale; }
    /** Set the scale of the current view (clamped to its limits) and resize to match. */
    void setScale (float newScale);
    /** Largest scale of the current view that fits in `area` (logical px), clamped to the limits. */
    float scaleToFit (juce::Rectangle<int> area) const;
    juce::Point<int> designSize() const;

    /** Standalone window hook: runs after a mode / size change so the window can stay on screen. */
    std::function<void()> onViewChanged;

    FullPanel& getFullPanel() noexcept { return full; }
    CompactPanel& getCompactPanel() noexcept { return compactPanel; }

private:
    void updateConstrainer();
    void applySizeForScale (float s);

    ArcBlueEQ32AudioProcessor& processorRef;
    juce::SharedResourcePointer<ArcBlueLookAndFeel> lookAndFeel;
    FullPanel full;
    CompactPanel compactPanel;
    bool compact = false;
    float currentScale = 1.0f;
    bool applyingSize = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArcBlueEQ32AudioProcessorEditor)
};
} // namespace arcblue
