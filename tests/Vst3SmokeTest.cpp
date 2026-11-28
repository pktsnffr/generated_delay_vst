#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <dlfcn.h>
#endif

#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmessage.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

namespace S = Steinberg;
namespace V = Steinberg::Vst;

// Keep every failed loader, lifecycle, and audio invariant visible to CTest.
static void require(bool condition, const std::string& message)
{
    if (!condition)
        throw std::runtime_error(message);
}

static void check(S::tresult result, const char* operation)
{
    require(result == S::kResultOk,
            std::string(operation) + " returned " + std::to_string(result));
}

// Load the actual native VST3 binary through the platform API, without JUCE host code.
#ifdef _WIN32
using NativeLibrary = HMODULE;
using ModuleEntry = bool (*)();
constexpr auto moduleEntryName = "InitDll";
constexpr auto moduleExitName = "ExitDll";

static NativeLibrary openLibrary(const char* path)
{
    const auto library = LoadLibraryA(path);
    require(library != nullptr, "LoadLibraryA failed, Windows error " + std::to_string(GetLastError()));
    return library;
}

static bool closeLibrary(NativeLibrary library) { return FreeLibrary(library) != 0; }

template <typename Function>
static Function symbol(NativeLibrary library, const char* name)
{
    const auto address = GetProcAddress(library, name);
    require(address != nullptr, std::string("Missing export ") + name
                                + ", Windows error " + std::to_string(GetLastError()));
    return reinterpret_cast<Function>(address);
}
#else
using NativeLibrary = void*;
using ModuleEntry = bool (*)(void*);
constexpr auto moduleEntryName = "ModuleEntry";
constexpr auto moduleExitName = "ModuleExit";

static NativeLibrary openLibrary(const char* path)
{
    const auto library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (library == nullptr)
    {
        const auto* error = dlerror();
        throw std::runtime_error(std::string("dlopen: ") + (error ? error : "unknown error"));
    }
    return library;
}

static bool closeLibrary(NativeLibrary library) { return dlclose(library) == 0; }

template <typename Function>
static Function symbol(NativeLibrary library, const char* name)
{
    dlerror();
    auto* address = dlsym(library, name);
    const auto* error = dlerror();
    require(error == nullptr && address != nullptr,
            std::string("Missing export ") + name + ": " + (error ? error : "null"));
    return reinterpret_cast<Function>(address);
}
#endif

// Every interface and module is released before its shared library is unloaded.
struct Plugin
{
    NativeLibrary library = nullptr;
    bool (*exitModule)() = nullptr;
    bool entered = false;
    bool initialized = false;
    bool active = false;
    bool processing = false;
    S::IPluginFactory* factory = nullptr;
    V::IComponent* component = nullptr;
    V::IAudioProcessor* processor = nullptr;

    ~Plugin()
    {
        if (processing && processor) processor->setProcessing(false);
        if (active && component) component->setActive(false);
        if (initialized && component) component->terminate();
        if (processor) processor->release();
        if (component) component->release();
        if (factory) factory->release();
        if (entered && exitModule) exitModule();
        if (library) closeLibrary(library);
    }

    void shutdown()
    {
        check(processor->setProcessing(false), "setProcessing(false)");
        processing = false;
        check(component->setActive(false), "setActive(false)");
        active = false;
        check(component->terminate(), "terminate");
        initialized = false;
        processor->release(); processor = nullptr;
        component->release(); component = nullptr;
        factory->release(); factory = nullptr;
        const auto moduleExited = exitModule();
        entered = false;
        require(moduleExited, std::string(moduleExitName) + " returned false");
        const auto closed = closeLibrary(library);
        library = nullptr;
        require(closed, "Closing the native VST3 library failed");
    }
};

// Keep view/controller ownership inside the live module, including exceptional exits.
// The connection-point references are distinct COM references and must each be released.
struct EditorProbe
{
    V::IEditController* controller = nullptr;
    V::IConnectionPoint* componentConnection = nullptr;
    V::IConnectionPoint* controllerConnection = nullptr;
    S::IPlugView* view = nullptr;
    bool initialized = false;
    bool componentConnected = false;
    bool controllerConnected = false;

    ~EditorProbe()
    {
        if (view) view->release();
        if (controllerConnected) controllerConnection->disconnect(componentConnection);
        if (componentConnected) componentConnection->disconnect(controllerConnection);
        if (controllerConnection) controllerConnection->release();
        if (componentConnection) componentConnection->release();
        if (initialized && controller) controller->terminate();
        if (controller) controller->release();
    }

    // Follow the separate VST3 component/controller lifecycle used by native hosts.
    void open(Plugin& plugin)
    {
        S::TUID controllerClass {};
        check(plugin.component->getControllerClassId(controllerClass), "getControllerClassId");
        check(plugin.factory->createInstance(controllerClass, V::IEditController_iid,
                                              reinterpret_cast<void**>(&controller)),
              "createInstance(IEditController)");
        require(controller != nullptr, "Factory produced a null edit controller");
        check(controller->initialize(nullptr), "controller initialize(nullptr)");
        initialized = true;
        check(plugin.component->queryInterface(V::IConnectionPoint_iid,
                                                reinterpret_cast<void**>(&componentConnection)),
              "component queryInterface(IConnectionPoint)");
        check(controller->queryInterface(V::IConnectionPoint_iid,
                                          reinterpret_cast<void**>(&controllerConnection)),
              "controller queryInterface(IConnectionPoint)");
        require(componentConnection && controllerConnection, "Missing component/controller connection points");
        check(componentConnection->connect(controllerConnection), "component connect(controller)");
        componentConnected = true;
        check(controllerConnection->connect(componentConnection), "controller connect(component)");
        controllerConnected = true;
        require(controller->getParameterCount() > 0, "Connected controller has no parameters");

        // JUCE constructs the actual AudioProcessorEditor and its attachments in createView.
        // This verifies construction and native embedding support without attaching a window.
        view = controller->createView(V::ViewType::kEditor);
        require(view != nullptr, "createView(editor) returned null");
        S::ViewRect bounds {};
        check(view->getSize(&bounds), "editor getSize");
        require(bounds.right - bounds.left == 800 && bounds.bottom - bounds.top == 600,
                "Expected custom editor dimensions 800 x 600; received "
                    + std::to_string(bounds.right - bounds.left) + " x "
                    + std::to_string(bounds.bottom - bounds.top));
       #ifdef _WIN32
        const auto platform = S::kPlatformTypeHWND;
       #else
        const auto platform = S::kPlatformTypeX11EmbedWindowID;
       #endif
        check(view->isPlatformTypeSupported(platform), "editor isPlatformTypeSupported(native)");
        std::cout << "Editor: custom view constructed, 800 x 600, platform=" << platform
                  << ", parameters=" << controller->getParameterCount() << '\n';
    }

    // Check normal teardown results; the destructor still protects partially completed setup.
    void shutdown()
    {
        view->release(); view = nullptr;
        check(controllerConnection->disconnect(componentConnection), "controller disconnect(component)");
        controllerConnected = false;
        check(componentConnection->disconnect(controllerConnection), "component disconnect(controller)");
        componentConnected = false;
        controllerConnection->release(); controllerConnection = nullptr;
        componentConnection->release(); componentConnection = nullptr;
        check(controller->terminate(), "controller terminate");
        initialized = false;
        controller->release(); controller = nullptr;
    }
};

// Record meaningful audio evidence rather than treating a successful process call as enough.
struct ImpulseResult
{
    float immediate = 0.0f;
    double tailEnergy = 0.0;
    float tailPeak = 0.0f;
    float oppositePeak = 0.0f;
    int tailSamples = 0;
};

// Excite one input and check every sample of both outputs over more than one second.
static ImpulseResult impulse(V::IAudioProcessor& processor, int excitedChannel)
{
    constexpr int blockSize = 256;
    constexpr int blockCount = 188; // 48,128 samples: slightly more than one second.
    std::array<std::array<float, blockSize>, 2> input {}, output {};
    std::array<float*, 2> inputs {input[0].data(), input[1].data()};
    std::array<float*, 2> outputs {output[0].data(), output[1].data()};
    V::AudioBusBuffers inputBus, outputBus;
    inputBus.numChannels = outputBus.numChannels = 2;
    inputBus.channelBuffers32 = inputs.data();
    outputBus.channelBuffers32 = outputs.data();
    V::ProcessData data;
    data.processMode = V::kRealtime;
    data.symbolicSampleSize = V::kSample32;
    data.numSamples = blockSize;
    data.numInputs = data.numOutputs = 1;
    data.inputs = &inputBus;
    data.outputs = &outputBus;

    ImpulseResult result;
    for (int block = 0; block < blockCount; ++block)
    {
        for (auto& channel : input) channel.fill(0.0f);
        // NaNs detect unwritten output samples rather than accidentally passing zeros.
        for (auto& channel : output) channel.fill(std::nanf(""));
        if (block == 0) input[excitedChannel][0] = 0.5f;
        inputBus.silenceFlags = block == 0 ? (S::uint64(1) << (1 - excitedChannel)) : 3;
        outputBus.silenceFlags = 0;
        check(processor.process(data), "process");
        for (int sample = 0; sample < blockSize; ++sample)
        {
            for (int channel = 0; channel < 2; ++channel)
                require(std::isfinite(output[channel][sample]), "Nonfinite or unwritten output");
            const auto value = output[excitedChannel][sample];
            const auto opposite = output[1 - excitedChannel][sample];
            result.oppositePeak = std::max(result.oppositePeak, std::abs(opposite));
            if (block == 0 && sample == 0) result.immediate = value;
            else
            {
                result.tailEnergy += double(value) * value;
                result.tailPeak = std::max(result.tailPeak, std::abs(value));
                if (std::abs(value) > 1.0e-8f) ++result.tailSamples;
            }
        }
    }
    require(result.immediate > 0.2f && result.immediate < 0.5f,
            "Expected an immediate dry component with nonzero default wet mix");
    require(result.tailEnergy > 1.0e-7 && result.tailPeak > 1.0e-5f && result.tailSamples > 100,
            "Expected a substantial nonzero delayed wet tail");
    require(result.oppositePeak < 1.0e-9f, "Stereo isolation failed");
    return result;
}

int main(int argc, char** argv)
{
    try
    {
        require(argc == 2 || (argc == 3 && std::strcmp(argv[2], "--editor") == 0),
                "Usage: Vst3SmokeTests <path-to-native-vst3-binary> [--editor]");
        const auto testEditor = argc == 3;

        // Enter the plug-in module before creating its exported class factory.
        Plugin plugin;
        plugin.library = openLibrary(argv[1]);
        auto entry = symbol<ModuleEntry>(plugin.library, moduleEntryName);
        plugin.exitModule = symbol<bool (*)()>(plugin.library, moduleExitName);
        auto getFactory = symbol<S::IPluginFactory* (PLUGIN_API *)()>(plugin.library, "GetPluginFactory");
       #ifdef _WIN32
        const auto moduleEntered = entry();
       #else
        const auto moduleEntered = entry(plugin.library);
       #endif
        require(moduleEntered, std::string(moduleEntryName) + " returned false");
        plugin.entered = true;
        plugin.factory = getFactory();
        require(plugin.factory != nullptr, "GetPluginFactory returned null");
        S::PFactoryInfo factoryInfo {};
        check(plugin.factory->getFactoryInfo(&factoryInfo), "getFactoryInfo");

        // Identify the audio class through factory metadata and request its real SDK interface.
        bool found = false;
        const auto classes = plugin.factory->countClasses();
        require(classes > 0 && classes < 100, "Unexpected factory class count");
        for (S::int32 index = 0; index < classes; ++index)
        {
            S::PClassInfo info {};
            check(plugin.factory->getClassInfo(index, &info), "getClassInfo");
            std::cout << "Factory class: " << info.name << " [" << info.category << "]\n";
            if (std::strcmp(info.category, kVstAudioEffectClass) != 0) continue;
            require(!found, "Expected exactly one audio component class");
            check(plugin.factory->createInstance(info.cid, V::IComponent_iid,
                                                reinterpret_cast<void**>(&plugin.component)),
                  "createInstance(IComponent)");
            require(plugin.component != nullptr, "Factory produced a null component");
            found = true;
        }
        require(found, "No VST3 audio component class found");
        // JUCE's component initialize explicitly accepts a null host context.
        check(plugin.component->initialize(nullptr), "initialize(nullptr)");
        plugin.initialized = true;
        check(plugin.component->queryInterface(V::IAudioProcessor_iid,
                                               reinterpret_cast<void**>(&plugin.processor)),
              "queryInterface(IAudioProcessor)");
        require(plugin.processor != nullptr, "Missing audio processor interface");
        // Configure the same stereo float signal path used by a normal 48 kHz host.
        require(plugin.component->getBusCount(V::kAudio, V::kInput) == 1
                && plugin.component->getBusCount(V::kAudio, V::kOutput) == 1,
                "Expected one audio input bus and one audio output bus");
        V::SpeakerArrangement stereo = V::SpeakerArr::kStereo;
        check(plugin.processor->setBusArrangements(&stereo, 1, &stereo, 1), "setBusArrangements(stereo)");
        for (const auto direction : {V::kInput, V::kOutput})
        {
            V::BusInfo bus {};
            check(plugin.component->getBusInfo(V::kAudio, direction, 0, bus), "getBusInfo");
            require(bus.channelCount == 2 && bus.busType == V::kMain, "Expected a stereo main bus");
            check(plugin.component->activateBus(V::kAudio, direction, 0, true), "activateBus");
        }
        check(plugin.processor->canProcessSampleSize(V::kSample32), "canProcessSampleSize(float)");
        V::ProcessSetup setup {V::kRealtime, V::kSample32, 256, 48000.0};
        check(plugin.processor->setupProcessing(setup), "setupProcessing");
        check(plugin.component->setActive(true), "setActive(true)");
        plugin.active = true;
        check(plugin.processor->setProcessing(true), "setProcessing(true)");
        plugin.processing = true;
        require(plugin.processor->getLatencySamples() == 0, "Expected zero reported processing latency");
        require(plugin.processor->getTailSamples() > 0, "Expected a declared delay tail");

        // Test both channel directions independently, including the delayed response.
        const auto left = impulse(*plugin.processor, 0);
        // JUCE resets the delay state when processing is stopped, giving a clean right-channel test.
        check(plugin.processor->setProcessing(false), "setProcessing(false) between impulses");
        plugin.processing = false;
        check(plugin.processor->setProcessing(true), "setProcessing(true) between impulses");
        plugin.processing = true;
        const auto right = impulse(*plugin.processor, 1);
        require(std::abs(left.tailEnergy - right.tailEnergy) < 1.0e-10,
                "Left and right impulse responses differ unexpectedly");

        // Optional native GUI construction is additional to the original audio smoke test.
        if (testEditor)
        {
            EditorProbe editor;
            editor.open(plugin);
            editor.shutdown();
        }
        // Verify orderly host shutdown before reporting any passing result.
        plugin.shutdown();
        std::cout << "PASS: factory, component, stereo buses, float processing at 48 kHz, "
                     "zero latency, finite output, wet tails, stereo isolation, and clean shutdown\n"
                  << "Left impulse: dry=" << left.immediate << ", tailEnergy=" << left.tailEnergy
                  << ", tailPeak=" << left.tailPeak << ", tailSamples=" << left.tailSamples
                  << ", oppositePeak=" << left.oppositePeak << '\n'
                  << "Right impulse: dry=" << right.immediate << ", tailEnergy=" << right.tailEnergy
                  << ", tailPeak=" << right.tailPeak << ", tailSamples=" << right.tailSamples
                  << ", oppositePeak=" << right.oppositePeak << '\n';
        if (testEditor)
            std::cout << "PASS: edit-controller creation, bidirectional connection, custom editor construction, "
                         "800 x 600 size, native platform support, and clean editor teardown\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
