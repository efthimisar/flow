#pragma once
#include <juce_core/juce_core.h>
#include <functional>
#include <memory>

// Η σύνδεση USB (HID) με το Maschine Jam: διαβάζει τα reports των πλήκτρων και γράφει τα φωτάκια. Τι σημαίνουν το ξέρει το JamControl.
// Βρίσκει μόνη της τη συσκευή όποτε μπει ή βγει από το USB. Δεν έχει δοκιμαστεί σε πραγματικό Jam.
class JamDevice
{
public:
    JamDevice();
    ~JamDevice();

    bool start();
    void stop();                       // σβήνει τα φωτάκια και αφήνει τη συσκευή
    bool isOn() const { return running; }
    bool isConnected() const;
    juce::String getStatus() const { return status; }

    std::function<void (const juce::String&)> logger;
    std::function<void (const uint8_t*, int)> onReport;   // message thread, με το id στο byte 0
    std::function<void (bool)> onConnection;              // message thread

    // νέα εικόνα για τα φωτάκια· στέλνεται από δικό της thread, ώστε το USB να μην κρατάει ποτέ την οθόνη
    void setLights (const uint8_t* keys53, const uint8_t* pads80, const uint8_t* strips88);

    void handleInput (const uint8_t* data, int len, unsigned reportId);
    struct Impl;
private:
    std::unique_ptr<Impl> impl;
    bool running = false;
    int logged = 0;
    juce::String status;
};
