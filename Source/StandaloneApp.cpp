// Application autonome d'Axone (1.1.67) : celle de JUCE, mais UNE SEULE a la fois. Relancer Axone
// ramene la fenetre deja ouverte au premier plan au lieu d'en ouvrir une deuxieme.
#include <JuceHeader.h>
#include "PluginProcessor.h"

#if JucePlugin_Build_Standalone && JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

class AxoneStandaloneApp final : public juce::JUCEApplication
{
public:
    AxoneStandaloneApp()
    {
        // memes reglages qu'avant (%APPDATA%\Axone\Axone.settings)
        juce::PropertiesFile::Options o;
        o.applicationName     = juce::CharPointer_UTF8 (JucePlugin_Name);
        o.filenameSuffix      = ".settings";
        o.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        o.folderName          = "~/.config";
       #else
        o.folderName          = "";
       #endif
        appProperties.setStorageParameters (o);
    }

    const juce::String getApplicationName() override     { return juce::CharPointer_UTF8 (JucePlugin_Name); }
    const juce::String getApplicationVersion() override  { return JucePlugin_VersionString; }

    // AXONE_MULTI : les outils de test peuvent en lancer a cote d'une fenetre deja ouverte
    bool moreThanOneInstanceAllowed() override
    {
        return juce::SystemStats::getEnvironmentVariable ("AXONE_MULTI", {}).isNotEmpty();
    }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        if (mainWindow == nullptr) return;
        openPreset (commandLine);
        mainWindow->setMinimised (false);
        mainWindow->setVisible (true);
        mainWindow->setAlwaysOnTop (true);    // Windows refuse parfois le premier plan : on passe devant
        mainWindow->toFront (true);
        mainWindow->setAlwaysOnTop (false);
    }

    void initialise (const juce::String& commandLine) override
    {
        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty()) return;
       #ifdef JucePlugin_PreferredChannelConfigurations
        constexpr juce::StandalonePluginHolder::PluginInOuts channels[] { JucePlugin_PreferredChannelConfigurations };
        const juce::Array<juce::StandalonePluginHolder::PluginInOuts> config (channels, juce::numElementsInArray (channels));
       #else
        const juce::Array<juce::StandalonePluginHolder::PluginInOuts> config;
       #endif
        auto holder = std::make_unique<juce::StandalonePluginHolder> (appProperties.getUserSettings(), false, juce::String(), nullptr, config, false);
        mainWindow = std::make_unique<juce::StandaloneFilterWindow> (getApplicationName(),
                         juce::LookAndFeel::getDefaultLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId), std::move (holder));
        mainWindow->setVisible (true);
        openPreset (commandLine);
    }

    void shutdown() override
    {
        mainWindow = nullptr;
        appProperties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (mainWindow != nullptr) mainWindow->pluginHolder->savePluginState();
        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
            juce::Timer::callAfterDelay (100, []
            {
                if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit();
            });
        else
            quit();
    }

private:
    // 1.1.72 : le Hub ouvre Axone sur un son : Axone.exe "chemin\son.axpreset"
    void openPreset (const juce::String& commandLine)
    {
        const auto path = commandLine.trim().unquoted();
        if (mainWindow == nullptr || ! path.endsWithIgnoreCase (".axpreset") || ! juce::File::isAbsolutePath (path)) return;
        const juce::File f (path);
        if (auto* p = dynamic_cast<AxoneProcessor*> (mainWindow->pluginHolder->processor.get()))
            if (f.existsAsFile()) p->loadPreset (f);
    }

    juce::ApplicationProperties appProperties;
    std::unique_ptr<juce::StandaloneFilterWindow> mainWindow;
};

juce::JUCEApplicationBase* juce_CreateApplication() { return new AxoneStandaloneApp(); }

#endif
