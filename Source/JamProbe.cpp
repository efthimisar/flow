// ΠΡΟΣΟΧΗ: όπως το KeyLights.cpp, το IOKit μπαίνει μόνο εδώ (το "Point" του MacTypes.h συγκρούεται με το juce::Point).
#include "JamProbe.h"
#include <map>
#include <vector>

#if JUCE_MAC
 #include <IOKit/hid/IOHIDLib.h>
#endif

#if JUCE_MAC
struct JamDev
{
    JamProbe* owner = nullptr;
    int iface = 0;
    IOHIDDeviceRef dev = nullptr;
    uint8_t buf[512] = {};
};
#endif

struct JamProbe::Impl
{
#if JUCE_MAC
    IOHIDManagerRef manager = nullptr;
    std::vector<std::unique_ptr<JamDev>> devs;
    std::map<unsigned, std::vector<uint8_t>> last;   // τελευταίο report ανά (iface, reportId)
#endif
};

JamProbe::JamProbe() : impl (new Impl) {}
JamProbe::~JamProbe() { stop(); }

#if JUCE_MAC
static int jamIntProp (IOHIDDeviceRef d, CFStringRef key)
{
    int v = 0;
    if (auto ref = (CFNumberRef) IOHIDDeviceGetProperty (d, key))
        CFNumberGetValue (ref, kCFNumberIntType, &v);
    return v;
}

static juce::String jamStrProp (IOHIDDeviceRef d, CFStringRef key)
{
    if (auto ref = (CFStringRef) IOHIDDeviceGetProperty (d, key))
        if (CFGetTypeID (ref) == CFStringGetTypeID())
            return juce::String::fromCFString (ref);
    return {};
}

static void jamInputCb (void* ctx, IOReturn, void*, IOHIDReportType, uint32_t reportID, uint8_t* report, CFIndex len)
{
    if (auto* d = static_cast<JamDev*> (ctx))
        if (d->owner != nullptr) d->owner->logInput (d->iface, report, (int) len, (unsigned) reportID);
}
#endif

bool JamProbe::start()
{
#if JUCE_MAC
    if (active) return true;
    status = {};
    totalLogged = 0; windowCount = 0; windowMs = 0;

    impl->manager = IOHIDManagerCreate (kCFAllocatorDefault, kIOHIDOptionsTypeNone);
    if (impl->manager == nullptr) { status = "IOHIDManagerCreate failed"; return false; }

    int vid = 0x17cc;
    CFNumberRef vnum = CFNumberCreate (kCFAllocatorDefault, kCFNumberIntType, &vid);
    CFMutableDictionaryRef match = CFDictionaryCreateMutable (kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue (match, CFSTR (kIOHIDVendorIDKey), vnum);
    CFRelease (vnum);
    IOHIDManagerSetDeviceMatching (impl->manager, match);
    CFRelease (match);

    if (IOHIDManagerOpen (impl->manager, kIOHIDOptionsTypeNone) != kIOReturnSuccess)
    {
        status = "IOHIDManagerOpen failed (Input Monitoring permission?)";
        stop();
        return false;
    }

    CFSetRef set = IOHIDManagerCopyDevices (impl->manager);
    if (set == nullptr || CFSetGetCount (set) == 0)
    {
        if (set != nullptr) CFRelease (set);
        status = "no Native Instruments USB device";
        stop();
        return false;
    }

    const CFIndex n = CFSetGetCount (set);
    std::vector<const void*> list ((size_t) n);
    CFSetGetValues (set, list.data());

    int opened = 0;
    for (CFIndex i = 0; i < n; ++i)
    {
        auto d = (IOHIDDeviceRef) list[(size_t) i];
        const int pid = jamIntProp (d, CFSTR (kIOHIDProductIDKey));
        const auto name = jamStrProp (d, CFSTR (kIOHIDProductKey));
        const bool isJam = name.containsIgnoreCase ("jam") || pid == 0x1500;
        if (logger)
            logger ("Jam probe: NI device '" + name + "' pid 0x" + juce::String::toHexString (pid)
                    + " usagePage 0x" + juce::String::toHexString (jamIntProp (d, CFSTR (kIOHIDPrimaryUsagePageKey)))
                    + " usage 0x" + juce::String::toHexString (jamIntProp (d, CFSTR (kIOHIDPrimaryUsageKey)))
                    + " maxIn " + juce::String (jamIntProp (d, CFSTR (kIOHIDMaxInputReportSizeKey)))
                    + " maxOut " + juce::String (jamIntProp (d, CFSTR (kIOHIDMaxOutputReportSizeKey)))
                    + (isJam ? "  <- Maschine Jam" : ""));
        if (! isJam) continue;
        if (IOHIDDeviceOpen (d, kIOHIDOptionsTypeNone) != kIOReturnSuccess)
        {
            if (logger) logger ("Jam probe: could not open this interface");
            continue;
        }
        auto jd = std::make_unique<JamDev>();
        jd->owner = this; jd->iface = opened++; jd->dev = d;
        CFRetain (d);
        IOHIDDeviceRegisterInputReportCallback (d, jd->buf, (CFIndex) sizeof (jd->buf), jamInputCb, jd.get());
        IOHIDDeviceScheduleWithRunLoop (d, CFRunLoopGetMain(), kCFRunLoopDefaultMode);
        impl->devs.push_back (std::move (jd));
    }
    CFRelease (set);

    if (opened == 0) { status = "Maschine Jam not found"; stop(); return false; }
    active = true;
    status = "listening on " + juce::String (opened) + " interface(s)";
    return true;
#else
    status = "macOS only";
    return false;
#endif
}

void JamProbe::stop()
{
#if JUCE_MAC
    for (auto& jd : impl->devs)
    {
        IOHIDDeviceRegisterInputReportCallback (jd->dev, jd->buf, (CFIndex) sizeof (jd->buf), nullptr, nullptr);
        IOHIDDeviceUnscheduleFromRunLoop (jd->dev, CFRunLoopGetMain(), kCFRunLoopDefaultMode);
        IOHIDDeviceClose (jd->dev, kIOHIDOptionsTypeNone);
        CFRelease (jd->dev);
    }
    impl->devs.clear();
    impl->last.clear();
    if (impl->manager != nullptr)
    {
        IOHIDManagerClose (impl->manager, kIOHIDOptionsTypeNone);
        CFRelease (impl->manager);
        impl->manager = nullptr;
    }
#endif
    active = false;
}

// μια γραμμή στο Flow-log για κάθε αλλαγή· μέχρι 30 γραμμές το δευτερόλεπτο και 800 συνολικά (οι λωρίδες αφής στέλνουν πολλά)
void JamProbe::logInput (int iface, const uint8_t* data, int len, unsigned reportId)
{
#if JUCE_MAC
    if (! logger || data == nullptr || len <= 0) return;
    const auto key = ((unsigned) iface << 16) | (reportId & 0xffffu);
    auto& prev = impl->last[key];
    juce::String changed;
    const bool first = prev.empty();
    for (int i = 0; i < len; ++i)
    {
        const int old = i < (int) prev.size() ? prev[(size_t) i] : -1;
        if (old != data[i]) changed << " " << i << ":" << (old < 0 ? juce::String ("-") : juce::String::toHexString (old)) << ">" << juce::String::toHexString (data[i]);
    }
    prev.assign (data, data + len);
    if (changed.isEmpty() && ! first) return;

    const auto now = juce::Time::getMillisecondCounter();
    if (now - windowMs > 1000) { windowMs = now; windowCount = 0; }
    if (windowCount >= 30 || totalLogged >= 800)
    {
        if (totalLogged == 800) { logger ("Jam probe: log limit reached (800 lines); restart Flow to log again"); ++totalLogged; }
        return;
    }
    ++windowCount; ++totalLogged;

    juce::String hex;
    for (int i = 0; i < juce::jmin (len, 48); ++i) hex << juce::String::toHexString (data[i]).paddedLeft ('0', 2) << (i + 1 < juce::jmin (len, 48) ? " " : "");
    logger ("Jam in[" + juce::String (iface) + "] id 0x" + juce::String::toHexString ((int) reportId) + " len " + juce::String (len)
            + (first ? " FIRST" : " changed" + changed) + " | " + hex);
#else
    juce::ignoreUnused (iface, data, len, reportId);
#endif
}
