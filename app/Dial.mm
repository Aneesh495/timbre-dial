#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>
#include "render.hpp"
#include "live.hpp"
#include <sstream>

namespace {
using namespace dial;
NSColor* ink() { return [NSColor colorWithSRGBRed:.93 green:.95 blue:.97 alpha:1]; }
NSColor* muted() { return [NSColor colorWithSRGBRed:.64 green:.69 blue:.74 alpha:1]; }
NSColor* mint() { return [NSColor colorWithSRGBRed:.35 green:.91 blue:.76 alpha:1]; }
NSColor* coral() { return [NSColor colorWithSRGBRed:1 green:.44 blue:.32 alpha:1]; }
NSString* string(std::string_view value) {
    return [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSUTF8StringEncoding];
}
NSRect box(int x, int y, int w, int h) { return NSMakeRect(x, 720 - y - h, w, h); }
}

@interface Spectrum : NSView
@property(nonatomic) dial::Stats stats;
@end
@implementation Spectrum
- (void)drawRect:(NSRect)rect {
    [[NSColor colorWithWhite:.095 alpha:1] setFill];
    [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:12 yRadius:12] fill];
    const auto stats = self.stats;
    const float width = (self.bounds.size.width - 40) / 64;
    for (int i = 0; i < 64; ++i) {
        const float level = std::clamp(1.f + std::log10(stats.meter.bands[i] + 1e-6f) / 5.f, 0.f, 1.f);
        [[mint() colorWithAlphaComponent:.32 + level * .68] setFill];
        NSRectFill(NSMakeRect(20 + i * width, 22, width - 3, 2 + 80 * level));
    }
    [coral() setFill];
    NSRectFill(NSMakeRect(20, 10, (self.bounds.size.width - 40) * stats.peak, 3));
}
@end

@interface Desk : NSObject<NSApplicationDelegate, NSWindowDelegate>
@end
@implementation Desk {
    NSWindow* window;
    NSView* content;
    NSTextField *status, *numbers, *pitch, *confidence, *tempoValue;
    NSPopUpButton *input, *output, *rate, *block, *bank;
    NSButton *lanes;
    NSButton *start, *arm, *bypass, *record, *stereo, *refresh, *exportButton, *loadButton, *saveButton;
    NSSlider* sliders[parameters.size()];
    NSTextField* values[parameters.size()];
    NSSlider* tempo;
    Spectrum* scope;
    std::unique_ptr<Devices> devices;
    std::unique_ptr<Stream> stream;
    Profile profile;
    std::atomic<bool> cancelled;
    bool rendering, requesting, dirty;
    NSString* recordPath;
    NSTimer* timer;
}

- (NSTextField*)label:(NSString*)title frame:(NSRect)frame size:(int)size color:(NSColor*)color {
    NSTextField* label = [NSTextField labelWithString:title];
    label.font = [NSFont systemFontOfSize:size weight:size > 16 ? NSFontWeightSemibold : NSFontWeightMedium];
    label.textColor = color;
    label.frame = frame;
    label.lineBreakMode = NSLineBreakByTruncatingTail;
    [content addSubview:label];
    return label;
}

- (NSButton*)button:(NSString*)title frame:(NSRect)frame action:(SEL)action key:(NSString*)key {
    NSButton* button = [NSButton buttonWithTitle:title target:self action:action];
    button.frame = frame;
    button.keyEquivalent = key;
    if (key.length) button.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    [content addSubview:button];
    return button;
}

- (NSPopUpButton*)menu:(NSRect)frame name:(NSString*)name {
    NSPopUpButton* menu = [[NSPopUpButton alloc] initWithFrame:frame pullsDown:NO];
    menu.accessibilityLabel = name;
    [content addSubview:menu];
    return menu;
}

- (NSButton*)toggle:(NSString*)title frame:(NSRect)frame action:(SEL)action {
    NSButton* button = [NSButton checkboxWithTitle:title target:self action:action];
    button.frame = frame;
    [content addSubview:button];
    return button;
}

- (void)message:(NSString*)message error:(bool)error {
    status.stringValue = message;
    status.textColor = error ? coral() : mint();
    status.toolTip = message;
}

- (void)sync {
    bool locked = stream || requesting || rendering;
    for (NSControl* control in @[input, output, rate, block, arm, refresh, record, stereo])
        control.enabled = !locked;
    tempo.enabled = !locked && !profile.base.granular;
    start.enabled = !rendering && !requesting && (stream || (arm.state && input.numberOfItems && output.numberOfItems));
    start.title = stream ? @"Stop" : @"Start";
    start.bezelColor = stream ? coral() : mint();
    lanes.enabled = !locked;
    loadButton.enabled = !locked;
    exportButton.enabled = !locked;
    saveButton.enabled = !locked;
    bank.enabled = !rendering && !requesting;
    bypass.enabled = !rendering && !requesting;
    for (size_t i = 0; i < parameters.size(); ++i) {
        const auto& p = parameters[i];
        const bool unsupported = profile.base.granular &&
            (p.name == "formant" || p.name == "breath" || p.name == "robot" ||
             p.name == "harmony" || p.name == "double");
        sliders[i].enabled = !rendering && !requesting && !unsupported;
        sliders[i].floatValue = profile.base.*p.value;
        values[i].stringValue = [NSString stringWithFormat:@"%.2f", sliders[i].floatValue];
    }
    tempo.doubleValue = profile.tempo;
    tempoValue.stringValue = [NSString stringWithFormat:@"%.2f×", profile.tempo];
    bypass.state = profile.base.bypass;
}

- (void)refresh:(id)sender {
    if (stream || requesting || rendering) return;
    arm.state = NSControlStateValueOff;
    [input removeAllItems];
    [output removeAllItems];
    try {
        if (!devices) devices = std::make_unique<Devices>();
        else devices->refresh();
        for (auto& d : devices->list()) {
            NSString* label = [NSString stringWithFormat:@"%d  %@", d.id, string(d.name)];
            if (d.inputs) {
                [input addItemWithTitle:label];
                input.lastItem.tag = d.id;
                if (d.defaultInput) [input selectItem:input.lastItem];
            }
            if (d.outputs) {
                [output addItemWithTitle:label];
                output.lastItem.tag = d.id;
                if (d.defaultOutput) [output selectItem:output.lastItem];
            }
        }
        [self message:@"Idle    •    Input off" error:false];
    } catch (const std::exception& e) {
        [self message:string(e.what()) error:true];
    }
    [self sync];
}

- (void)change:(id)sender {
    if (sender == bank) {
        profile = preset(presets[bank.indexOfSelectedItem].name);
    } else if (sender == bypass) {
        profile.base.bypass = bypass.state;
    } else if (sender == tempo) {
        profile.tempo = tempo.doubleValue;
    } else if (sender != arm) {
        const auto i = [sender tag];
        profile.base.*parameters[i].value = sliders[i].floatValue;
        profile.lanes[i].clear();
    }
    if (stream) dirty = true;

    if (sender == arm) [self message:arm.state ? @"Armed    •    Input off" : @"Idle    •    Input off" error:false];
    [self sync];
}

- (void)selectPreset:(NSMenuItem*)item {
    if (!bank.enabled) return;
    [bank selectItemAtIndex:item.tag];
    [self change:bank];
}

- (void)editLanes:(id)sender {
    if (stream || rendering || requesting) return;
    NSAlert* alert = [NSAlert new];
    alert.messageText = @"Automation lanes";
    alert.informativeText = @"One point per line. Enter a control, seconds and value.\nExample    pitch 0 0    then    pitch 1 4";
    auto field = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 410, 190)];
    field.hasVerticalScroller = YES;
    auto text = [[NSTextView alloc] initWithFrame:field.bounds];
    text.font = [NSFont monospacedSystemFontOfSize:14 weight:NSFontWeightRegular];
    text.richText = NO;
    field.documentView = text;
    NSMutableString* initial = [NSMutableString string];
    for (size_t i = 0; i < parameters.size(); ++i)
        for (const auto& point : profile.lanes[i])
            [initial appendFormat:@"%@ %.17g %.9g\n", string(parameters[i].name), point.seconds, point.value];
    text.string = initial;
    alert.accessoryView = field;
    [alert addButtonWithTitle:@"Apply"];
    [alert addButtonWithTitle:@"Cancel"];
    while ([alert runModal] == NSAlertFirstButtonReturn) {
        try {
            Profile draft;
            draft.base = profile.base;
            draft.tempo = profile.tempo;
            std::istringstream lines(text.string.UTF8String);
            std::string line;
            while (std::getline(lines, line)) {
                if (line.empty()) continue;
                std::istringstream row(line);
                std::string name, extra;
                double time;
                float value;
                if (!(row >> name >> time >> value) || row >> extra)
                    throw std::invalid_argument("Expected control, seconds and value");
                draft.add(name, time, value);
            }
            draft.validate();
            profile = std::move(draft);
            [self message:@"Automation updated    •    Input off" error:false];
            [self sync];
            return;
        } catch (const std::exception& e) { alert.informativeText = string(e.what()); }
    }
}

- (void)finish:(NSString*)reason {
    if (stream) {
        stream->stop();
        if (recordPath && !reason) {
            try { write(recordPath.fileSystemRepresentation, stream->monitor.recording()); }
            catch (const std::exception& e) { reason = string(e.what()); }
        }
        stream.reset();
    }
    recordPath = nil;
    dirty = false;
    arm.state = NSControlStateValueOff;
    record.state = NSControlStateValueOff;
    [self message:reason ? reason : @"Idle    •    Input off" error:reason != nil];
    pitch.stringValue = @"Pitch";
    confidence.stringValue = @"Waiting for signal";
    scope.stats = {};
    scope.needsDisplay = YES;
    [self sync];
}

- (void)openStream {
    requesting = false;
    try {
        Route route{.input=int(input.selectedTag), .output=int(output.selectedTag),
                    .rate=rate.titleOfSelectedItem.intValue, .block=block.titleOfSelectedItem.intValue,
                    .inputs=stereo.state ? 2 : 1, .outputs=2, .consent=bool(arm.state)};
        for (auto& d : devices->list()) if (d.id == route.output) route.outputs = std::min(2, d.outputs);
        stream = std::make_unique<Stream>(route, profile, recordPath ? 60 : 0);
        [self message:recordPath ? @"●  LIVE    •    RECORDING" : @"●  LIVE    •    Monitoring" error:true];
        [self sync];
    } catch (const std::exception& e) { [self finish:string(e.what())]; }
}

- (void)toggleStream:(id)sender {
    if (stream) { [self finish:nil]; return; }
    if (!arm.state || requesting || rendering) return;
    if (record.state) {
        NSSavePanel* panel = NSSavePanel.savePanel;
        panel.nameFieldStringValue = @"Monitor.wav";
        if ([panel runModal] != NSModalResponseOK) return;
        recordPath = panel.URL.path;
        if ([NSFileManager.defaultManager fileExistsAtPath:recordPath]) {
            [self finish:@"Choose a new recording filename"];
            return;
        }
    }
    requesting = true;
    [self sync];
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL allowed) {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!self->requesting) return;
            if (allowed) [self openStream];
            else { self->requesting = false; [self finish:@"Microphone permission denied"]; }
        });
    }];
}

- (void)tick:(NSTimer*)timer {
    if (!stream) return;
    try {
        stream->check();
        if (stream->monitor.done()) { [self finish:nil]; return; }
        if (dirty) dirty = !stream->monitor.update(profile.base);
        Stats s = stream->monitor.poll();
        scope.stats = s;
        scope.needsDisplay = YES;
        pitch.stringValue = s.meter.pitch ? [NSString stringWithFormat:@"%.0f Hz", s.meter.pitch] : @"Unvoiced";
        confidence.stringValue = [NSString stringWithFormat:@"%.0f%% confidence", s.meter.confidence * 100];
        numbers.stringValue = [NSString stringWithFormat:@"%llu frames     %.1f ms host     %d frames DSP     %llu late     %llu dropouts",
            s.frames, s.hostMs, stream->monitor.latency(), s.misses, s.dropouts];
    } catch (const std::exception& e) { [self finish:string(e.what())]; }
}

- (void)file:(NSButton*)sender {
    if (stream || requesting || rendering) return;
    try {
        if (sender == loadButton) {
            NSOpenPanel* panel = NSOpenPanel.openPanel;
            if ([panel runModal] != NSModalResponseOK) return;
            profile = load(panel.URL.fileSystemRepresentation);
            [bank selectItem:nil];
            [self message:@"Profile loaded    •    Input off" error:false];
        } else if (sender == saveButton) {
            NSSavePanel* panel = NSSavePanel.savePanel;
            panel.nameFieldStringValue = @"Voice.dial";
            if ([panel runModal] != NSModalResponseOK) return;
            save(profile, panel.URL.fileSystemRepresentation);
            [self message:@"Profile saved" error:false];
        } else {
            NSOpenPanel* source = NSOpenPanel.openPanel;
            source.message = @"Select a WAV file to process";
            if ([source runModal] != NSModalResponseOK) return;
            NSSavePanel* outputPanel = NSSavePanel.savePanel;
            outputPanel.nameFieldStringValue = @"Processed.wav";
            if ([outputPanel runModal] != NSModalResponseOK) return;
            NSString* from = source.URL.path;
            NSString* to = outputPanel.URL.path;
            Profile snapshot = profile;
            rendering = true;
            cancelled.store(false);
            [self message:@"Rendering WAV    •    Input off" error:false];
            [self sync];
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                NSString* result = nil;
                try {
                    auto audio = render(read(from.fileSystemRepresentation), snapshot, {.cancelled=&self->cancelled});
                    if (!self->cancelled.load()) write(to.fileSystemRepresentation, audio);
                } catch (const std::exception& e) { result = string(e.what()); }
                dispatch_async(dispatch_get_main_queue(), ^{
                    self->rendering = false;
                    [self message:result ? result : @"WAV exported" error:result != nil];
                    [self sync];
                });
            });
        }
    } catch (const std::exception& e) { [self message:string(e.what()) error:true]; }
    [self sync];
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification {
    window = [[NSWindow alloc] initWithContentRect:box(0, 0, 1000, 720)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    window.title = @"Timbre Dial";
    window.delegate = self;
    window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    window.backgroundColor = [NSColor colorWithSRGBRed:.076 green:.086 blue:.099 alpha:1];
    content = window.contentView;
    content.wantsLayer = YES;
    content.layer.backgroundColor = window.backgroundColor.CGColor;
    [self label:@"Timbre Dial" frame:box(26, 19, 215, 34) size:26 color:ink()];
    status = [self label:@"" frame:box(244, 26, 350, 24) size:14 color:mint()];
    bank = [self menu:box(606, 21, 160, 30) name:@"Preset"];
    for (auto& preset : presets) [bank addItemWithTitle:string(preset.name)];
    NSMenuItem* presetMenu = [NSMenuItem new];
    presetMenu.submenu = [[NSMenu alloc] initWithTitle:@"Presets"];
    [NSApp.mainMenu addItem:presetMenu];
    for (int i = 0; i < int(presets.size()); ++i) {
        NSMenuItem* item = [presetMenu.submenu addItemWithTitle:string(presets[i].name)
            action:@selector(selectPreset:) keyEquivalent:@""];
        item.tag = i;
        item.target = self;
        item.keyEquivalent = [NSString stringWithFormat:@"%d", i + 1];
        item.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    }
    bank.target = self;
    bank.action = @selector(change:);
    loadButton = [self button:@"Load" frame:box(776, 21, 90, 30) action:@selector(file:) key:@"o"];
    saveButton = [self button:@"Save" frame:box(876, 21, 98, 30) action:@selector(file:) key:@"s"];
    scope = [[Spectrum alloc] initWithFrame:box(26, 72, 948, 168)];
    [content addSubview:scope];
    pitch = [self label:@"Pitch" frame:box(46, 86, 160, 32) size:22 color:ink()];
    confidence = [self label:@"Waiting for signal" frame:box(208, 93, 172, 20) size:13 color:muted()];
    numbers = [self label:@"0 frames" frame:box(380, 93, 570, 20) size:13 color:muted()];
    numbers.alignment = NSTextAlignmentRight;
    for (size_t i = 0; i < parameters.size(); ++i) {
        const auto& p = parameters[i];
        int x = i < 7 ? 26 : 514;
        int y = 266 + (i % 7) * 40;
        auto name = string(p.name).capitalizedString;
        if (p.name == "deess") name = @"De-ess";
        if (p.name == "pitch" || p.name == "formant" || p.name == "interval")
            name = [name stringByAppendingString:@"  st"];
        if (p.name == "gate" || p.name == "gain" || p.name == "resonance")
            name = [name stringByAppendingString:@"  dB"];
        [self label:name frame:box(x, y, 134, 23) size:14 color:ink()];
        sliders[i] = [NSSlider sliderWithValue:0 minValue:p.low maxValue:p.high target:self action:@selector(change:)];
        sliders[i].frame = box(x + 135, y - 2, 245, 26);
        sliders[i].tag = i;
        sliders[i].accessibilityLabel = name;
        [content addSubview:sliders[i]];
        values[i] = [self label:@"" frame:box(x + 382, y, 76, 23) size:14 color:mint()];
        values[i].alignment = NSTextAlignmentRight;
        values[i].font = [NSFont monospacedDigitSystemFontOfSize:14 weight:NSFontWeightRegular];
    }
    [self label:@"File tempo" frame:box(26, 551, 131, 23) size:14 color:ink()];
    tempo = [NSSlider sliderWithValue:1 minValue:.5 maxValue:2 target:self action:@selector(change:)];
    tempo.frame = box(161, 549, 245, 26);
    tempo.accessibilityLabel = @"File tempo";
    [content addSubview:tempo];
    tempoValue = [self label:@"" frame:box(410, 551, 74, 23) size:14 color:mint()];
    tempoValue.alignment = NSTextAlignmentRight;
    bypass = [self toggle:@"Bypass" frame:box(514, 551, 123, 24) action:@selector(change:)];
    bypass.keyEquivalent = @"b";
    bypass.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    lanes = [self button:@"Lanes…" frame:box(642, 545, 132, 32) action:@selector(editLanes:) key:@"l"];
    exportButton = [self button:@"Process WAV…" frame:box(788, 545, 186, 32) action:@selector(file:) key:@"e"];
    [self label:@"Input" frame:box(26, 598, 100, 20) size:12 color:muted()];
    [self label:@"Destination" frame:box(313, 598, 130, 20) size:12 color:muted()];
    [self label:@"Rate  Hz" frame:box(602, 598, 110, 20) size:12 color:muted()];
    [self label:@"Buffer  frames" frame:box(730, 598, 118, 20) size:12 color:muted()];
    input = [self menu:box(26, 620, 275, 30) name:@"Input device"];
    output = [self menu:box(313, 620, 275, 30) name:@"Output device"];
    rate = [self menu:box(602, 620, 114, 30) name:@"Sample rate"];
    block = [self menu:box(730, 620, 119, 30) name:@"Buffer frames"];
    [rate addItemsWithTitles:@[@"48000", @"44100", @"24000", @"16000", @"96000"]];
    [block addItemsWithTitles:@[@"256", @"128", @"512", @"1024", @"64", @"2048"]];
    refresh = [self button:@"Refresh" frame:box(862, 620, 112, 30) action:@selector(refresh:) key:@"r"];
    arm = [self toggle:@"Arm input" frame:box(26, 667, 138, 24) action:@selector(change:)];
    stereo = [self toggle:@"Stereo input" frame:box(178, 667, 151, 24) action:nil];
    record = [self toggle:@"Record output (up to 60 s)" frame:box(345, 667, 275, 24) action:nil];
    start = [self button:@"Start" frame:box(788, 660, 186, 36) action:@selector(toggleStream:) key:@"\r"];
    [self refresh:nil];
    NSArray<NSString*>* args = NSProcessInfo.processInfo.arguments;
    if (args.count == 3 && [args[1] isEqual:@"--exercise"]) {
        if (start.enabled || arm.state || stream) exit(2);
        [self toggleStream:nil];
        if (requesting || stream) exit(2);
        arm.state = NSControlStateValueOn;
        [self change:arm];
        if (stream || requesting || ![status.stringValue containsString:@"Input off"]) exit(2);
        [self finish:nil];
        if (arm.state || record.state || start.enabled) exit(2);
        [bank selectItemAtIndex:2];
        [self change:bank];
        sliders[0].floatValue = 3;
        [self change:sliders[0]];
        auto audio = render(demo(), profile);
        write(args[2].fileSystemRepresentation, audio);
        exit(0);
    }
    [window center];
    [window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    timer = [NSTimer scheduledTimerWithTimeInterval:.04 target:self selector:@selector(tick:) userInfo:nil repeats:YES];
    if (args.count == 3 && [args[1] isEqual:@"--snapshot"]) {
        [window display];
        NSBitmapImageRep* bitmap = [content bitmapImageRepForCachingDisplayInRect:content.bounds];
        [content cacheDisplayInRect:content.bounds toBitmapImageRep:bitmap];
        NSImage* image = [[NSImage alloc] initWithSize:content.bounds.size];
        [image lockFocus];
        [window.backgroundColor setFill];
        NSRectFill(content.bounds);
        [bitmap drawInRect:content.bounds];
        [image unlockFocus];
        NSData* data = [[NSBitmapImageRep imageRepWithData:image.TIFFRepresentation]
            representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        exit([data writeToFile:args[2] options:NSDataWritingWithoutOverwriting error:nil] ? 0 : 1);
    }
}

- (void)windowWillClose:(NSNotification*)note {
    requesting = false;
    cancelled.store(true);
    [timer invalidate];
    [self finish:nil];
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app { return YES; }
@end

int main() {
    @autoreleasepool {
        NSApplication* app = NSApplication.sharedApplication;
        app.activationPolicy = NSApplicationActivationPolicyRegular;
        Desk* desk = [Desk new];
        app.delegate = desk;
        NSMenu* main = [NSMenu new];
        NSMenuItem* root = [NSMenuItem new];
        [main addItem:root];
        root.submenu = [NSMenu new];
        [root.submenu addItemWithTitle:@"Quit Timbre Dial" action:@selector(terminate:) keyEquivalent:@"q"];
        app.mainMenu = main;
        [app run];
    }
}
