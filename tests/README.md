# Headless tests του Engine (Linux)
Τρέχουν τον πραγματικό `Engine` με ψεύτικα plugins, χωρίς ήχο/συσκευές. Δεν μπαίνουν στο CMake build της εφαρμογής.
Μία φορά: μεταγλώττιση JUCE modules σε `/home/claude/flowtest` (build.sh, + juce_*.cpp wrappers, SheenBidi .c, rec.o, linkstub.o, cd.o). Μετά: `run.sh`.
Δεν ελέγχουν Mac / S88 / iPad / πραγματικά plugins.
