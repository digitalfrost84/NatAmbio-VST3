#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iostream>
#include <memory>

#if ! JUCE_MODAL_LOOPS_PERMITTED
 #error "VST3 host tests require JUCE_MODAL_LOOPS_PERMITTED=1"
#endif

namespace natambio::test {

constexpr auto messagePumpTimeout = std::chrono::milliseconds(3000);

template <typename Predicate>
bool pumpMessageLoopUntil(Predicate&& predicate,
                          std::chrono::milliseconds timeout,
                          const juce::String& context,
                          juce::String& error)
{
    if (predicate())
        return true;

    auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
    if (messageManager == nullptr) {
        error = "no JUCE message manager while waiting for " + context;
        return false;
    }

    if (!messageManager->isThisTheMessageThread()) {
        error = "message pump for " + context + " was called off the message thread";
        return false;
    }

    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!predicate()) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now());
        if (remaining <= std::chrono::milliseconds::zero())
            break;

        const auto slice = std::min(remaining, std::chrono::milliseconds(10));
        const auto sliceMilliseconds = std::max(1, static_cast<int>(slice.count()));
        if (!messageManager->runDispatchLoopUntil(sliceMilliseconds)) {
            error = "JUCE dispatch loop was stopped while waiting for " + context;
            return false;
        }
    }

    if (predicate())
        return true;

    error = "timed out after " + juce::String(static_cast<int>(timeout.count()))
        + " ms waiting for " + context;
    return false;
}

inline bool drainMessageQueue(const juce::String& context, juce::String& error)
{
    // Two barriers also drain work posted by callbacks that ran before the
    // first barrier. Unlike stopDispatchLoop(), this remains reusable for the
    // later prepare/editor/state phases in the same process.
    for (int pass = 0; pass < 2; ++pass) {
        auto reached = std::make_shared<std::atomic<bool>>(false);
        if (!juce::MessageManager::callAsync([reached] {
                reached->store(true, std::memory_order_release);
            })) {
            error = "failed to post JUCE message-queue barrier for " + context;
            return false;
        }

        if (!pumpMessageLoopUntil(
                [reached] { return reached->load(std::memory_order_acquire); },
                messagePumpTimeout,
                context + " (queue barrier " + juce::String(pass + 1) + ")",
                error)) {
            return false;
        }
    }

    return true;
}

inline juce::File findVst3Bundle(juce::File path)
{
    for (int depth = 0; depth < 8; ++depth) {
        if (path.isDirectory() && path.hasFileExtension("vst3"))
            return path;
        path = path.getParentDirectory();
    }
    return {};
}

inline juce::String hostArchitecture()
{
#if defined(__arm64__) || defined(__aarch64__)
    return "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#elif defined(__i386__) || defined(_M_IX86)
    return "x86";
#else
    return "unknown";
#endif
}

#if JUCE_MAC
inline juce::String runDiagnosticCommand(const juce::StringArray& arguments)
{
    juce::ChildProcess process;
    if (!process.start(arguments))
        return "could not start";

    if (!process.waitForProcessToFinish(5000)) {
        process.kill();
        return "timed out";
    }

    const auto output = process.readAllProcessOutput().trim();
    return "exit=" + juce::String(static_cast<int>(process.getExitCode()))
        + (output.isNotEmpty() ? ", output=" + output : ", no output");
}
#endif

inline void printVst3DiscoveryDiagnostics(
    const juce::File& pluginFile,
    juce::AudioPluginFormatManager& formatManager)
{
    std::cerr << "VST3 discovery diagnostics:\n"
              << "  path=" << pluginFile.getFullPathName() << "\n"
              << "  path_kind="
              << (pluginFile.isDirectory() ? "directory"
                                            : (pluginFile.existsAsFile() ? "file" : "missing"))
              << "\n"
              << "  extension=" << pluginFile.getFileExtension() << "\n"
              << "  host_os=" << juce::SystemStats::getOperatingSystemName() << "\n"
              << "  host_arch=" << hostArchitecture() << "\n"
              << "  host_cpu=" << juce::SystemStats::getCpuModel() << "\n";

    for (int index = 0; index < formatManager.getNumFormats(); ++index) {
        auto* format = formatManager.getFormat(index);
        if (format == nullptr)
            continue;

        std::cerr << "  format=" << format->getName()
                  << ", file_might_contain_plugin="
                  << (format->fileMightContainThisPluginType(pluginFile.getFullPathName())
                          ? "true" : "false")
                  << "\n";
    }

    const auto bundle = findVst3Bundle(pluginFile);
    std::cerr << "  vst3_bundle="
              << (bundle == juce::File{} ? "not found" : bundle.getFullPathName())
              << "\n";

#if JUCE_MAC
    if (bundle != juce::File{}) {
        const auto executableDirectory = bundle.getChildFile("Contents").getChildFile("MacOS");
        juce::Array<juce::File> executableCandidates;
        executableDirectory.findChildFiles(executableCandidates, juce::File::findFiles, false);

        std::cerr << "  macos_executable_directory="
                  << executableDirectory.getFullPathName() << "\n"
                  << "  macos_executable_count=" << executableCandidates.size() << "\n"
                  << "  codesign_verify="
                  << runDiagnosticCommand(juce::StringArray(
                         "/usr/bin/codesign", "--verify", "--deep", "--strict",
                         "--verbose=4", bundle.getFullPathName()))
                  << "\n"
                  << "  codesign_details="
                  << runDiagnosticCommand(juce::StringArray(
                         "/usr/bin/codesign", "-d", "--verbose=4",
                         bundle.getFullPathName()))
                  << "\n"
                  << "  gatekeeper_assess="
                  << runDiagnosticCommand(juce::StringArray(
                         "/usr/sbin/spctl", "--assess", "--type", "execute",
                         "--verbose=4", bundle.getFullPathName()))
                  << "\n"
                  << "  quarantine="
                  << runDiagnosticCommand(juce::StringArray(
                         "/usr/bin/xattr", "-p", "com.apple.quarantine",
                         bundle.getFullPathName()))
                  << "\n";

        for (const auto& executable : executableCandidates) {
            std::cerr << "  binary=" << executable.getFullPathName()
                      << ", architectures="
                      << runDiagnosticCommand(juce::StringArray(
                             "/usr/bin/lipo", "-archs", executable.getFullPathName()))
                      << "\n";
        }
    }
#endif

    std::cerr << "  interpretation=";
    if (bundle == juce::File{})
        std::cerr << "the supplied path does not resolve to a .vst3 bundle";
    else
        std::cerr << "bundle layout was found; inspect signature, quarantine, binary architectures, and loader output above";
    std::cerr << "\n";
}

} // namespace natambio::test
