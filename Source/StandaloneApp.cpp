// Standalone-only application class (replaces JUCE's default StandaloneFilterApp via
// JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1). Same behaviour as JUCE's, plus:
//   - the Arc Blue look-and-feel is the app-wide default, so the title bar, the Options menu,
//     the audio settings dialog, file choosers and message boxes are glossy black / neon too;
//   - the window opens fully on a visible screen (shrinking the view if it would not fit) and
//     remembers its position; the view's size and COMPACT mode are kept in the plugin state;
//   - the Options menu has COMPACT / full view and "Fit window to screen".

#include "AudioBridge.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "WindowPrefs.h"
#include "AboutWindow.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace arcblue
{
namespace
{
    constexpr int kScreenMargin = 12;

    //==========================================================================
    /** Audio settings dialog content: JUCE's device selector + the feedback-loop mute toggle. */
    class AudioSettingsContent final : public juce::Component
    {
    public:
        explicit AudioSettingsContent (juce::StandalonePluginHolder& h)
            : holder (h),
              selector (h.deviceManager, 0, 2, 0, 2, true, false, true, false)
        {
            setOpaque (true);
            addAndMakeVisible (selector);
            if (holder.getProcessorHasPotentialFeedbackLoop())
            {
                muteButton.setClickingTogglesState (true);
                muteButton.getToggleStateValue().referTo (holder.getMuteInputValue());
                addAndMakeVisible (muteButton);
                muteLabel.setText ("Feedback loop:", juce::dontSendNotification);
                muteLabel.attachToComponent (&muteButton, true);
                addAndMakeVisible (muteLabel);
            }
            setSize (520, 470);
        }

        ~AudioSettingsContent() override { holder.saveAudioDeviceState(); }

        void paint (juce::Graphics& g) override
        {
            g.setGradientFill (juce::ColourGradient (colours::chassis.brighter (0.06f), 0.0f, 0.0f,
                                                     colours::glass, 0.0f, (float) getHeight(), false));
            g.fillAll();
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (10);
            if (muteButton.isVisible())
            {
                auto row = r.removeFromTop (30);
                muteButton.setBounds (row.withTrimmedLeft (row.proportionOfWidth (0.35f)).withWidth (200));
                r.removeFromTop (6);
            }
            selector.setBounds (r);
        }

    private:
        juce::StandalonePluginHolder& holder;
        juce::AudioDeviceSelectorComponent selector;
        juce::ToggleButton muteButton { "Mute audio input" };
        juce::Label muteLabel;
    };

    void showThemedAudioSettings()
    {
        auto* holder = juce::StandalonePluginHolder::getInstance();
        if (holder == nullptr)
            return;
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (new AudioSettingsContent (*holder));
        o.dialogTitle = "Audio settings";
        o.dialogBackgroundColour = colours::chassis;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = false;    // our neon title bar instead of the gray Windows one
        o.resizable = false;
        o.launchAsync();
    }

    //==========================================================================
    /** JUCE draws its "Audio input is muted..." bar in hard-coded light yellow. This sits exactly
        on top of it (same bounds, same visibility) and draws it in the Arc Blue style instead. */
    class ThemedNoticeOverlay final : public juce::Component, private juce::ComponentListener
    {
    public:
        explicit ThemedNoticeOverlay (juce::Component& juceBar) : bar (&juceBar)
        {
            setInterceptsMouseClicks (true, true);
            settings.onClick = [] { showThemedAudioSettings(); };
            addAndMakeVisible (settings);
            bar->addComponentListener (this);
            sync();
        }
        ~ThemedNoticeOverlay() override { if (bar != nullptr) bar->removeComponentListener (this); }

        static juce::Component* findJuceBar (juce::Component& content)
        {
            for (auto* c : content.getChildren())
                for (auto* cc : c->getChildren())
                    if (auto* l = dynamic_cast<juce::Label*> (cc))
                        if (l->getText().containsIgnoreCase ("muted"))
                            return c;
            return nullptr;
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setGradientFill (juce::ColourGradient (colours::chassis.brighter (0.10f), 0.0f, 0.0f,
                                                     colours::glass, 0.0f, r.getHeight(), false));
            g.fillRect (r);
            g.setColour (colours::arc.withAlpha (0.55f));
            g.fillRect (r.removeFromBottom (1.0f));
            g.setColour (juce::Colour (0xffffb347));
            g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
            g.drawText (getWidth() < 720 ? "Input muted (feedback guard)"
                                         : "Audio input is muted to avoid a feedback loop (change it in Settings...)",
                        getLocalBounds().reduced (10, 0).withTrimmedRight (110), juce::Justification::centredLeft, true);
        }
        void resized() override { settings.setBounds (getLocalBounds().removeFromRight (100).reduced (6, 4)); }

    private:
        void sync()
        {
            if (bar == nullptr) return;
            setBounds (bar->getBounds());
            setVisible (bar->isVisible());
            toFront (false);
        }
        void componentMovedOrResized (juce::Component&, bool, bool) override { sync(); }
        void componentVisibilityChanged (juce::Component&) override { sync(); }
        void componentBeingDeleted (juce::Component& c) override { c.removeComponentListener (this); bar = nullptr; setVisible (false); }

        juce::Component::SafePointer<juce::Component> bar;
        juce::TextButton settings { "Settings..." };
    };

    //==========================================================================
    class ArcBlueWindow final : public juce::StandaloneFilterWindow
    {
    public:
        ArcBlueWindow (const juce::String& title, std::unique_ptr<juce::StandalonePluginHolder> holder)
            : juce::StandaloneFilterWindow (title, colours::chassis, std::move (holder))
        {
            if (auto* ed = getEditor())
                ed->onViewChanged = [safe = juce::Component::SafePointer<ArcBlueWindow> (this)]
                {
                    // After COMPACT / full or a deck collapse: keep the whole window on screen.
                    juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->keepOnScreen (false); });
                };
            placeAtLaunch();

            // "Always on top" is off unless Wes turned it on (remembered in the settings file).
            setAlwaysOnTop (windowprefs::getAlwaysOnTop (pluginHolder->settings.get()));

            if (auto* content = getContentComponent())
                if (auto* juceBar = ThemedNoticeOverlay::findJuceBar (*content))
                {
                    notice = std::make_unique<ThemedNoticeOverlay> (*juceBar);
                    content->addChildComponent (*notice);
                    notice->setBounds (juceBar->getBounds());
                    notice->setVisible (juceBar->isVisible());
                }
        }

        ~ArcBlueWindow() override { notice.reset(); }

        /** Nothing here hides the window when it loses focus - it just goes behind whatever was clicked,
            like any Windows app. Make sure it always has a taskbar button so it is easy to bring back. */
        int getDesktopWindowStyleFlags() const override
        {
            return juce::StandaloneFilterWindow::getDesktopWindowStyleFlags() | juce::ComponentPeer::windowAppearsOnTaskbar;
        }

        ArcBlueEQ32AudioProcessorEditor* getEditor() const
        {
            if (auto* p = getAudioProcessor())
                return dynamic_cast<ArcBlueEQ32AudioProcessorEditor*> (p->getActiveEditor());
            return nullptr;
        }

        /** Window bounds for the editor's current size at a position (title bar + borders included). */
        juce::Rectangle<int> boundsAt (int x, int y) const { return { x, y, getWidth(), getHeight() }; }

        static juce::Rectangle<int> usableArea (const juce::Displays::Display& d)
        {
            return d.userBounds.toNearestInt().reduced (kScreenMargin);
        }

        /** Shrinks the view if the window is bigger than `area`. */
        void fitInto (juce::Rectangle<int> area)
        {
            auto* ed = getEditor();
            if (ed == nullptr)
                return;
            const int chromeW = getWidth() - ed->getWidth();
            const int chromeH = getHeight() - ed->getHeight();
            if (getWidth() <= area.getWidth() && getHeight() <= area.getHeight())
                return;
            const float s = ed->scaleToFit ({ area.getWidth() - chromeW, area.getHeight() - chromeH });
            if (s < ed->getScale())
                ed->setScale (s);
        }

        void placeAtLaunch()
        {
            const auto& displays = juce::Desktop::getInstance().getDisplays();
            if (displays.displays.isEmpty())
                return;

            // Where the window was last time (JUCE saves windowX / windowY on close).
            std::optional<juce::Point<int>> saved;
            if (auto* props = pluginHolder->settings.get())
            {
                const int x = props->getIntValue ("windowX", -100000), y = props->getIntValue ("windowY", -100000);
                if (x > -100000 && y > -100000)
                    saved = juce::Point<int> (x, y);
            }

            const auto* display = saved.has_value() ? displays.getDisplayForPoint (saved->translated (getWidth() / 2, 20).toFloat())
                                                    : displays.getPrimaryDisplay();
            if (display == nullptr)
                display = displays.getPrimaryDisplay();
            const auto area = usableArea (*display);

            fitInto (area);

            juce::Rectangle<int> target;
            if (saved.has_value() && area.contains (boundsAt (saved->x, saved->y)))
                target = boundsAt (saved->x, saved->y);                 // fully visible: put it back exactly
            else if (saved.has_value() && display->userBounds.toNearestInt().intersects (boundsAt (saved->x, saved->y)))
            {
                // On the screen but touching an edge (e.g. flush with the bottom): nudge it inside the margin.
                target = boundsAt (saved->x, saved->y);
                target.setX (juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - target.getWidth()), target.getX()));
                target.setY (juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - target.getHeight()), target.getY()));
            }
            else
                target = juce::Rectangle<int> (getWidth(), getHeight()).withCentre (area.getCentre());   // was partly off screen: centre it

            // Never above the top of the work area (title bar must stay reachable).
            target.setY (juce::jmax (target.getY(), display->userBounds.toNearestInt().getY()));
            setBounds (target);
        }

        /** Moves (and if needed shrinks) the window so it is fully inside its display's work area. */
        void keepOnScreen (bool allowShrink = true)
        {
            const auto& displays = juce::Desktop::getInstance().getDisplays();
            const auto* display = displays.getDisplayForRect (getBounds());
            if (display == nullptr)
                return;
            const auto area = usableArea (*display);
            if (allowShrink || getHeight() > display->userBounds.getHeight() || getWidth() > display->userBounds.getWidth())
                fitInto (area);
            auto b = getBounds();
            const auto work = display->userBounds.toNearestInt();
            b.setX (juce::jlimit (work.getX(), juce::jmax (work.getX(), work.getRight() - b.getWidth()), b.getX()));
            b.setY (juce::jlimit (work.getY(), juce::jmax (work.getY(), work.getBottom() - b.getHeight()), b.getY()));
            if (b != getBounds())
                setBounds (b);
        }

        // Our own Options menu (themed, with view items). Overrides the base class's button handler.
        void buttonClicked (juce::Button* button) override
        {
            auto* ed = getEditor();
            juce::PopupMenu m;
            m.setLookAndFeel (&getLookAndFeel());
            m.addItem (1, "Audio settings...");
            m.addSeparator();
            if (ed != nullptr)
            {
                m.addItem (10, ed->isCompact() ? "Full view" : "Compact view (small strip)");
                m.addItem (11, "Fit window to screen");
                m.addItem (12, "Normal size (100%)");
            }
            m.addItem (13, "Always on top", true, isAlwaysOnTop());
            m.addSeparator();
            m.addItem (2, "Save current state...");
            m.addItem (3, "Load a saved state...");
            m.addSeparator();
            m.addItem (4, "Reset to default state");
            m.addSeparator();
            m.addItem (14, "About Arc Blue EQ32...");
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button),
                             [safe = juce::Component::SafePointer<ArcBlueWindow> (this)] (int r)
                             {
                                 if (safe == nullptr || r == 0)
                                     return;
                                 auto* e = safe->getEditor();
                                 switch (r)
                                 {
                                     case 1:  showThemedAudioSettings(); break;
                                     case 10: if (e != nullptr) e->setCompact (! e->isCompact()); break;
                                     case 11:
                                         if (e != nullptr)
                                             if (const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (safe->getBounds()))
                                             {
                                                 const auto area = usableArea (*d);
                                                 const int chromeW = safe->getWidth() - e->getWidth(), chromeH = safe->getHeight() - e->getHeight();
                                                 e->setScale (e->scaleToFit ({ area.getWidth() - chromeW, area.getHeight() - chromeH }));
                                                 safe->setBounds (safe->getBounds().withCentre (area.getCentre()));
                                             }
                                         break;
                                     case 12: if (e != nullptr) { e->setScale (1.0f); safe->keepOnScreen (true); } break;
                                     case 14: about::show (JucePlugin_VersionString, safe.getComponent()); break;
                                     case 13:
                                     {
                                         const bool on = ! safe->isAlwaysOnTop();
                                         safe->setAlwaysOnTop (on);
                                         windowprefs::setAlwaysOnTop (safe->pluginHolder->settings.get(), on);
                                         break;
                                     }
                                     default: safe->handleMenuResult (r); break;
                                 }
                             });
        }

        std::unique_ptr<ThemedNoticeOverlay> notice;
    };

    //==========================================================================
    class ArcBlueStandaloneApp final : public juce::JUCEApplication
    {
    public:
        ArcBlueStandaloneApp()
        {
            juce::PropertiesFile::Options options;
            options.applicationName = juce::CharPointer_UTF8 (JucePlugin_Name);
            options.filenameSuffix = ".settings";
            options.osxLibrarySubFolder = "Application Support";
           #if JUCE_LINUX || JUCE_BSD
            options.folderName = "~/.config";
           #else
            options.folderName = "";
           #endif
            appProperties.setStorageParameters (options);
        }

        const juce::String getApplicationName() override    { return juce::CharPointer_UTF8 (JucePlugin_Name); }
        const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
        bool moreThanOneInstanceAllowed() override          { return true; }
        void anotherInstanceStarted (const juce::String&) override {}

        void initialise (const juce::String&) override
        {
            lookAndFeel = std::make_unique<juce::SharedResourcePointer<ArcBlueLookAndFeel>>();
            juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel->get());

            // Audio settings from the output picker use the same themed dialog.
            AudioBridge::showSettingsHook = &showThemedAudioSettings;

            if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
            {
                pluginHolder = createPluginHolder();
                return;
            }
            mainWindow = std::make_unique<ArcBlueWindow> (getApplicationName(), createPluginHolder());
            mainWindow->setVisible (true);
        }

        void shutdown() override
        {
            AudioBridge::showSettingsHook = nullptr;
            pluginHolder = nullptr;
            mainWindow = nullptr;
            appProperties.saveIfNeeded();
            juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
            lookAndFeel = nullptr;
        }

        void systemRequestedQuit() override
        {
            if (pluginHolder != nullptr)
                pluginHolder->savePluginState();
            if (mainWindow != nullptr)
                mainWindow->pluginHolder->savePluginState();

            if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
            {
                juce::Timer::callAfterDelay (100, []
                {
                    if (auto app = juce::JUCEApplicationBase::getInstance())
                        app->systemRequestedQuit();
                });
            }
            else
            {
                quit();
            }
        }

    private:
        std::unique_ptr<juce::StandalonePluginHolder> createPluginHolder()
        {
           #ifdef JucePlugin_PreferredChannelConfigurations
            constexpr juce::StandalonePluginHolder::PluginInOuts channels[] { JucePlugin_PreferredChannelConfigurations };
            const juce::Array<juce::StandalonePluginHolder::PluginInOuts> channelConfig (channels, juce::numElementsInArray (channels));
           #else
            const juce::Array<juce::StandalonePluginHolder::PluginInOuts> channelConfig;
           #endif
            return std::make_unique<juce::StandalonePluginHolder> (appProperties.getUserSettings(), false, juce::String{},
                                                                   nullptr, channelConfig, false);
        }

        juce::ApplicationProperties appProperties;
        std::unique_ptr<juce::SharedResourcePointer<ArcBlueLookAndFeel>> lookAndFeel;
        std::unique_ptr<ArcBlueWindow> mainWindow;
        std::unique_ptr<juce::StandalonePluginHolder> pluginHolder;
    };
} // namespace
} // namespace arcblue

juce::JUCEApplicationBase* juce_CreateApplication();
juce::JUCEApplicationBase* juce_CreateApplication() { return new arcblue::ArcBlueStandaloneApp(); }
