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
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cctype>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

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
    void open(Plugin& plugin, bool createEditor = true)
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

        if (!createEditor) return;

        // JUCE constructs the actual AudioProcessorEditor and its attachments in createView.
        // This verifies construction and native embedding support without attaching a window.
        view = controller->createView(V::ViewType::kEditor);
        require(view != nullptr, "createView(editor) returned null");
        S::ViewRect bounds {};
        check(view->getSize(&bounds), "editor getSize");
        require(bounds.right - bounds.left == 1100 && bounds.bottom - bounds.top == 820,
                "Expected custom editor dimensions 1100 x 820; received "
                    + std::to_string(bounds.right - bounds.left) + " x "
                    + std::to_string(bounds.bottom - bounds.top));
       #ifdef _WIN32
        const auto platform = S::kPlatformTypeHWND;
       #else
        const auto platform = S::kPlatformTypeX11EmbedWindowID;
       #endif
        check(view->isPlatformTypeSupported(platform), "editor isPlatformTypeSupported(native)");
        std::cout << "Editor: custom view constructed, 1100 x 820, platform=" << platform
                  << ", parameters=" << controller->getParameterCount() << '\n';
    }

    // Check normal teardown results; the destructor still protects partially completed setup.
    void shutdown()
    {
        if (view) { view->release(); view = nullptr; }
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

// These stack-owned SDK host objects expose real automation and MIDI input queues.
// The plug-in may reference them only during process(), matching the VST3 contract.
template <typename Interface>
class HostInterface : public Interface
{
public:
    S::uint32 PLUGIN_API addRef() override { return ++references; }
    S::uint32 PLUGIN_API release() override { return --references; }
protected:
    S::tresult query(const S::TUID requested, const S::TUID own, void** result)
    {
        if (std::memcmp(requested, own, 16) == 0 || std::memcmp(requested, S::FUnknown_iid, 16) == 0)
        {
            *result = static_cast<Interface*>(this);
            addRef();
            return S::kResultOk;
        }
        *result = nullptr;
        return S::kNoInterface;
    }
private:
    S::uint32 references = 1;
};

class ParameterQueue final : public HostInterface<V::IParamValueQueue>
{
public:
    V::ParamID id = 0;
    std::vector<std::pair<S::int32, V::ParamValue>> points;
    S::tresult PLUGIN_API queryInterface(const S::TUID iid, void** result) override
    { return query(iid, V::IParamValueQueue_iid, result); }
    V::ParamID PLUGIN_API getParameterId() override { return id; }
    S::int32 PLUGIN_API getPointCount() override { return static_cast<S::int32>(points.size()); }
    S::tresult PLUGIN_API getPoint(S::int32 index, S::int32& offset, V::ParamValue& value) override
    {
        if (index < 0 || index >= getPointCount()) return S::kInvalidArgument;
        offset = points[static_cast<size_t>(index)].first;
        value = points[static_cast<size_t>(index)].second;
        return S::kResultOk;
    }
    S::tresult PLUGIN_API addPoint(S::int32 offset, V::ParamValue value, S::int32& index) override
    {
        index = getPointCount();
        points.emplace_back(offset, value);
        return S::kResultOk;
    }
};

class ParameterChanges final : public HostInterface<V::IParameterChanges>
{
public:
    std::vector<ParameterQueue> queues;
    S::tresult PLUGIN_API queryInterface(const S::TUID iid, void** result) override
    { return query(iid, V::IParameterChanges_iid, result); }
    S::int32 PLUGIN_API getParameterCount() override { return static_cast<S::int32>(queues.size()); }
    V::IParamValueQueue* PLUGIN_API getParameterData(S::int32 index) override
    { return index >= 0 && index < getParameterCount() ? &queues[static_cast<size_t>(index)] : nullptr; }
    V::IParamValueQueue* PLUGIN_API addParameterData(const V::ParamID& id, S::int32& index) override
    {
        for (size_t i = 0; i < queues.size(); ++i)
            if (queues[i].id == id) { index = static_cast<S::int32>(i); return &queues[i]; }
        index = getParameterCount();
        queues.emplace_back();
        queues.back().id = id;
        return &queues.back();
    }
};

class EventList final : public HostInterface<V::IEventList>
{
public:
    std::vector<V::Event> events;
    S::tresult PLUGIN_API queryInterface(const S::TUID iid, void** result) override
    { return query(iid, V::IEventList_iid, result); }
    S::int32 PLUGIN_API getEventCount() override { return static_cast<S::int32>(events.size()); }
    S::tresult PLUGIN_API getEvent(S::int32 index, V::Event& event) override
    {
        if (index < 0 || index >= getEventCount()) return S::kInvalidArgument;
        event = events[static_cast<size_t>(index)];
        return S::kResultOk;
    }
    S::tresult PLUGIN_API addEvent(V::Event& event) override
    { events.push_back(event); return S::kResultOk; }
};

// Look up published parameter metadata instead of depending on JUCE's hashed IDs.
static std::string canonical(const std::string& text)
{
    std::string result;
    for (const auto character : text)
        if (std::isalnum(static_cast<unsigned char>(character)))
            result += static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    return result;
}

static V::ParamID parameterId(V::IEditController& controller, const char* title)
{
    std::string available;
    for (S::int32 index = 0; index < controller.getParameterCount(); ++index)
    {
        V::ParameterInfo info {};
        check(controller.getParameterInfo(index, info), "getParameterInfo");
        std::string name;
        for (const auto character : info.title)
        {
            if (character == 0) break;
            name += static_cast<char>(character);
        }
        if (canonical(name) == canonical(title)) return info.id;
        available += name + "; ";
    }
    throw std::runtime_error(std::string("Missing parameter '") + title + "'; available: " + available);
}

static void addParameter(ParameterChanges& changes, V::IEditController& controller,
                         const char* title, double plainValue)
{
    const auto id = parameterId(controller, title);
    V::ParameterInfo info {};
    bool found = false;
    for (S::int32 i = 0; i < controller.getParameterCount(); ++i)
    {
        check(controller.getParameterInfo(i, info), "get parameter conversion metadata");
        if (info.id == id) { found = true; break; }
    }
    require(found, std::string("Missing conversion metadata for ") + title);

    // JUCE advertises normalized VST3 plain values, so plainParamToNormalized is
    // deliberately identity. Its text conversion knows the real engineering range.
    V::String128 text {};
    if (info.stepCount > 0)
    {
        // This effect's discrete controls are zero-based choices and toggles.
        require(plainValue >= 0 && plainValue <= info.stepCount, "Discrete test value outside parameter range");
        check(controller.getParamStringByValue(id, plainValue / info.stepCount, text), "get discrete parameter text");
    }
    else
    {
        const auto numeric = std::to_string(plainValue);
        for (size_t i = 0; i < numeric.size() && i + 1 < 128; ++i)
            text[i] = static_cast<V::TChar>(numeric[i]);
    }
    V::ParamValue normalized = 0;
    check(controller.getParamValueByString(id, text, normalized), "convert parameter engineering text");
    require(normalized >= 0 && normalized <= 1, "Parameter text produced invalid normalized value");
    S::int32 index = 0;
    auto* queue = changes.addParameterData(id, index);
    check(queue->addPoint(0, normalized, index), "add parameter point");
}

static V::Event noteEvent(int sample, int pitch, bool on)
{
    V::Event event {};
    event.busIndex = 0;
    event.sampleOffset = sample;
    event.type = on ? V::Event::kNoteOnEvent : V::Event::kNoteOffEvent;
    if (on) event.noteOn = {0, static_cast<S::int16>(pitch), 0.0f, 1.0f, 0, pitch};
    else event.noteOff = {0, static_cast<S::int16>(pitch), 0.0f, pitch, 0.0f};
    return event;
}

constexpr int midiImpulseSample = 12288; // Allow previous note transitions to settle before measuring tuning.

// Reset transport and deliver automation through the audio processor's real input queue.
// A low-amplitude impulse keeps the spectral checks below the feedback limiter's knee.
static std::vector<float> renderMidi(Plugin& plugin, V::IEditController& controller,
                                     int mode, const std::vector<V::Event>& events,
                                     bool continuous = false)
{
    check(plugin.processor->setProcessing(false), "MIDI reset processing(false)");
    plugin.processing = false;
    check(plugin.processor->setProcessing(true), "MIDI reset processing(true)");
    plugin.processing = true;
    ParameterChanges changes;
    addParameter(changes, controller, "MIDI mode", mode);
    addParameter(changes, controller, "Root", 0);
    addParameter(changes, controller, "Scale", 1);
    addParameter(changes, controller, "Chord", 0);
    addParameter(changes, controller, "Octaves down", 0);
    addParameter(changes, controller, "Octave lock", 0);
    addParameter(changes, controller, "Detune", 0);
    addParameter(changes, controller, "Wet mix", 1);
    addParameter(changes, controller, "Pink noise", 0);
    addParameter(changes, controller, "Scale lock", 1);
    addParameter(changes, controller, "Sync", 0);
    addParameter(changes, controller, "Stereo", 0);
    addParameter(changes, controller, "Pan to detune", 0);
    addParameter(changes, controller, "Dry enabled", 0);
    addParameter(changes, controller, "Link feedback", 0);
    addParameter(changes, controller, "Link levels", 0);
    for (int voice = 1; voice <= 3; ++voice)
    {
        const auto prefix = "Delay " + std::to_string(voice);
        addParameter(changes, controller, (prefix + " pitch").c_str(), 0);
        addParameter(changes, controller, (prefix + " feedback").c_str(), 0.9);
        addParameter(changes, controller, (prefix + " level").c_str(), voice == 1 ? 1 : 0);
        addParameter(changes, controller, (prefix + " pan").c_str(), 0);
    }

    constexpr int blockSize = 256;
    constexpr int totalSamples = 32768;
    std::vector<float> result(totalSamples);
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
    for (int start = 0; start < totalSamples; start += blockSize)
    {
        for (auto& channel : input) channel.fill(0.0f);
        if (continuous)
            for (int sample = 0; sample < blockSize; ++sample)
                input[0][sample] = static_cast<float>(0.08 * std::sin((start + sample) * 0.031)
                                                   + 0.04 * std::sin((start + sample) * 0.117));
        else if (start <= midiImpulseSample && midiImpulseSample < start + blockSize)
            input[0][static_cast<size_t>(midiImpulseSample - start)] = 0.1f;
        EventList blockEvents;
        for (auto event : events)
            if (event.sampleOffset >= start && event.sampleOffset < start + blockSize)
            {
                event.sampleOffset -= start;
                check(blockEvents.addEvent(event), "add MIDI event");
            }
        data.inputEvents = &blockEvents;
        data.inputParameterChanges = start == 0 ? &changes : nullptr;
        inputBus.silenceFlags = continuous || start == midiImpulseSample ? 2 : 3;
        outputBus.silenceFlags = 0;
        for (auto& channel : output) channel.fill(std::nanf(""));
        check(plugin.processor->process(data), "MIDI audio process");
        for (int sample = 0; sample < blockSize; ++sample)
        {
            require(std::isfinite(output[0][sample]) && std::isfinite(output[1][sample]),
                    "MIDI rendering produced nonfinite/unwritten audio");
            require(std::abs(output[1][sample]) < 1.0e-9f, "MIDI processing leaked left audio to right");
            result[static_cast<size_t>(start + sample)] = output[0][sample];
        }
    }
    return result;
}

// Evaluate the recorded audio itself: a successful MIDI process call is insufficient.
static double magnitudeAt(const std::vector<float>& signal, double frequency)
{
    constexpr double pi = 3.14159265358979323846;
    const auto step = std::polar(1.0, -2.0 * pi * frequency / 48000.0);
    std::complex<double> rotation {1.0, 0.0}, sum {};
    for (size_t index = midiImpulseSample; index < signal.size(); ++index)
    {
        sum += double(signal[index]) * rotation;
        rotation *= step;
    }
    return std::abs(sum);
}

static void requireResonance(const std::vector<float>& signal, double frequency, const char* description)
{
    const auto target = magnitudeAt(signal, frequency);
    const auto lower = magnitudeAt(signal, frequency * 0.95);
    const auto upper = magnitudeAt(signal, frequency * 1.05);
    require(target > 0.001, std::string(description) + " produced no measurable tuned response");
    require(target > lower * 1.15 && target > upper * 1.15,
            std::string(description) + " did not resonate at " + std::to_string(frequency)
                + " Hz (target=" + std::to_string(target) + ", below=" + std::to_string(lower)
                + ", above=" + std::to_string(upper) + ")");
    // A comb has strong harmonics: also prove this is the requested fundamental,
    // rather than accepting an octave-low error whose second harmonic happens to match.
    for (const auto divisor : {2.0, 3.0})
        require(target > magnitudeAt(signal, frequency / divisor) * 1.5,
                std::string(description) + " matched a harmonic instead of the requested fundamental");
}

static void testMidiControl(Plugin& plugin)
{
    require(plugin.component->getBusCount(V::kEvent, V::kInput) >= 1,
            "The audio effect must advertise a MIDI input event bus");
    check(plugin.component->activateBus(V::kEvent, V::kInput, 0, true), "activate MIDI event bus");
    EditorProbe controller;
    controller.open(plugin, false);
    const std::vector<V::Event> heldA {noteEvent(0, 57, true)};
    requireResonance(renderMidi(plugin, *controller.controller, 0, heldA), 261.625565, "MIDI Off/manual C4");
    requireResonance(renderMidi(plugin, *controller.controller, 1, heldA), 440.0, "MIDI Root/A key");
    requireResonance(renderMidi(plugin, *controller.controller, 2, heldA), 220.0, "MIDI All/A3");

    // An event in the middle of a later block must not influence earlier samples.
    constexpr int eventSample = 16 * 256 + 117;
    const auto reference = renderMidi(plugin, *controller.controller, 2, {}, true);
    const auto changed = renderMidi(plugin, *controller.controller, 2, {noteEvent(eventSample, 57, true)}, true);
    require(std::equal(reference.begin(), reference.begin() + eventSample, changed.begin()),
            "MIDI note affected audio before its sample offset");
    double difference = 0.0;
    for (size_t index = eventSample; index < reference.size(); ++index)
        difference += std::abs(double(reference[index]) - changed[index]);
    require(difference > 0.1, "MIDI event did not change audio after its sample offset");

    // Last-held-note priority must return to the older note, then to the manual key.
    const std::vector<V::Event> fallback {noteEvent(0, 69, true), noteEvent(1024, 57, true), noteEvent(2048, 57, false)};
    requireResonance(renderMidi(plugin, *controller.controller, 2, fallback), 440.0, "MIDI previous-held-note fallback");
    auto released = fallback;
    released.push_back(noteEvent(3072, 69, false));
    requireResonance(renderMidi(plugin, *controller.controller, 2, released), 261.625565, "MIDI final release/manual fallback");
    controller.shutdown();
    std::cout << "PASS: MIDI event bus, real parameter automation, Off/Root/All rendered tuning, "
                 "sample-offset causality, held-note priority, and release fallback\n";
}

int main(int argc, char** argv)
{
    try
    {
        require(argc == 2 || (argc == 3 && (std::strcmp(argv[2], "--editor") == 0
                                                     || std::strcmp(argv[2], "--midi") == 0)),
                "Usage: Vst3SmokeTests <path-to-native-vst3-binary> [--editor|--midi]");
        const auto testEditor = argc == 3 && std::strcmp(argv[2], "--editor") == 0;
        const auto testMidi = argc == 3 && std::strcmp(argv[2], "--midi") == 0;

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
        if (testMidi)
            testMidiControl(plugin);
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
                         "1100 x 820 size, native platform support, and clean editor teardown\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
