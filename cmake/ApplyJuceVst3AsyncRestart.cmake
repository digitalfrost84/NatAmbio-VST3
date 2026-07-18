if(NOT DEFINED JUCE_SOURCE_DIR)
    message(FATAL_ERROR "JUCE_SOURCE_DIR is required")
endif()

file(LOCK "${JUCE_SOURCE_DIR}/.natambio-vst3-patch.lock"
     GUARD PROCESS TIMEOUT 30 RESULT_VARIABLE _patch_lock_result)
if(NOT _patch_lock_result STREQUAL "0")
    message(FATAL_ERROR
        "Could not lock the JUCE source tree for patching: ${_patch_lock_result}")
endif()

set(_juce_vst3_common
    "${JUCE_SOURCE_DIR}/modules/juce_audio_processors_headless/format_types/juce_VST3Common.h")

if(NOT EXISTS "${_juce_vst3_common}")
    message(FATAL_ERROR "JUCE VST3 common header was not found: ${_juce_vst3_common}")
endif()

file(READ "${_juce_vst3_common}" _contents)

set(_marker "Always unwind the current host callback before issuing a component")
set(_async_notice "Modified for NatAmbio on 2026-07-11: defer VST3 restarts.")
string(FIND "${_contents}" "${_marker}" _already_patched)
if(NOT _already_patched EQUAL -1)
    string(FIND "${_contents}" "${_async_notice}" _notice_present)
    if(_notice_present EQUAL -1)
        string(REPLACE
            "// Always unwind the current host callback before issuing a component"
            "// ${_async_notice}\n        // Always unwind the current host callback before issuing a component"
            _contents "${_contents}")
        file(WRITE "${_juce_vst3_common}" "${_contents}")
        message(STATUS "Added the NatAmbio modification notice to the JUCE VST3 restart patch")
    endif()
    message(STATUS "JUCE VST3 asynchronous component-restart patch already applied")
else()
    set(_sync_restart_pattern
        "if \\(MessageManager::getInstance\\(\\)->isThisTheMessageThread\\(\\)\\)[\r\n]+[ \t]*handleAsyncUpdate\\(\\);[\r\n]+[ \t]*else[\r\n]+[ \t]*triggerAsyncUpdate\\(\\);")
    set(_async_restart_replacement
        "// Modified for NatAmbio on 2026-07-11: defer VST3 restarts.\n        // Always unwind the current host callback before issuing a component\n        // restart. Some hosts reject a synchronous kLatencyChanged restart\n        // when setLatencySamples() is called from prepareToPlay()/setActive().\n        triggerAsyncUpdate();")

    string(REGEX REPLACE "${_sync_restart_pattern}" "${_async_restart_replacement}"
           _patched "${_contents}")

    if(_patched STREQUAL _contents)
        message(FATAL_ERROR
            "JUCE ComponentRestarter implementation changed; refusing to apply an unverified patch")
    endif()

    file(WRITE "${_juce_vst3_common}" "${_patched}")
    message(STATUS "Applied JUCE VST3 asynchronous component-restart patch")
endif()

set(_juce_vst3_wrapper
    "${JUCE_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp")

if(NOT EXISTS "${_juce_vst3_wrapper}")
    message(FATAL_ERROR "JUCE VST3 wrapper was not found: ${_juce_vst3_wrapper}")
endif()

file(READ "${_juce_vst3_wrapper}" _wrapper_contents)
string(REPLACE "\r\n" "\n" _wrapper_contents "${_wrapper_contents}")

set(_unload_marker "Keep the VST3 DLL mapped until a host performs a clean module shutdown")
set(_unload_notice "Modified for NatAmbio on 2026-07-11: retain the Windows module")
string(FIND "${_wrapper_contents}" "${_unload_marker}" _unload_already_patched)
if(NOT _unload_already_patched EQUAL -1)
    string(FIND "${_wrapper_contents}" "${_unload_notice}" _unload_notice_present)
    if(_unload_notice_present EQUAL -1)
        string(REPLACE
            "// Keep the VST3 DLL mapped until a host performs a clean module shutdown."
            "// ${_unload_notice} while its\n// registered window procedures may still be called by the operating system.\n// Keep the VST3 DLL mapped until a host performs a clean module shutdown."
            _wrapper_contents "${_wrapper_contents}")
        file(WRITE "${_juce_vst3_wrapper}" "${_wrapper_contents}")
        message(STATUS "Added the NatAmbio modification notice to the JUCE VST3 unload patch")
    endif()
    foreach(_required_call IN ITEMS
            "retainModuleForHostUnloadSafety();"
            "releaseModuleAfterCleanHostShutdown();")
        string(FIND "${_wrapper_contents}" "${_required_call}" _required_call_found)
        if(_required_call_found EQUAL -1)
            message(FATAL_ERROR
                "JUCE VST3 unload-safety patch is incomplete; missing ${_required_call}")
        endif()
    endforeach()
    message(STATUS "JUCE VST3 Windows unload-safety patch already applied")
else()
    set(_old_lifecycle [=[bool initModule();
bool initModule()
{
    return true;
}

bool shutdownModule();
bool shutdownModule()
{
    return true;
}]=])
    set(_new_lifecycle [=[#if JUCE_WINDOWS
namespace
{
// Modified for NatAmbio on 2026-07-11: retain the Windows module while its
// registered window procedures may still be called by the operating system.
// Keep the VST3 DLL mapped until a host performs a clean module shutdown.
// Some hosts unload the module while JUCE's hidden message window is still
// registered, leaving User32 with a WNDPROC that points into unmapped code.
std::atomic<HMODULE> retainedModuleForHostUnloadSafety { nullptr };

void retainModuleForHostUnloadSafety()
{
    if (retainedModuleForHostUnloadSafety.load (std::memory_order_acquire) != nullptr)
        return;

    HMODULE module = nullptr;

    if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR> (Process::getCurrentModuleInstanceHandle()),
                            &module) == 0)
        return;

    HMODULE expected = nullptr;

    if (! retainedModuleForHostUnloadSafety.compare_exchange_strong (expected, module,
                                                                      std::memory_order_acq_rel))
        FreeLibrary (module);
}

struct ModuleWindowSearch
{
    HMODULE module = nullptr;
    DWORD processId = 0;
    bool found = false;
};

bool procedureLivesInModule (ULONG_PTR procedure, HMODULE module) noexcept
{
    if (procedure == 0)
        return false;

    MEMORY_BASIC_INFORMATION info {};
    return VirtualQuery (reinterpret_cast<const void*> (procedure), &info, sizeof (info)) != 0
        && info.AllocationBase == static_cast<void*> (module);
}

BOOL CALLBACK findModuleOwnedWindow (HWND window, LPARAM userData)
{
    auto& search = *reinterpret_cast<ModuleWindowSearch*> (userData);
    DWORD windowProcessId = 0;
    GetWindowThreadProcessId (window, &windowProcessId);

    if (windowProcessId != search.processId)
        return TRUE;

    const auto classModule = reinterpret_cast<HMODULE> (GetClassLongPtrW (window, GCLP_HMODULE));
    const auto currentProcedure = static_cast<ULONG_PTR> (GetWindowLongPtrW (window, GWLP_WNDPROC));
    const auto classProcedure = static_cast<ULONG_PTR> (GetClassLongPtrW (window, GCLP_WNDPROC));

    if (classModule == search.module
        || procedureLivesInModule (currentProcedure, search.module)
        || procedureLivesInModule (classProcedure, search.module))
    {
        search.found = true;
        return FALSE;
    }

    return TRUE;
}

BOOL CALLBACK findModuleOwnedTopLevelOrChildWindow (HWND window, LPARAM userData)
{
    if (findModuleOwnedWindow (window, userData) == FALSE)
        return FALSE;

    auto& search = *reinterpret_cast<ModuleWindowSearch*> (userData);
    EnumChildWindows (window, findModuleOwnedWindow, userData);
    return search.found ? FALSE : TRUE;
}

bool moduleOwnsAnyWindow (HMODULE module)
{
    ModuleWindowSearch search { module, GetCurrentProcessId(), false };
    const auto userData = reinterpret_cast<LPARAM> (&search);
    EnumWindows (findModuleOwnedTopLevelOrChildWindow, userData);

    // Message-only windows are excluded from EnumWindows. FindWindowExW with
    // HWND_MESSAGE enumerates its direct children.
    for (HWND window = nullptr;
         ! search.found
             && (window = FindWindowExW (HWND_MESSAGE, window, nullptr, nullptr)) != nullptr;)
    {
        findModuleOwnedWindow (window, userData);

        if (! search.found)
            EnumChildWindows (window, findModuleOwnedWindow, userData);
    }

    return search.found;
}

void releaseModuleAfterCleanHostShutdown()
{
    // A live MessageManager owns a hidden JUCEWindow whose WNDPROC is in this
    // module. If the host skipped or reordered object teardown, intentionally
    // retain the safety reference until process exit rather than unload code
    // that User32 can still call.
    const auto module = retainedModuleForHostUnloadSafety.load (std::memory_order_acquire);

    if (module == nullptr
        || MessageManager::getInstanceWithoutCreating() != nullptr
        || moduleOwnsAnyWindow (module))
        return;

    if (auto retainedModule = retainedModuleForHostUnloadSafety.exchange (nullptr,
                                                                          std::memory_order_acq_rel))
        FreeLibrary (retainedModule);
}
}
#endif

bool initModule();
bool initModule()
{
    return true;
}

bool shutdownModule();
bool shutdownModule()
{
   #if JUCE_WINDOWS
    releaseModuleAfterCleanHostShutdown();
   #endif

    return true;
}]=])

    string(REPLACE "${_old_lifecycle}" "${_new_lifecycle}"
           _wrapper_with_lifecycle "${_wrapper_contents}")

    if(_wrapper_with_lifecycle STREQUAL _wrapper_contents)
        message(FATAL_ERROR
            "JUCE VST3 module lifecycle implementation changed; refusing to apply an unverified patch")
    endif()

    set(_old_factory_return [=[    return new JucePluginFactory();]=])
    set(_new_factory_return [=[   #if JUCE_WINDOWS
    retainModuleForHostUnloadSafety();
   #endif

    return new JucePluginFactory();]=])

    string(REPLACE "${_old_factory_return}" "${_new_factory_return}"
           _wrapper_patched "${_wrapper_with_lifecycle}")

    if(_wrapper_patched STREQUAL _wrapper_with_lifecycle)
        message(FATAL_ERROR
            "JUCE VST3 factory entry point changed; refusing to apply an unverified patch")
    endif()

    file(WRITE "${_juce_vst3_wrapper}" "${_wrapper_patched}")
    message(STATUS "Applied JUCE VST3 Windows unload-safety patch")
endif()
