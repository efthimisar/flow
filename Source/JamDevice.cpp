// ΠΡΟΣΟΧΗ: όπως το KeyLights.cpp, το IOKit μπαίνει μόνο εδώ (το "Point" του MacTypes.h συγκρούεται με το juce::Point).
#include "JamDevice.h"
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

#if JUCE_MAC
 #include <IOKit/hid/IOHIDLib.h>
#endif

struct JamDevice::Impl
{
    static constexpr int nk = 53, np = 80, ns = 88;
    std::array<uint8_t, nk + np + ns> lights {};
    std::mutex m;                       // lights, dirty, force, quit
    std::condition_variable cv;
    std::array<bool, 3> dirty {};
    bool quit = false;
    std::thread writer;
    std::atomic<bool> connected { false };
#if JUCE_MAC
    IOHIDManagerRef manager = nullptr;
    std::mutex devLock;                 // η συσκευή δεν φεύγει στη μέση μιας εγγραφής
    IOHIDDeviceRef dev = nullptr;
    bool exclusive = false;
    uint8_t buf[512] = {};

    IOReturn write (uint8_t id, const uint8_t* data, int n)
    {
        uint8_t r[96]; r[0] = id; std::memcpy (r + 1, data, (size_t) n);
        const std::lock_guard<std::mutex> l (devLock);
        return dev == nullptr ? kIOReturnNoDevice : IOHIDDeviceSetReport (dev, kIOHIDReportTypeOutput, id, r, n + 1);
    }
#else
    int write (uint8_t, const uint8_t*, int) { return 0; }
#endif

    // στέλνει ό,τι άλλαξε· κάθε 2 δευτερόλεπτα όλα, γιατί ένα άλλο πρόγραμμα μπορεί να έχει γράψει πάνω τους
    void run()
    {
        static constexpr int from[3] { 0, nk, nk + np }, size[3] { nk, np, ns };
        for (;;)
        {
            std::array<uint8_t, nk + np + ns> x; std::array<bool, 3> d; bool last;
            {
                std::unique_lock<std::mutex> l (m);
                const bool woke = cv.wait_for (l, std::chrono::seconds (2), [this] { return quit || dirty[0] || dirty[1] || dirty[2]; });
                if (! woke) dirty.fill (true);
                last = quit;
                if (last) { lights.fill (0); dirty.fill (true); }
                x = lights; d = dirty; dirty.fill (false);
            }
            if (connected.load())
                for (int i = 0; i < 3; ++i) if (d[(size_t) i]) write ((uint8_t) (0x80 + i), x.data() + from[i], size[i]);
            if (last) return;
        }
    }
    void force() { { const std::lock_guard<std::mutex> l (m); dirty.fill (true); } cv.notify_one(); }
};

JamDevice::JamDevice() : impl (new Impl) {}
JamDevice::~JamDevice() { onConnection = nullptr; stop(); }
bool JamDevice::isConnected() const { return impl->connected.load(); }

void JamDevice::setLights (const uint8_t* k, const uint8_t* p, const uint8_t* s)
{
    if (! running) return;
    {
        const std::lock_guard<std::mutex> l (impl->m);
        auto put = [&] (int i, const uint8_t* src, int at, int n)
        {
            if (std::memcmp (impl->lights.data() + at, src, (size_t) n) == 0) return;
            std::memcpy (impl->lights.data() + at, src, (size_t) n); impl->dirty[(size_t) i] = true;
        };
        put (0, k, 0, Impl::nk); put (1, p, Impl::nk, Impl::np); put (2, s, Impl::nk + Impl::np, Impl::ns);
    }
    impl->cv.notify_one();
}

// τα πρώτα reports πλήκτρων γράφονται στο Flow-log, για έλεγχο της πρώτης δοκιμής
void JamDevice::handleInput (const uint8_t* data, int len, unsigned reportId)
{
    if (data == nullptr || len <= 0) return;
    if (reportId == 0x01 && logged < 200 && logger)
    {
        ++logged;
        juce::String hex; for (int i = 0; i < juce::jmin (len, 17); ++i) hex << juce::String::toHexString (data[i]).paddedLeft ('0', 2) << " ";
        logger ("Jam in: len " + juce::String (len) + " | " + hex);
    }
    if (onReport) onReport (data, len);
}

#if JUCE_MAC
static void jamInput (void* ctx, IOReturn, void*, IOHIDReportType, uint32_t id, uint8_t* report, CFIndex len)
{
    static_cast<JamDevice*> (ctx)->handleInput (report, (int) len, (unsigned) id);
}
#endif

bool JamDevice::start()
{
    if (running) return true;
#if JUCE_MAC
    impl->manager = IOHIDManagerCreate (kCFAllocatorDefault, kIOHIDOptionsTypeNone);
    if (impl->manager == nullptr) { status = "IOHIDManagerCreate failed"; return false; }
    int vid = 0x17cc, pid = 0x1500;
    CFNumberRef v = CFNumberCreate (kCFAllocatorDefault, kCFNumberIntType, &vid), p = CFNumberCreate (kCFAllocatorDefault, kCFNumberIntType, &pid);
    CFMutableDictionaryRef match = CFDictionaryCreateMutable (kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue (match, CFSTR (kIOHIDVendorIDKey), v); CFDictionarySetValue (match, CFSTR (kIOHIDProductIDKey), p);
    CFRelease (v); CFRelease (p);
    IOHIDManagerSetDeviceMatching (impl->manager, match);
    CFRelease (match);

    logged = 0; running = true; impl->quit = false;
    impl->writer = std::thread ([this] { impl->run(); });
    // καλούνται από το κύριο run loop, και για μια συσκευή που είναι ήδη συνδεδεμένη
    IOHIDManagerRegisterDeviceMatchingCallback (impl->manager, [] (void* ctx, IOReturn, void*, IOHIDDeviceRef d)
    {
        auto* me = static_cast<JamDevice*> (ctx); auto& x = *me->impl;
        {
            const std::lock_guard<std::mutex> l (x.devLock);
            if (x.dev != nullptr) return;
            // αποκλειστικά για το Flow: το λογισμικό της Maschine δεν διαβάζει πλήκτρα και δεν γράφει φωτάκια όσο το κρατάμε. Αν δεν γίνεται, μαζί με τους άλλους
            IOReturn o = IOHIDDeviceOpen (d, kIOHIDOptionsTypeSeizeDevice);
            x.exclusive = o == kIOReturnSuccess;
            if (! x.exclusive)
            {
                const auto why = juce::String::toHexString ((int) o);
                IOHIDDeviceClose (d, kIOHIDOptionsTypeNone);
                o = IOHIDDeviceOpen (d, kIOHIDOptionsTypeNone);
                if (me->logger) me->logger ("Jam: exclusive open refused (0x" + why + ")");
            }
            if (o != kIOReturnSuccess)
            {
                IOHIDDeviceClose (d, kIOHIDOptionsTypeNone);
                me->status = "cannot open the Maschine Jam: 0x" + juce::String::toHexString ((int) o);
                if (me->logger) me->logger ("Jam: " + me->status);
                return;
            }
            x.dev = d; CFRetain (d);
        }
        IOHIDDeviceRegisterInputReportCallback (d, x.buf, (CFIndex) sizeof (x.buf), jamInput, me);
        x.connected = true; x.force();
        if (me->logger) me->logger (x.exclusive ? "Jam: connected, only for Flow" : "Jam: connected, shared with other software");
        if (me->onConnection) me->onConnection (true);
    }, this);
    IOHIDManagerRegisterDeviceRemovalCallback (impl->manager, [] (void* ctx, IOReturn, void*, IOHIDDeviceRef d)
    {
        auto* me = static_cast<JamDevice*> (ctx); auto& x = *me->impl;
        {
            const std::lock_guard<std::mutex> l (x.devLock);
            if (x.dev != d) return;
            x.connected = false; CFRelease (x.dev); x.dev = nullptr;
        }
        if (me->logger) me->logger ("Jam: disconnected");
        if (me->onConnection) me->onConnection (false);
    }, this);
    IOHIDManagerScheduleWithRunLoop (impl->manager, CFRunLoopGetMain(), kCFRunLoopDefaultMode);
    status = "waiting for the Maschine Jam";   // ο manager δεν ανοίγει τίποτα μόνος του: κάθε συσκευή ανοίγει στο callback πιο πάνω
    return true;
#else
    status = "macOS only";
    return false;
#endif
}

void JamDevice::stop()
{
    if (impl->writer.joinable())
    {
        { const std::lock_guard<std::mutex> l (impl->m); impl->quit = true; }
        impl->cv.notify_one(); impl->writer.join();
    }
#if JUCE_MAC
    if (impl->manager != nullptr)
    {
        IOHIDManagerRegisterDeviceMatchingCallback (impl->manager, nullptr, nullptr);
        IOHIDManagerRegisterDeviceRemovalCallback (impl->manager, nullptr, nullptr);
        if (impl->dev != nullptr)
        {
            IOHIDDeviceRegisterInputReportCallback (impl->dev, impl->buf, (CFIndex) sizeof (impl->buf), nullptr, nullptr);
            IOHIDDeviceClose (impl->dev, kIOHIDOptionsTypeNone);   // από εδώ και πέρα το ξαναβρίσκουν τα άλλα προγράμματα
            CFRelease (impl->dev); impl->dev = nullptr;
        }
        IOHIDManagerUnscheduleFromRunLoop (impl->manager, CFRunLoopGetMain(), kCFRunLoopDefaultMode);
        CFRelease (impl->manager); impl->manager = nullptr;
    }
#endif
    const bool was = impl->connected.exchange (false);
    running = false;
    if (was && onConnection) onConnection (false);
}
