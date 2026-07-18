#pragma once

#if NATAMBIO_ENABLE_DEBUG_LOG

#include <juce_core/juce_core.h>
#include <fstream>
#include <memory>

/**
 * @brief Debug logging for plugin lifecycle events.
 * 
 * Enabled via CMake define: NATAMBIO_ENABLE_DEBUG_LOG=1
 * Writes to: %LOCALAPPDATA%\NatAmbio\NatAmbio.log
 * 
 * Only logs non-realtime events:
 * - Plugin construction/destruction
 * - prepareToPlay/releaseResources
 * - Editor creation
 * - State save/restore
 * - Never logs in processBlock
 */
class DebugLog
{
public:
    static void LogEvent(const juce::String& event)
    {
        try
        {
            auto logDir = juce::File::getSpecialLocation(
                juce::File::userApplicationDataDirectory).getChildFile("NatAmbio");
            
            if (!logDir.exists())
                logDir.createDirectory();
            
            auto logFile = logDir.getChildFile("NatAmbio.log");
            
            auto timestamp = juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M:%S.%z");
            auto message = timestamp + " | " + event + "\n";
            
            logFile.appendText(message.toStdString());
        }
        catch (...)
        {
            // Silently fail - never crash the plugin
        }
    }
};

#define DEBUG_LOG(msg) DebugLog::LogEvent(msg)

#else

// No-op when logging disabled
#define DEBUG_LOG(msg) do {} while (false)

#endif
