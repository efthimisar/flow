#pragma once

#include <juce_core/juce_core.h>
#include <functional>
#include <memory>

// Ανιχνευτής για το Native Instruments Maschine Jam (USB HID, μόνο ανάγνωση). Δεν στέλνει τίποτα στη συσκευή.
// Γράφει στο Flow-log: τις συσκευές NI που βρέθηκαν (όνομα, pid, usage) και κάθε αλλαγή στα HID reports του Jam
// (ποια bytes άλλαξαν), ώστε να χαρτογραφηθούν pads, κουμπιά και λωρίδες αφής. Δεν έχει δοκιμαστεί σε πραγματικό Jam.
class JamProbe
{
public:
    JamProbe();
    ~JamProbe();

    bool start();
    void stop();
    bool isOn() const { return active; }
    juce::String getStatus() const { return status; }
    void setLogger (std::function<void (const juce::String&)> f) { logger = std::move (f); }
    void logInput (int iface, const uint8_t* data, int len, unsigned reportId);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    bool active = false;
    juce::String status;
    std::function<void (const juce::String&)> logger;
    juce::uint32 windowMs = 0;
    int windowCount = 0, totalLogged = 0;
};
