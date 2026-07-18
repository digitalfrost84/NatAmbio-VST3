/*
 * NatAmbio Verification Driver
 *
 * JUCE console application for offline DSP comparison.
 * Processes a stereo WAV file through NatAmbioCoreProcessor with
 * NATAMBIO_VERIFICATION_BUILD=1 enabled, then writes per-stage WAV files.
 *
 * Per-stage outputs:
 *   <output_dir>/input.wav      - raw input (passthrough copy, sanity check)
 *   <output_dir>/nae_out.wav    - output of NAE stage (empty file if NAE disabled)
 *   <output_dir>/xtc_in.wav     - input to XTC stage
 *   <output_dir>/xtc_out.wav    - output of XTC stage (empty file if XTC disabled)
 *   <output_dir>/final.wav      - final pipeline output
 *   <output_dir>/parameters.json - exact parameters used (for reproducibility)
 *   <output_dir>/timing.json    - per-block processing times in µs
 *
 * Build target: NatAmbio_VerificationDriver (CMakeLists.txt)
 * Requires:     NATAMBIO_VERIFICATION_BUILD=1 compile definition
 *
 * Usage:
 *   NatAmbio_VerificationDriver.exe \
 *       --input     tests/fixtures/SINE_100HZ_STEREO.wav \
 *       --output    tests/fixtures/plugin_SINE_100HZ \
 *       --azimuth   20 \
 *       --itd       180 \
 *       --ild       10 \
 *       --ild-alpha 1.8 \
 *       --nae-front 0 \
 *       --nae-amb   0 \
 *       --nae-window 5 \
 *       --output-trim 0 \
 *       [--bypass] \
 *       --nae       [--no-nae] \
 *       --xtc       [--no-xtc] \
 *       --block-size 256 \
 *       [--process-block-size 64]
 */

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include "DSP/NatAmbio/NatAmbioCoreProcessor.h"
#include "DSP/NatAmbio/NatAmbioConstants.h"
#include "DSP/NatAmbio/XtcFilterDesigner.h"

#include <cmath>
#include <sstream>

#if !NATAMBIO_VERIFICATION_BUILD
  #error "VerificationDriver.cpp must be built with NATAMBIO_VERIFICATION_BUILD=1"
#endif

// =============================================================================
// Helpers
// =============================================================================

static bool writeStagedWav(const juce::File& file,
                            const std::vector<float>& left,
                            const std::vector<float>& right,
                            int sampleRate)
{
    if (left.empty()) {
        // Emit empty (zero-length) WAV as marker that stage was inactive
        file.create();
        return true;
    }

    const int n = static_cast<int>(left.size());
    const uint32_t dataBytes = static_cast<uint32_t>(n * 2 * sizeof(float));
    const uint32_t riffBytes = 4u + (8u + 16u) + (8u + dataBytes);

    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> out(file.createOutputStream());
    if (!out || out->failedToOpen()) return false;

    auto writeFourCC = [&out](const char* id) {
        out->write(id, 4);
    };
    auto writeU16 = [&out](uint16_t value) {
        out->writeByte(static_cast<char>(value & 0xffu));
        out->writeByte(static_cast<char>((value >> 8) & 0xffu));
    };
    auto writeU32 = [&out](uint32_t value) {
        out->writeByte(static_cast<char>(value & 0xffu));
        out->writeByte(static_cast<char>((value >> 8) & 0xffu));
        out->writeByte(static_cast<char>((value >> 16) & 0xffu));
        out->writeByte(static_cast<char>((value >> 24) & 0xffu));
    };

    writeFourCC("RIFF");
    writeU32(riffBytes);
    writeFourCC("WAVE");
    writeFourCC("fmt ");
    writeU32(16);                                  // PCM-style fmt chunk size
    writeU16(3);                                   // WAVE_FORMAT_IEEE_FLOAT
    writeU16(2);                                   // stereo
    writeU32(static_cast<uint32_t>(sampleRate));
    writeU32(static_cast<uint32_t>(sampleRate * 2 * sizeof(float)));
    writeU16(static_cast<uint16_t>(2 * sizeof(float)));
    writeU16(32);
    writeFourCC("data");
    writeU32(dataBytes);

    for (int i = 0; i < n; ++i) {
        out->write(&left[static_cast<size_t>(i)], sizeof(float));
        out->write(&right[static_cast<size_t>(i)], sizeof(float));
    }

    return !out->getStatus().failed();
}

static bool writeMonoFloatWav(const juce::File& file,
                              const std::vector<float>& samples,
                              int sampleRate)
{
    const int n = static_cast<int>(samples.size());
    const uint32_t dataBytes = static_cast<uint32_t>(n * sizeof(float));
    const uint32_t riffBytes = 4u + (8u + 16u) + (8u + dataBytes);

    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> out(file.createOutputStream());
    if (!out || out->failedToOpen()) return false;

    auto writeFourCC = [&out](const char* id) {
        out->write(id, 4);
    };
    auto writeU16 = [&out](uint16_t value) {
        out->writeByte(static_cast<char>(value & 0xffu));
        out->writeByte(static_cast<char>((value >> 8) & 0xffu));
    };
    auto writeU32 = [&out](uint32_t value) {
        out->writeByte(static_cast<char>(value & 0xffu));
        out->writeByte(static_cast<char>((value >> 8) & 0xffu));
        out->writeByte(static_cast<char>((value >> 16) & 0xffu));
        out->writeByte(static_cast<char>((value >> 24) & 0xffu));
    };

    writeFourCC("RIFF");
    writeU32(riffBytes);
    writeFourCC("WAVE");
    writeFourCC("fmt ");
    writeU32(16);
    writeU16(3);
    writeU16(1);
    writeU32(static_cast<uint32_t>(sampleRate));
    writeU32(static_cast<uint32_t>(sampleRate * sizeof(float)));
    writeU16(static_cast<uint16_t>(sizeof(float)));
    writeU16(32);
    writeFourCC("data");
    writeU32(dataBytes);

    for (float sample : samples)
        out->write(&sample, sizeof(float));

    return !out->getStatus().failed();
}

static juce::String toJson(const juce::StringPairArray& kv)
{
    juce::String s = "{\n";
    for (int i = 0; i < kv.size(); ++i) {
        s << "  \"" << kv.getAllKeys()[i] << "\": " << kv.getAllValues()[i];
        if (i < kv.size() - 1) s << ",";
        s << "\n";
    }
    s << "}\n";
    return s;
}

static juce::String jsonString(const std::string& value)
{
    juce::String escaped(value.c_str());
    escaped = escaped.replace("\\", "\\\\");
    escaped = escaped.replace("\"", "\\\"");
    return "\"" + escaped + "\"";
}

// =============================================================================
// Main
// =============================================================================

int main(int argc, char* argv[])
{
    // -------------------------------------------------------------------------
    // Parse arguments (direct argc/argv; avoids JUCE ArgumentList quirks)
    // -------------------------------------------------------------------------
    auto getArg = [&](const char* flag, const char* defaultVal = "") -> std::string {
        for (int i = 1; i < argc - 1; ++i)
            if (std::string(argv[i]) == flag)
                return argv[i + 1];
        return defaultVal;
    };
    auto hasFlag = [&](const char* flag) -> bool {
        for (int i = 1; i < argc; ++i)
            if (std::string(argv[i]) == flag) return true;
        return false;
    };

    std::string inputPath  = getArg("--input");
    std::string outputDir  = getArg("--output");

    float azimuth   = std::stof(getArg("--azimuth",    "20.0"));
    float itd       = std::stof(getArg("--itd",        "180.0"));
    float ild       = std::stof(getArg("--ild",        "10.0"));
    float ildAlpha  = std::stof(getArg("--ild-alpha",  "1.8"));
    float naeFront  = std::stof(getArg("--nae-front",  "0.0"));
    float naeAmb    = std::stof(getArg("--nae-amb",    "0.0"));
    int   naeWindow = std::stoi(getArg("--nae-window",  "5"));
    float outputTrim = std::stof(getArg("--output-trim", "0.0"));
    int   blockSize = std::stoi(getArg("--block-size", "256"));
    std::string processBlockSizeArg = getArg("--process-block-size", "");
    int   processBlockSize = processBlockSizeArg.empty()
        ? blockSize
        : std::stoi(processBlockSizeArg);
    processBlockSize = std::clamp(processBlockSize, 1, blockSize);
    std::string processBlockPatternArg = getArg("--process-block-pattern", "");
    std::vector<int> processBlockPattern;
    if (!processBlockPatternArg.empty()) {
        std::stringstream patternStream(processBlockPatternArg);
        std::string item;
        while (std::getline(patternStream, item, ',')) {
            if (!item.empty())
                processBlockPattern.push_back(std::clamp(std::stoi(item), 1, blockSize));
        }
        if (!processBlockPattern.empty())
            processBlockSize = *std::max_element(processBlockPattern.begin(), processBlockPattern.end());
    }
    int   filterLen = std::stoi(getArg("--filter-len", "4096"));
    int   explicitSampleRate = std::stoi(getArg("--sample-rate", "48000"));

    bool naeEnabled = !hasFlag("--no-nae");
    bool xtcEnabled = !hasFlag("--no-xtc");
    bool bypass = hasFlag("--bypass");

    if (hasFlag("--dump-xtc-filters")) {
        if (outputDir.empty()) {
            std::cerr << "Usage: NatAmbio_VerificationDriver --dump-xtc-filters --output <dir> [options]\n";
            return 1;
        }

        XtcStereoConfig filterConfig;
        filterConfig.algorithm = XtcAlgorithm::Corrected6723da8;
        filterConfig.azimuth_deg = static_cast<int>(azimuth);
        filterConfig.itd_us = static_cast<int>(itd);
        filterConfig.ild_db = ild;
        filterConfig.ild_alpha = ildAlpha;
        filterConfig.filter_len = filterLen;

        const XtcDesignedFilters filters = XtcFilterDesigner::design(filterConfig, explicitSampleRate);

        juce::File outDir(juce::String(outputDir.c_str()));
        outDir.createDirectory();

        bool ok = true;
        ok &= writeMonoFloatWav(outDir.getChildFile("xtc_direct.wav"), filters.direct, explicitSampleRate);
        ok &= writeMonoFloatWav(outDir.getChildFile("xtc_cross.wav"), filters.cross, explicitSampleRate);

        juce::StringPairArray kv;
        kv.set("sample_rate", juce::String(explicitSampleRate));
        kv.set("filter_len", juce::String(filterLen));
        kv.set("azimuth_deg", juce::String(azimuth, 4));
        kv.set("itd_us", juce::String(itd, 4));
        kv.set("ild_db", juce::String(ild, 4));
        kv.set("ild_alpha", juce::String(ildAlpha, 4));
        kv.set("itd_samples", juce::String(filters.itdSamples));
        outDir.getChildFile("xtc_filter_params.json").replaceWithText(toJson(kv));

        std::cout << "[VerificationDriver] XTC filters written\n"
                  << "  direct_peak=" << juce::String(*std::max_element(filters.direct.begin(), filters.direct.end(),
                                                  [](float a, float b) { return std::abs(a) < std::abs(b); }), 9)
                  << "\n  cross_peak=" << juce::String(*std::max_element(filters.cross.begin(), filters.cross.end(),
                                                 [](float a, float b) { return std::abs(a) < std::abs(b); }), 9)
                  << "\n";
        return ok ? 0 : 1;
    }

    if (inputPath.empty() || outputDir.empty()) {
        std::cerr << "Usage: NatAmbio_VerificationDriver"
                  << " --input <wav> --output <dir> [options]\n";
        return 1;
    }

    // -------------------------------------------------------------------------
    // Load input WAV
    // -------------------------------------------------------------------------
    juce::AudioFormatManager afm;
    afm.registerBasicFormats();

    juce::File inputFile(juce::String(inputPath.c_str()));
    if (!inputFile.existsAsFile()) {
        std::cerr << "Input file not found: " << inputPath << "\n";
        return 1;
    }

    std::unique_ptr<juce::AudioFormatReader> reader(afm.createReaderFor(inputFile));
    if (!reader) {
        std::cerr << "Cannot read: " << inputPath << "\n";
        return 1;
    }

    const int sampleRate     = static_cast<int>(reader->sampleRate);
    const int totalSamples   = static_cast<int>(reader->lengthInSamples);
    const int numChannels    = static_cast<int>(reader->numChannels);

    if (numChannels < 2) {
        std::cerr << "Input must be stereo (has " << numChannels << " channels)\n";
        return 1;
    }

    juce::AudioBuffer<float> inputBuffer(2, totalSamples);
    reader->read(&inputBuffer, 0, totalSamples, 0, true, true);

    // -------------------------------------------------------------------------
    // Configure DSP
    // -------------------------------------------------------------------------
    NatAmbioStereoConfig config;
    config.nae_enabled          = naeEnabled;
    config.nae.gain_main        = naeFront;   // front gain → gain_main
    config.nae.gain_amb         = naeAmb;     // ambience gain → gain_amb
    const int naeWindowBlocks = std::clamp(naeWindow, 1, ICORRL);
    config.nae.steps_length     = naeWindowBlocks * blockSize;
    config.xtc_enabled          = xtcEnabled;
    config.xtc.algorithm        = XtcAlgorithm::Corrected6723da8;
    config.xtc.azimuth_deg      = static_cast<int>(azimuth);
    config.xtc.itd_us           = static_cast<int>(itd);
    config.xtc.ild_db           = ild;
    config.xtc.ild_alpha        = ildAlpha;
    config.xtc.filter_len        = filterLen;
    config.xtc.amount           = 1.0f;

    // -------------------------------------------------------------------------
    // Create processor and attach capture
    // -------------------------------------------------------------------------
    NatAmbioCoreProcessor processor(sampleRate, blockSize);
    processor.prepare(sampleRate, blockSize);
    processor.configureXtc(config.xtc);

    StageCapture capture;
    capture.clear();
    processor.setCapture(&capture);

    // -------------------------------------------------------------------------
    // Process in blocks, record per-block timing
    // -------------------------------------------------------------------------
    juce::AudioBuffer<float> workBuf(2, processBlockSize);
    std::vector<double> blockTimingsUs;
    blockTimingsUs.reserve(totalSamples / processBlockSize + 1);
    std::vector<float> hostFinalL;
    std::vector<float> hostFinalR;
    hostFinalL.reserve(static_cast<size_t>(totalSamples));
    hostFinalR.reserve(static_cast<size_t>(totalSamples));

    size_t patternIndex = 0;
    for (int offset = 0; offset < totalSamples; ) {
        const int requestedBlock = processBlockPattern.empty()
            ? processBlockSize
            : processBlockPattern[patternIndex++ % processBlockPattern.size()];
        const int thisBock = std::min(requestedBlock, totalSamples - offset);

        // Copy input slice into work buffer
        for (int ch = 0; ch < 2; ++ch) {
            std::memcpy(workBuf.getWritePointer(ch),
                        inputBuffer.getReadPointer(ch, offset),
                        thisBock * sizeof(float));
        }

        // Time the process() call
        const auto t0 = juce::Time::getHighResolutionTicks();

        if (bypass) {
            StageCapture::appendBlock(workBuf.getReadPointer(0),
                                      workBuf.getReadPointer(1),
                                      thisBock,
                                      capture.input_L,
                                      capture.input_R);
            StageCapture::appendBlock(workBuf.getReadPointer(0),
                                      workBuf.getReadPointer(1),
                                      thisBock,
                                      capture.xtc_in_L,
                                      capture.xtc_in_R);
            StageCapture::appendBlock(workBuf.getReadPointer(0),
                                      workBuf.getReadPointer(1),
                                      thisBock,
                                      capture.final_L,
                                      capture.final_R);
        } else {
            processor.process(workBuf.getReadPointer(0),
                              workBuf.getReadPointer(1),
                              workBuf.getWritePointer(0),
                              workBuf.getWritePointer(1),
                              thisBock, config);
        }

        const auto t1 = juce::Time::getHighResolutionTicks();
        const double elapsedUs = juce::Time::highResolutionTicksToSeconds(t1 - t0) * 1.0e6;
        blockTimingsUs.push_back(elapsedUs);
        StageCapture::appendBlock(workBuf.getReadPointer(0),
                                  workBuf.getReadPointer(1),
                                  thisBock,
                                  hostFinalL,
                                  hostFinalR);
        offset += thisBock;
    }

    // Detach capture (important: no capture after this point)
    processor.setCapture(nullptr);

    const float outputGain = std::pow(10.0f, outputTrim / 20.0f);
    if (std::abs(outputGain - 1.0f) > 1.0e-7f) {
        for (float& sample : capture.final_L) sample *= outputGain;
        for (float& sample : capture.final_R) sample *= outputGain;
        for (float& sample : hostFinalL) sample *= outputGain;
        for (float& sample : hostFinalR) sample *= outputGain;
    }

    // -------------------------------------------------------------------------
    // Write per-stage WAVs
    // -------------------------------------------------------------------------
    juce::File outDir(juce::String(outputDir.c_str()));
    outDir.createDirectory();

    auto writeStage = [&](const juce::String& name,
                          const std::vector<float>& L,
                          const std::vector<float>& R) -> bool {
        const juce::File f = outDir.getChildFile(name + ".wav");
        if (!writeStagedWav(f, L, R, sampleRate)) {
            std::cerr << "Failed to write: " << f.getFullPathName() << "\n";
            return false;
        }
        std::cout << "  Wrote " << f.getFileName()
                  << " (" << L.size() << " samples)\n";
        return true;
    };

    std::cout << "\n[VerificationDriver] Writing stage outputs...\n";
    bool ok = true;
    ok &= writeStage("input",   capture.input_L,   capture.input_R);
    ok &= writeStage("nae_out", capture.nae_out_L, capture.nae_out_R);
    ok &= writeStage("xtc_in",  capture.xtc_in_L,  capture.xtc_in_R);
    ok &= writeStage("xtc_out", capture.xtc_out_L, capture.xtc_out_R);
    ok &= writeStage("final",   capture.final_L,   capture.final_R);
    ok &= writeStage("host_final", hostFinalL, hostFinalR);

    // -------------------------------------------------------------------------
    // Write parameters.json (exact record for reproducibility)
    // -------------------------------------------------------------------------
    {
        juce::StringPairArray kv;
        kv.set("input_file",        jsonString(inputPath));
        kv.set("sample_rate",       juce::String(sampleRate));
        kv.set("total_samples",     juce::String(totalSamples));
        kv.set("block_size",        juce::String(blockSize));
        kv.set("process_block_size", juce::String(processBlockSize));
        kv.set("process_block_pattern",
               processBlockPatternArg.empty() ? "\"\"" : jsonString(processBlockPatternArg));
        kv.set("nae_enabled",       naeEnabled  ? "true" : "false");
        kv.set("xtc_enabled",       xtcEnabled  ? "true" : "false");
        kv.set("azimuth_deg",       juce::String(azimuth,  4));
        kv.set("itd_us",            juce::String(itd,      4));
        kv.set("ild_db",            juce::String(ild,      4));
        kv.set("ild_alpha",         juce::String(ildAlpha, 4));
        kv.set("filter_len",        juce::String(filterLen));
        kv.set("nae_front_gain_db", juce::String(naeFront, 4));
        kv.set("nae_amb_gain_db",   juce::String(naeAmb,   4));
        kv.set("nae_window_blocks", juce::String(naeWindowBlocks));
        kv.set("nae_window_length_samples", juce::String(config.nae.steps_length));
        kv.set("output_trim_db",    juce::String(outputTrim, 4));
        kv.set("bypass",            bypass ? "true" : "false");
        kv.set("reported_latency_samples", juce::String(processor.getLatencySamples(config)));
        kv.set("upstream_commit",
               "\"6723da8807807aacc71b5d60610dc4f6b808a120\"");

        juce::File paramFile = outDir.getChildFile("parameters.json");
        paramFile.replaceWithText(toJson(kv));
        std::cout << "  Wrote parameters.json\n";
    }

    // -------------------------------------------------------------------------
    // Write timing.json
    // -------------------------------------------------------------------------
    {
        double sum = 0.0, maxVal = 0.0;
        for (double t : blockTimingsUs) { sum += t; maxVal = std::max(maxVal, t); }
        const double mean = blockTimingsUs.empty() ? 0.0 : sum / blockTimingsUs.size();
        const double budgetUs = (processBlockSize / static_cast<double>(sampleRate)) * 1.0e6;
        const double worstPct = budgetUs > 0.0 ? (maxVal / budgetUs) * 100.0 : 0.0;

        juce::StringPairArray kv;
        kv.set("num_blocks",           juce::String((int)blockTimingsUs.size()));
        kv.set("prepared_block_size_samples", juce::String(blockSize));
        kv.set("process_block_size_samples", juce::String(processBlockSize));
        kv.set("process_block_pattern",
               processBlockPatternArg.empty() ? "\"\"" : jsonString(processBlockPatternArg));
        kv.set("budget_us",            juce::String(budgetUs, 2));
        kv.set("mean_block_time_us",   juce::String(mean,     2));
        kv.set("max_block_time_us",    juce::String(maxVal,   2));
        kv.set("worst_block_pct",      juce::String(worstPct, 1));

        juce::File timingFile = outDir.getChildFile("timing.json");
        timingFile.replaceWithText(toJson(kv));
        std::cout << "  Wrote timing.json  (mean=" << juce::String(mean, 1)
                  << " µs  max=" << juce::String(maxVal, 1)
                  << " µs  budget=" << juce::String(budgetUs, 0) << " µs)\n";
    }

    std::cout << "\n[VerificationDriver] "
              << (ok ? "OK" : "ERRORS OCCURRED") << "\n";
    return ok ? 0 : 1;
}
