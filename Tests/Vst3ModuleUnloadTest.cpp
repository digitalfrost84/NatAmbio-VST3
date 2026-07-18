#include <windows.h>

#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>

#include <cstring>
#include <iostream>
#include <iterator>
#include <string_view>
#include <thread>

namespace
{
using ModuleEntry = bool (*)();
using GetFactory = Steinberg::IPluginFactory* (PLUGIN_API*)();

struct WindowSearch
{
    HMODULE module = nullptr;
    HWND window = nullptr;
};

bool procedureBelongsToModule (LONG_PTR procedure, HMODULE module)
{
    if (procedure == 0)
        return false;

    HMODULE procedureModule = nullptr;
    return GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                                   | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR> (static_cast<ULONG_PTR> (procedure)),
                               &procedureModule) != 0
        && procedureModule == module;
}

bool isTargetJuceWindow (HWND window, HMODULE module)
{
    DWORD processId = 0;
    GetWindowThreadProcessId (window, &processId);

    if (processId != GetCurrentProcessId())
        return false;

    wchar_t title[64] {};
    wchar_t className[128] {};
    GetWindowTextW (window, title, static_cast<int> (std::size (title)));
    GetClassNameW (window, className, static_cast<int> (std::size (className)));

    if (std::wstring_view { title } != L"JUCEWindow"
        || ! std::wstring_view { className }.starts_with (L"JUCE_"))
        return false;

    const auto classModule = reinterpret_cast<HMODULE> (GetClassLongPtrW (window, GCLP_HMODULE));
    const auto classProcedure = GetClassLongPtrW (window, GCLP_WNDPROC);
    return classModule == module && procedureBelongsToModule (classProcedure, module);
}

BOOL CALLBACK findTargetJuceWindow (HWND window, LPARAM userData)
{
    auto& search = *reinterpret_cast<WindowSearch*> (userData);

    if (isTargetJuceWindow (window, search.module))
    {
        search.window = window;
        return FALSE;
    }

    return TRUE;
}

HWND getTargetJuceWindow (HMODULE module)
{
    WindowSearch search { module, nullptr };
    EnumWindows (findTargetJuceWindow, reinterpret_cast<LPARAM> (&search));

    for (HWND window = nullptr;
         search.window == nullptr
             && (window = FindWindowExW (HWND_MESSAGE, window, nullptr, nullptr)) != nullptr;)
    {
        findTargetJuceWindow (window, reinterpret_cast<LPARAM> (&search));
    }

    return search.window;
}

bool isModuleMapped (HMODULE module)
{
    HMODULE found = nullptr;
    return GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                                   | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR> (module),
                               &found) != 0
        && found == module;
}

int fail (std::string_view message)
{
    std::cerr << "FAIL: " << message << '\n';
    return 1;
}

Steinberg::Vst::IEditController* createController (Steinberg::IPluginFactory& factory)
{
    for (Steinberg::int32 index = 0; index < factory.countClasses(); ++index)
    {
        Steinberg::PClassInfo info {};

        if (factory.getClassInfo (index, &info) != Steinberg::kResultOk
            || std::strcmp (info.category, kVstComponentControllerClass) != 0)
            continue;

        void* object = nullptr;

        if (factory.createInstance (info.cid, Steinberg::Vst::IEditController_iid, &object)
                == Steinberg::kResultOk
            && object != nullptr)
            return static_cast<Steinberg::Vst::IEditController*> (object);
    }

    return nullptr;
}
}

int wmain (int argc, wchar_t** argv)
{
    if (argc != 3)
        return fail ("usage: Vst3ModuleUnloadTest <compliant|broken-host|off-thread-teardown> <plugin.dll>");

    const std::wstring_view mode { argv[1] };

    if (mode != L"compliant" && mode != L"broken-host" && mode != L"off-thread-teardown")
        return fail ("unknown test mode");

    auto module = LoadLibraryW (argv[2]);

    if (module == nullptr)
        return fail ("LoadLibraryW failed");

    const auto initDll = reinterpret_cast<ModuleEntry> (GetProcAddress (module, "InitDll"));
    const auto exitDll = reinterpret_cast<ModuleEntry> (GetProcAddress (module, "ExitDll"));
    const auto getFactory = reinterpret_cast<GetFactory> (GetProcAddress (module, "GetPluginFactory"));

    if (initDll == nullptr || exitDll == nullptr || getFactory == nullptr)
        return fail ("required VST3 module entry point is missing");

    if (! initDll())
        return fail ("InitDll failed");

    auto* factory = getFactory();

    if (factory == nullptr)
        return fail ("GetPluginFactory failed");

    auto* controller = createController (*factory);

    if (controller == nullptr)
        return fail ("could not create the VST3 edit controller");

    const auto messageWindow = getTargetJuceWindow (module);

    if (messageWindow == nullptr)
        return fail ("controller did not create the module-owned JUCEWindow");

    if (mode == L"compliant")
    {
        controller->release();

        if (IsWindow (messageWindow) != FALSE)
            return fail ("JUCEWindow survived normal controller teardown");

        factory->release();

        if (! exitDll())
            return fail ("ExitDll failed");

        if (FreeLibrary (module) == FALSE)
            return fail ("FreeLibrary failed after ExitDll");

        if (isModuleMapped (module))
            return fail ("cleanly shut down VST3 module remained mapped");

        std::cout << "PASS: compliant host teardown removed the window and unloaded the module\n";
        return 0;
    }

    if (mode == L"off-thread-teardown")
    {
        std::thread teardownThread { [controller] { controller->release(); } };
        teardownThread.join();

        if (IsWindow (messageWindow) == FALSE)
            return fail ("off-thread teardown did not reproduce the orphaned JUCEWindow");

        factory->release();

        if (! exitDll())
            return fail ("ExitDll failed after off-thread controller teardown");

        if (FreeLibrary (module) == FALSE)
            return fail ("FreeLibrary failed after off-thread controller teardown");

        if (! isModuleMapped (module))
            return fail ("module unloaded while an orphaned JUCEWindow still referenced its WNDPROC");

        DWORD_PTR messageResult = 0;

        if (SendMessageTimeoutW (messageWindow, WM_ACTIVATEAPP, TRUE, 0,
                                 SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &messageResult) == 0)
            return fail ("orphaned JUCEWindow did not safely process WM_ACTIVATEAPP");

        if (DestroyWindow (messageWindow) == FALSE)
            return fail ("could not destroy the reproduced orphaned JUCEWindow on its owner thread");

        std::cout << "PASS: off-thread JUCE teardown retained WNDPROC code for the orphaned window\n";
        return 0;
    }

    factory->release();

    if (FreeLibrary (module) == FALSE)
        return fail ("broken-host FreeLibrary failed");

    if (! isModuleMapped (module))
        return fail ("module unloaded while its JUCEWindow was still alive");

    DWORD_PTR messageResult = 0;

    if (SendMessageTimeoutW (messageWindow, WM_ACTIVATEAPP, TRUE, 0,
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &messageResult) == 0)
        return fail ("module-owned JUCEWindow did not safely process WM_ACTIVATEAPP");

    controller->release();

    if (IsWindow (messageWindow) != FALSE)
        return fail ("JUCEWindow survived controller teardown after broken-host unload");

    std::cout << "PASS: broken-host unload retained executable WNDPROC code until window teardown\n";
    return 0;
}
