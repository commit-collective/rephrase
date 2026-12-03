// The MIDI mapping: reading the file, and what an action sends.
#include "midi/MidiMap.h"

#include <cstdio>
#include <string>
#include <vector>

namespace
{
int failures = 0;
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (! (x))                                                                                                     \
        {                                                                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                   \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

void testInputSelector()
{
    midi::MidiMap map;
    std::vector<std::string> errors;
    map.parse("# the input selector\ninput.select cc channel=16 controller=102 value=arg-1 out=din\n", errors);
    CHECK(errors.empty() && map.size() == 1);
    std::vector<midi::MappedMessage> out;
    map.fire("input.select", 3, out);
    CHECK(out.size() == 1 && out[0].port == "din" && out[0].size == 3);
    CHECK(out[0].bytes[0] == 0xBF && out[0].bytes[1] == 102 && out[0].bytes[2] == 2);
    out.clear();
    map.fire("play", 1, out);
    CHECK(out.empty());
}

void testTypesAndValues()
{
    midi::MidiMap map;
    std::vector<std::string> errors;
    map.parse("play note channel=1 note=60 velocity=127\r\n"
              "play pc channel=2 program=5 out=all\n"
              "enc.1 cc channel=1 controller=10 value=arg+64 out=usb-b\n",
              errors);
    CHECK(errors.empty() && map.size() == 3);
    std::vector<midi::MappedMessage> out;
    map.fire("play", 1, out);
    CHECK(out.size() == 2);
    CHECK(out[0].bytes[0] == 0x90 && out[0].bytes[1] == 60 && out[0].bytes[2] == 127 && out[0].port.empty());
    CHECK(out[1].size == 2 && out[1].bytes[0] == 0xC1 && out[1].bytes[1] == 5 && out[1].port.empty());
    out.clear();
    map.fire("enc.1", -2, out);
    CHECK(out.size() == 1 && out[0].bytes[2] == 62 && out[0].port == "usb-b");
    out.clear();
    map.fire("enc.1", 100, out); // clamped
    CHECK(out.size() == 1 && out[0].bytes[2] == 127);
}

void testBadLines()
{
    midi::MidiMap map;
    std::vector<std::string> errors;
    map.parse("a cc channel=17 controller=1 value=0\n"
              "b cc channel=1 value=0\n"
              "c sysex channel=1 value=0\n"
              "d cc channel=1 controller=1 value=x\n"
              "e\n"
              "f cc channel=1 controller=1 value=1 colour=red\n"
              "g cc channel=1 controller=1 value=1\n",
              errors);
    CHECK(errors.size() == 6 && map.size() == 1);
    CHECK(errors[0].rfind("line 1:", 0) == 0);
}

// The example in the repository reads without an error and maps the input selector.
void testExample()
{
    std::FILE* f = std::fopen("resources/midi/midi-map.example.txt", "r");
    CHECK(f != nullptr);
    if (f == nullptr)
        return;
    std::string text;
    char chunk[512];
    for (std::size_t n; (n = std::fread(chunk, 1, sizeof chunk, f)) > 0;)
        text.append(chunk, n);
    std::fclose(f);
    midi::MidiMap map;
    std::vector<std::string> errors;
    map.parse(text, errors);
    CHECK(errors.empty() && map.size() == 1);
    std::vector<midi::MappedMessage> out;
    map.fire("input.select", 1, out);
    CHECK(out.size() == 1 && out[0].bytes[2] == 0 && out[0].port == "din");
}
} // namespace

int main()
{
    testInputSelector();
    testTypesAndValues();
    testBadLines();
    testExample();
    if (failures != 0)
    {
        std::printf("midi_map_test: %d failed\n", failures);
        return 1;
    }
    std::printf("midi_map_test: all passed\n");
    return 0;
}
