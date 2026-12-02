// Natiu.mm - Natiu.h al Mac (Cocoa i CoreGraphics). Compilat amb ARC (CMakeLists.txt).
#import <Cocoa/Cocoa.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#import <SystemConfiguration/SystemConfiguration.h>
#include <dlfcn.h>
#include <unistd.h>
#include "Natiu.h"

namespace
{
NSString* ns (const juce::String& s) { return [NSString stringWithUTF8String: s.toRawUTF8()]; }
NSRunningApplication* appOf (int pid)
{
    if (pid <= 0 || pid == getpid()) return nil;
    return [NSRunningApplication runningApplicationWithProcessIdentifier: pid];
}
}

// (el clic a la icona del Dock: l'Apple Event 'rapp')
@interface CLMReopenHandler : NSObject
@property (nonatomic) std::function<void()> fn;
- (void) handle: (NSAppleEventDescriptor*) event reply: (NSAppleEventDescriptor*) reply;
@end
@implementation CLMReopenHandler
- (void) handle: (NSAppleEventDescriptor*) event reply: (NSAppleEventDescriptor*) reply
{
    (void) event; (void) reply;
    if (self.fn) self.fn();
}
@end

// El nom d'aquest Mac a la xarxa local, sense ".local" (el de Bonjour: Configuració del Sistema -> General -> Compartir ->
// Nom local). Link.h: clink::networkName
std::string macNomXarxa()
{
    CFStringRef n = SCDynamicStoreCopyLocalHostName (nullptr);
    if (n == nullptr) return {};
    char buf[256] = {};
    const bool ok = CFStringGetCString (n, buf, sizeof (buf), kCFStringEncodingUTF8);
    CFRelease (n);
    return ok ? std::string (buf) : std::string();
}

namespace natiu
{
int processId() { return (int) getpid(); }

// ---- Portar una app al davant -------------------------------------------------------------------------------------
void yieldTo (int pid)
{
    if (@available (macOS 14.0, *))
        if (NSRunningApplication* a = appOf (pid)) [NSApp yieldActivationToApplication: a];
}
void activateApp (int pid)
{
    NSRunningApplication* a = appOf (pid);
    if (a == nil) return;
    if (@available (macOS 14.0, *)) [a activateFromApplication: [NSRunningApplication currentApplication] options: 0];
    else
    {
       #pragma clang diagnostic push
       #pragma clang diagnostic ignored "-Wdeprecated-declarations"
        [a activateWithOptions: NSApplicationActivateIgnoringOtherApps];
       #pragma clang diagnostic pop
    }
}
void activateSelf()
{
    if (@available (macOS 14.0, *)) [NSApp activate];
    else
    {
       #pragma clang diagnostic push
       #pragma clang diagnostic ignored "-Wdeprecated-declarations"
        [NSApp activateIgnoringOtherApps: YES];
       #pragma clang diagnostic pop
    }
}
int frontmostPid() { return (int) [NSWorkspace sharedWorkspace].frontmostApplication.processIdentifier; }
juce::String frontmostName() { NSString* n = [NSWorkspace sharedWorkspace].frontmostApplication.localizedName; return n != nil ? juce::String::fromUTF8 (n.UTF8String) : juce::String(); }
bool launchApp (const juce::File& app, const juce::StringArray& args, bool activate)
{
    if (! app.exists()) return false;
    NSWorkspaceOpenConfiguration* cfg = [NSWorkspaceOpenConfiguration configuration];
    cfg.activates = activate;
    NSMutableArray* a = [NSMutableArray array];
    for (const auto& s : args) [a addObject: ns (s)];
    cfg.arguments = a;
    [[NSWorkspace sharedWorkspace] openApplicationAtURL: [NSURL fileURLWithPath: ns (app.getFullPathName())]
                                          configuration: cfg completionHandler: nil];
    return true;
}
void onReopen (std::function<void()> f)
{
    static CLMReopenHandler* handler = nil;
    if (handler == nil) handler = [CLMReopenHandler new];
    handler.fn = std::move (f);
    // (després d'engegar: l'app instal·la el seu en acabar d'arrencar, i el d'aquí ha de ser l'últim)
    juce::Timer::callAfterDelay (500, []
    {
        [[NSAppleEventManager sharedAppleEventManager] setEventHandler: handler andSelector: @selector (handle:reply:)
                                                         forEventClass: 'aevt' andEventID: 'rapp'];
    });
}

// ---- Les finestres d'aquesta app ------------------------------------------------------------------------------------
std::vector<Win> ownWindows()
{
    std::vector<Win> v;
    CFArrayRef list = CGWindowListCopyWindowInfo (kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
    if (list == nullptr) return v;
    const int me = (int) getpid();
    for (NSDictionary* d in (__bridge NSArray*) list)
    {
        if ([d[(__bridge id) kCGWindowOwnerPID] intValue] != me) continue;
        if ([d[(__bridge id) kCGWindowAlpha] floatValue] <= 0.0f) continue;
        CGRect r;
        if (! CGRectMakeWithDictionaryRepresentation ((__bridge CFDictionaryRef) d[(__bridge id) kCGWindowBounds], &r)) continue;
        Win w;
        w.id = [d[(__bridge id) kCGWindowNumber] unsignedIntValue];
        w.bounds = { (int) std::lround (r.origin.x), (int) std::lround (r.origin.y), (int) std::lround (r.size.width), (int) std::lround (r.size.height) };
        w.layer = [d[(__bridge id) kCGWindowLayer] intValue];
        if (! w.bounds.isEmpty()) v.push_back (w);
    }
    CFRelease (list);
    return v;
}

// La imatge d'una finestra: CGWindowListCreateImage (uns 2 ms; Apple la dona per obsoleta, però a macOS 26 hi és i
// funciona: es busca en engegar, perquè no es pot cridar directament). Si no hi fos, ScreenCaptureKit (macOS 14.4 o
// més; les finestres de l'app mateixa, també sense permís), que és més lent (uns 20 ms).
namespace
{
using CreateImageFn = CGImageRef (*) (CGRect, CGWindowListOption, CGWindowID, CGWindowImageOption);
CreateImageFn createImageFn()
{
    static const CreateImageFn fn = (CreateImageFn) dlsym (RTLD_DEFAULT, "CGWindowListCreateImage");
    return fn;
}
CGImageRef captureKit (uint32_t id)
{
    if (@available (macOS 14.4, *))
    {
        __block CGImageRef out = nullptr;
        dispatch_semaphore_t done = dispatch_semaphore_create (0);
        [SCShareableContent getCurrentProcessShareableContentWithCompletionHandler: ^(SCShareableContent* content, NSError*)
        {
            SCWindow* w = nil;
            for (SCWindow* x in content.windows) if (x.windowID == id) w = x;
            if (w == nil) { dispatch_semaphore_signal (done); return; }
            SCContentFilter* f = [[SCContentFilter alloc] initWithDesktopIndependentWindow: w];
            SCStreamConfiguration* cfg = [SCStreamConfiguration new];
            cfg.width = (size_t) std::lround (w.frame.size.width * f.pointPixelScale);
            cfg.height = (size_t) std::lround (w.frame.size.height * f.pointPixelScale);
            cfg.ignoreShadowsSingleWindow = YES;
            cfg.showsCursor = NO;
            [SCScreenshotManager captureImageWithFilter: f configuration: cfg completionHandler: ^(CGImageRef img, NSError*)
            {
                if (img != nullptr) out = CGImageRetain (img);
                dispatch_semaphore_signal (done);
            }];
        }];
        dispatch_semaphore_wait (done, dispatch_time (DISPATCH_TIME_NOW, 500 * NSEC_PER_MSEC));
        return out;
    }
    return nullptr;
}
} // namespace

juce::Image grab (uint32_t id)
{
    CGImageRef img = nullptr;
    if (auto fn = createImageFn()) img = fn (CGRectNull, kCGWindowListOptionIncludingWindow, (CGWindowID) id, kCGWindowImageBoundsIgnoreFraming);
    else img = captureKit (id);
    if (img == nullptr) return {};
    const int w = (int) CGImageGetWidth (img), h = (int) CGImageGetHeight (img);
    juce::Image out;
    if (w > 1 && h > 1)
    {
        out = juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType());
        juce::Image::BitmapData bd (out, juce::Image::BitmapData::writeOnly);
        CGColorSpaceRef cs = CGColorSpaceCreateWithName (kCGColorSpaceSRGB);
        CGContextRef ctx = CGBitmapContextCreate (bd.data, (size_t) w, (size_t) h, 8, (size_t) bd.lineStride, cs,
                                                  (CGBitmapInfo) kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
        if (ctx != nullptr)
        {
            // (els racons arrodonits de la finestra: el fons fosc, no transparent)
            CGContextSetRGBFillColor (ctx, 0.11, 0.11, 0.12, 1.0);
            CGContextFillRect (ctx, CGRectMake (0, 0, w, h));
            CGContextDrawImage (ctx, CGRectMake (0, 0, w, h), img);
            CGContextRelease (ctx);
        }
        CGColorSpaceRelease (cs);
    }
    CGImageRelease (img);
    return out;
}

uint32_t windowOf (juce::Component& c)
{
    auto* peer = c.getPeer();
    if (peer == nullptr) return 0;
    NSView* v = (__bridge NSView*) peer->getNativeHandle();
    return v != nil && v.window != nil ? (uint32_t) v.window.windowNumber : 0;
}

// ---- El ratolí i el teclat ------------------------------------------------------------------------------------------
// El ratolí va directament a la vista que hi ha sota (hitTest), no a la finestra: la finestra d'una app que no és
// l'activa es menja el primer clic (només l'activaria). Si la vista, en el clic, fa el seu propi bucle (els controls
// de Cocoa, com NSSlider, esperen la resta amb nextEventMatchingMask), el que ve després va a la cua de l'app.
// El cursor de debò també es mou on és el ratolí (com un escriptori remot): n'hi ha que no miren l'esdeveniment sinó on
// és el cursor (els menús desplegables de JUCE, el ratolí per sobre d'un control...).
namespace
{
__weak NSView* downView = nil;                 // la vista del clic (rep l'arrossegar i el deixar anar)
int nest = 0;                                  // > 0: som dins del clic d'una vista (el seu bucle)
float lastX = 0, lastY = 0;
NSInteger eventNumber = 0;

NSEventModifierFlags flagsOf (int m)
{
    NSEventModifierFlags f = 0;
    if (m & ModShift) f |= NSEventModifierFlagShift;
    if (m & ModCtrl)  f |= NSEventModifierFlagControl;
    if (m & ModAlt)   f |= NSEventModifierFlagOption;
    if (m & ModCmd)   f |= NSEventModifierFlagCommand;
    return f;
}
NSEventType mouseType (int type, int button)
{
    if (type == Down) return button == 1 ? NSEventTypeRightMouseDown : button == 2 ? NSEventTypeOtherMouseDown : NSEventTypeLeftMouseDown;
    if (type == Up)   return button == 1 ? NSEventTypeRightMouseUp : button == 2 ? NSEventTypeOtherMouseUp : NSEventTypeLeftMouseUp;
    if (type == Drag) return button == 1 ? NSEventTypeRightMouseDragged : button == 2 ? NSEventTypeOtherMouseDragged : NSEventTypeLeftMouseDragged;
    return NSEventTypeMouseMoved;
}
// Un esdeveniment del ratolí a la finestra, amb el moviment (n'hi ha que el fan servir: deltaX / deltaY)
NSEvent* mouseEvent (NSEventType t, NSPoint loc, NSWindow* win, const Input& e, double dx, double dy)
{
    const bool pressed = t != NSEventTypeMouseMoved && t != NSEventTypeLeftMouseUp && t != NSEventTypeRightMouseUp && t != NSEventTypeOtherMouseUp;
    NSEvent* ev = [NSEvent mouseEventWithType: t location: loc modifierFlags: flagsOf (e.mods) timestamp: [NSProcessInfo processInfo].systemUptime
                                 windowNumber: win.windowNumber context: nil eventNumber: ++eventNumber clickCount: std::max (1, e.clicks)
                                     pressure: pressed ? 1.0f : 0.0f];
    if (ev == nil || (dx == 0.0 && dy == 0.0 && e.button != 2)) return ev;
    CGEventRef c = CGEventCreateCopy (ev.CGEvent);
    if (c == nullptr) return ev;
    CGEventSetIntegerValueField (c, kCGMouseEventDeltaX, (int64_t) std::lround (dx));
    CGEventSetIntegerValueField (c, kCGMouseEventDeltaY, (int64_t) std::lround (dy));
    if (e.button == 2) CGEventSetIntegerValueField (c, kCGMouseEventButtonNumber, 2);
    NSEvent* out = [NSEvent eventWithCGEvent: c];
    CFRelease (c);
    return out != nil ? out : ev;
}
// Les tecles especials: el codi de tecla del Mac i el caràcter que porta l'esdeveniment
struct SpecialKey { const char* name; unsigned short code; unichar ch; };
const SpecialKey specials[] = {
    { "return", 36, '\r' }, { "tab", 48, '\t' }, { "space", 49, ' ' }, { "backspace", 51, 0x7f }, { "escape", 53, 0x1b },
    { "delete", 117, NSDeleteFunctionKey }, { "left", 123, NSLeftArrowFunctionKey }, { "right", 124, NSRightArrowFunctionKey },
    { "down", 125, NSDownArrowFunctionKey }, { "up", 126, NSUpArrowFunctionKey }, { "home", 115, NSHomeFunctionKey },
    { "end", 119, NSEndFunctionKey }, { "pageup", 116, NSPageUpFunctionKey }, { "pagedown", 121, NSPageDownFunctionKey },
    { "f1", 122, NSF1FunctionKey }, { "f2", 120, NSF2FunctionKey }, { "f3", 99, NSF3FunctionKey }, { "f4", 118, NSF4FunctionKey },
    { "f5", 96, NSF5FunctionKey }, { "f6", 97, NSF6FunctionKey }, { "f7", 98, NSF7FunctionKey }, { "f8", 100, NSF8FunctionKey },
    { "f9", 101, NSF9FunctionKey }, { "f10", 109, NSF10FunctionKey }, { "f11", 103, NSF11FunctionKey }, { "f12", 111, NSF12FunctionKey },
};
// (el teclat americà: el codi de cada caràcter; n'hi ha que miren el codi i no el caràcter)
unsigned short codeOf (juce::juce_wchar c)
{
    static const char* row = "asdfhgzxcv\0bqweryt123465=97-80]ou[ip\0lj'k;\\,/nm.\0\0`";
    c = juce::CharacterFunctions::toLowerCase (c);
    for (int i = 0; i < 51; ++i) if (row[i] != 0 && (juce::juce_wchar) row[i] == c) return (unsigned short) i;
    return 10;                                                        // (una tecla que no fa res: la del § dels ISO)
}
} // namespace

void inject (uint32_t id, float top, const Input& e)
{
    NSWindow* win = [NSApp windowWithWindowNumber: (NSInteger) id];
    if (win == nil) return;
    const NSRect fr = win.frame;
    const NSPoint loc = NSMakePoint (e.x, fr.size.height - (e.y + top));
    NSView* root = win.contentView.superview != nil ? win.contentView.superview : win.contentView;
    const double dx = e.x - lastX, dy = e.y - lastY;
    if (e.type != Key && e.type != Wheel) { lastX = e.x; lastY = e.y; }
    if ((e.type == Down || e.type == Drag || e.type == Up || e.type == Move || e.type == Wheel)
        && NSPointInRect (loc, NSMakeRect (0, 0, fr.size.width, fr.size.height)))             // (només dins la finestra)
    {
        const NSPoint sp = [win convertPointToScreen: loc];
        const CGFloat screenH = NSMaxY (NSScreen.screens.firstObject.frame);
        CGWarpMouseCursorPosition (CGPointMake (sp.x, screenH - sp.y));
    }

    switch (e.type)
    {
        case Down:
        {
            NSView* v = [root hitTest: loc];
            if (v == nil) return;
            downView = v;
            NSEvent* ev = mouseEvent (mouseType (Down, e.button), loc, win, e, 0, 0);
            ++nest;
            if (e.button == 1) [v rightMouseDown: ev];
            else if (e.button == 2) [v otherMouseDown: ev];
            else [v mouseDown: ev];
            --nest;
            return;
        }
        case Drag:
        case Up:
        {
            NSEvent* ev = mouseEvent (mouseType (e.type, e.button), loc, win, e, dx, dy);
            if (nest > 0) { [NSApp postEvent: ev atStart: NO]; return; }     // (la vista és en el seu bucle)
            NSView* v = downView != nil ? downView : [root hitTest: loc];
            if (v == nil) return;
            if (e.type == Drag)
            {
                if (e.button == 1) [v rightMouseDragged: ev]; else if (e.button == 2) [v otherMouseDragged: ev]; else [v mouseDragged: ev];
            }
            else
            {
                if (e.button == 1) [v rightMouseUp: ev]; else if (e.button == 2) [v otherMouseUp: ev]; else [v mouseUp: ev];
                downView = nil;
            }
            return;
        }
        case Move:
        case Exit:
        {
            // (sortir: un moviment fora de la finestra, perquè la vista sàpiga que ja no hi és)
            const NSPoint at = e.type == Exit ? NSMakePoint (-50, -50) : loc;
            NSView* v = [root hitTest: loc];
            if (v == nil) return;
            [v mouseMoved: mouseEvent (NSEventTypeMouseMoved, at, win, e, dx, dy)];
            return;
        }
        case Wheel:
        {
            NSView* v = [root hitTest: loc];
            if (v == nil) return;
            // un moviment a la finestra (que porta la finestra i el lloc), convertit en roda
            NSEvent* base = mouseEvent (NSEventTypeMouseMoved, loc, win, e, 0, 0);
            CGEventRef c = base != nil ? CGEventCreateCopy (base.CGEvent) : nullptr;
            if (c == nullptr) return;
            CGEventSetType (c, kCGEventScrollWheel);
            if (e.smooth)
            {
                CGEventSetIntegerValueField (c, kCGScrollWheelEventIsContinuous, 1);
                CGEventSetIntegerValueField (c, kCGScrollWheelEventPointDeltaAxis1, (int64_t) std::lround (e.dy * 512.0));
                CGEventSetIntegerValueField (c, kCGScrollWheelEventPointDeltaAxis2, (int64_t) std::lround (e.dx * 512.0));
                CGEventSetDoubleValueField (c, kCGScrollWheelEventFixedPtDeltaAxis1, e.dy * 512.0 / 10.0);
                CGEventSetDoubleValueField (c, kCGScrollWheelEventFixedPtDeltaAxis2, e.dx * 512.0 / 10.0);
            }
            else
            {
                const double ly = e.dy * 25.6, lx = e.dx * 25.6;                     // (línies: JUCE en fa 10 / 256)
                CGEventSetIntegerValueField (c, kCGScrollWheelEventIsContinuous, 0);
                CGEventSetIntegerValueField (c, kCGScrollWheelEventDeltaAxis1, (int64_t) (ly > 0 ? std::ceil (ly) : std::floor (ly)));
                CGEventSetIntegerValueField (c, kCGScrollWheelEventDeltaAxis2, (int64_t) (lx > 0 ? std::ceil (lx) : std::floor (lx)));
                CGEventSetDoubleValueField (c, kCGScrollWheelEventFixedPtDeltaAxis1, ly);
                CGEventSetDoubleValueField (c, kCGScrollWheelEventFixedPtDeltaAxis2, lx);
            }
            NSEvent* ev = [NSEvent eventWithCGEvent: c];
            CFRelease (c);
            if (ev != nil) [v scrollWheel: ev];
            return;
        }
        case Key:
        {
            NSResponder* r = win.firstResponder != nil ? win.firstResponder : win;
            unsigned short code = 0;
            NSString* chars = nil;
            for (const auto& k : specials)
                if (e.key == k.name) { code = k.code; chars = [NSString stringWithCharacters: &k.ch length: 1]; }
            if (chars == nil)
            {
                if (e.text.isEmpty()) return;
                chars = ns (e.text);
                code = codeOf (e.text[0]);
            }
            NSString* plain = (e.mods & ModShift) != 0 ? chars.lowercaseString : chars;
            for (NSEventType t : { NSEventTypeKeyDown, NSEventTypeKeyUp })
            {
                NSEvent* ev = [NSEvent keyEventWithType: t location: NSZeroPoint modifierFlags: flagsOf (e.mods)
                                              timestamp: [NSProcessInfo processInfo].systemUptime windowNumber: win.windowNumber context: nil
                                             characters: chars charactersIgnoringModifiers: plain isARepeat: NO keyCode: code];
                if (ev == nil) continue;
                if (t == NSEventTypeKeyDown)
                {
                    if ((e.mods & ModCmd) != 0 && [r respondsToSelector: @selector (performKeyEquivalent:)]
                        && [(NSView*) r performKeyEquivalent: ev]) return;
                    [r keyDown: ev];
                }
                else [r keyUp: ev];
            }
            return;
        }
        default: return;
    }
}
} // namespace natiu
