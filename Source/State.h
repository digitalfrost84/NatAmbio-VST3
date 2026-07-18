#pragma once

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <cmath>

/**
 * @brief Manages serialized parameter state and editor presentation state.
 */
class PluginState
{
public:
    static constexpr int schemaVersion = 1;
    static constexpr const char* schemaVersionProperty = "state_schema_version";
    static constexpr const char* radarResponseMsProperty = "NatAmbioRadarResponseMs";
    static constexpr float radarResponseDefaultMs = 300.0f;
    static constexpr float radarResponseMinimumMs = 0.0f;
    static constexpr float radarResponseMaximumMs = 600.0f;
    static constexpr float radarResponseStepMs = 10.0f;

    static float sanitiseRadarResponseMs(float milliseconds) noexcept
    {
        if (!std::isfinite(milliseconds))
            return radarResponseDefaultMs;

        const float clamped = juce::jlimit(radarResponseMinimumMs,
                                           radarResponseMaximumMs,
                                           milliseconds);
        return std::round(clamped / radarResponseStepMs) * radarResponseStepMs;
    }

    static void stampCurrentSchema(juce::ValueTree& state)
    {
        state.setProperty(schemaVersionProperty, schemaVersion, nullptr);
    }

    static bool migrateToCurrentSchema(juce::ValueTree& state)
    {
        if (!state.isValid())
            return false;

        const int storedVersion = static_cast<int>(state.getProperty(schemaVersionProperty, 0));
        if (storedVersion < 0 || storedVersion > schemaVersion)
            return false;

        // Version 0 is the original APVTS-only state. Existing parameter IDs
        // and encodings are unchanged. Newly appended parameters are populated
        // by PluginProcessor before the migrated tree replaces APVTS state.
        stampCurrentSchema(state);
        return true;
    }

    /**
     * @brief Reset APVTS to default parameter values.
     * @param apvts The AudioProcessorValueTreeState to reset
     */
    static void resetToDefaults(juce::AudioProcessorValueTreeState& apvts)
    {
        for (auto* param : apvts.processor.getParameters())
        {
            param->setValueNotifyingHost(param->getDefaultValue());
        }
    }
};
