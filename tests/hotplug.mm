#import <Foundation/Foundation.h>
#import <CoreAudio/CoreAudio.h>
#include "live.hpp"
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace dial;
using namespace std::chrono_literals;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

NSString* deviceUID(NSString* name) {
    AudioObjectPropertyAddress address{kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal,
                                       kAudioObjectPropertyElementMain};
    UInt32 bytes = 0;
    check(!AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &address, 0, nullptr, &bytes),
          "device list unavailable");
    std::vector<AudioDeviceID> list(bytes / sizeof(AudioDeviceID));
    check(!AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &bytes, list.data()),
          "device enumeration failed");
    auto read = [&](AudioDeviceID device, AudioObjectPropertySelector key) {
        address.mSelector = key;
        CFStringRef text = nullptr;
        UInt32 size = sizeof(text);
        if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &text)) return (NSString*)nil;
        return (__bridge_transfer NSString*)text;
    };
    for (auto device : list)
        if ([read(device, kAudioObjectPropertyName) isEqualToString:name])
            return read(device, kAudioDevicePropertyDeviceUID);
    throw std::runtime_error("missing named endpoint");
}

struct Endpoint {
    AudioObjectID id = kAudioObjectUnknown;
    NSString* label = [@"Timbre test " stringByAppendingString:NSUUID.UUID.UUIDString];

    explicit Endpoint(NSString* source) {
        auto* config = @{
            @kAudioAggregateDeviceNameKey: label,
            @kAudioAggregateDeviceUIDKey: NSUUID.UUID.UUIDString,
            @kAudioAggregateDeviceIsPrivateKey: @1,
            @kAudioAggregateDeviceMainSubDeviceKey: source,
            @kAudioAggregateDeviceSubDeviceListKey: @[@{@kAudioSubDeviceUIDKey: source}]
        };
        check(!AudioHardwareCreateAggregateDevice((__bridge CFDictionaryRef)config, &id),
              "private aggregate creation failed");
    }
    ~Endpoint() { if (id) AudioHardwareDestroyAggregateDevice(id); }
    void remove() {
        check(!AudioHardwareDestroyAggregateDevice(id), "private device removal failed");
        id = kAudioObjectUnknown;
    }
    Route route(Devices& devices) {
        for (int step = 0; step < 20; ++step) {
            std::this_thread::sleep_for(50ms);
            devices.refresh();
            for (auto& d : devices.list()) {
                if (d.name == label.UTF8String && d.inputs && d.outputs)
                    return {.input=d.id, .output=d.id, .rate=48000, .block=256,
                            .inputs=1, .outputs=1, .consent=true};
            }
        }
        throw std::runtime_error("private endpoint unavailable");
    }
};

void waitForAudio(Stream& stream) {
    for (int i = 0; i < 50; ++i) {
        std::this_thread::sleep_for(20ms);
        stream.check();
        if (stream.monitor.count() >= 12000) return;
    }
    throw std::runtime_error("empty stream");
}

void exercise() {
    NSString* virtualUID = deviceUID(@"Microsoft Teams Audio");
    Devices devices;
    Endpoint original(virtualUID);
    const auto route = original.route(devices);
    Stream stream(route, {}, 0, true);
    waitForAudio(stream);
    std::cout << "private duplex frames " << stream.monitor.count() << std::endl;
    original.remove();
    std::string fault;
    for (int i = 0; i < 50 && fault.empty(); ++i) {
        std::this_thread::sleep_for(20ms);
        try { stream.check(); } catch (const std::runtime_error& e) { fault = e.what(); }
    }
    stream.stop();
    check(!fault.empty(), "removal did not stop the stream");
    std::cout << "removed: " << fault << std::endl;
    devices.refresh();
    for (auto& d : devices.list()) check(d.name != original.label.UTF8String, "stale route");
    Endpoint replacement(virtualUID);
    const auto next = replacement.route(devices);
    Stream again(next, {}, 0, true);
    waitForAudio(again);
    const auto frames = again.monitor.count();
    again.stop();
    check(again.monitor.done() && !again.monitor.failed(), "replacement failed");
    std::cout << "rearmed frames " << frames << std::endl;
    replacement.remove();
}
}

int main(int argc, char** argv) {
    @autoreleasepool {
        if (argc != 3 || std::string_view(argv[1]) != "--arm" || std::string_view(argv[2]) != "yes")
            return 2;
        try { exercise(); }
        catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 3; }
    }
}
