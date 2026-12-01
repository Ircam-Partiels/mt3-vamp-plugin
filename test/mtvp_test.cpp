// Tests the plugin with synthetic signals. The path of the downloaded model is
// defined by MTVP_TEST_MODEL_PATH (the test is not in the Vamp bundle). The
// tests check
// - the split of notes into voices (without the model): the lower of two
//   overlapping notes is in a lower voice, the same pitch played by two
//   instruments is split into two voices, and the streaming splitter
//   generates the same voices as the split of all the notes,
// - the descriptors of the outputs (voices, extra outputs and their value
//   names),
// - the notes transcribed from a sequence of harmonic tones followed by a
//   chord (each note of the chord in its own voice, from the lowest),
// - the notes of the analysis by segments of a stream, that must be identical
//   to the notes of the analysis of the whole signal (resampled then analyzed
//   by mt3_transcribe and split into voices) for signals shorter than one
//   segment, with an exact number of segments, with several segments and with
//   different sample rates and block sizes.

#include "mtvp.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <core/audio_resample.h>
#include <iostream>
#include <iterator>
#include <mt3.h>
#include <string>
#include <vector>

namespace
{
    int gFailures = 0;
    auto constexpr gSampleRate = 44100.0f;
    auto constexpr gPi = 3.14159265358979323846;

    void check(bool condition, std::string const& message)
    {
        if(!condition)
        {
            std::cerr << "FAILED: " << message << "\n";
            ++gFailures;
        }
    }

    double toSeconds(Vamp::RealTime const& time)
    {
        return static_cast<double>(time.sec) + static_cast<double>(time.nsec) / 1000000000.0;
    }

    std::filesystem::path getTestModelPath()
    {
        // The path defined by CMake is UTF-8 (char8_t in C++20).
        return std::filesystem::path(u8"" MTVP_TEST_MODEL_PATH);
    }

    // Initializes the plugin, processes the signal by blocks and returns the
    // features of all the outputs.
    Vamp::Plugin::FeatureSet analyse(Vamp::Plugin& plugin, std::vector<float> const& signal, float sampleRate = gSampleRate, size_t blockSize = 4096)
    {
        Vamp::Plugin::FeatureSet result;
        if(!plugin.initialise(1, blockSize, blockSize))
        {
            check(false, plugin.getIdentifier() + " initializes");
            return result;
        }
        std::vector<float> block(blockSize);
        for(size_t position = 0; position < signal.size(); position += blockSize)
        {
            std::fill(block.begin(), block.end(), 0.0f);
            std::copy_n(signal.cbegin() + static_cast<std::ptrdiff_t>(position), std::min(blockSize, signal.size() - position), block.begin());
            float const* buffers[1]{block.data()};
            auto fs = plugin.process(buffers, Vamp::RealTime::frame2RealTime(static_cast<long>(position), static_cast<unsigned int>(sampleRate)));
            for(auto& [index, features] : fs)
            {
                std::move(features.begin(), features.end(), std::back_inserter(result[index]));
            }
        }
        auto fs = plugin.getRemainingFeatures();
        for(auto& [index, features] : fs)
        {
            std::move(features.begin(), features.end(), std::back_inserter(result[index]));
        }
        return result;
    }

    double toFrequency(int midiNote)
    {
        return 440.0 * std::pow(2.0, (static_cast<double>(midiNote) - 69.0) / 12.0);
    }

    // Adds a harmonic tone with an exponential decay (similar to a struck
    // string) to the signal.
    void addTone(std::vector<float>& signal, float sampleRate, double frequency, double start, double duration, double gain)
    {
        auto const startSample = static_cast<size_t>(start * sampleRate);
        auto const numSamples = static_cast<size_t>(duration * sampleRate);
        for(size_t index = 0; index < numSamples && startSample + index < signal.size(); ++index)
        {
            auto const time = static_cast<double>(index) / sampleRate;
            auto const envelope = std::exp(-2.0 * time) * std::min(1.0, time * 500.0) * std::min(1.0, (duration - time) * 50.0);
            auto value = 0.0;
            for(int harmonic = 1; harmonic <= 8; ++harmonic)
            {
                value += std::sin(2.0 * gPi * frequency * harmonic * time) / static_cast<double>(harmonic * harmonic);
            }
            signal[startSample + index] += static_cast<float>(gain * envelope * value);
        }
    }

    // Adds a noise burst with an exponential decay (deterministic pseudo-random)
    void addNoise(std::vector<float>& signal, float sampleRate, double start, double decay, double gain, unsigned int seed)
    {
        auto const startSample = static_cast<size_t>(start * sampleRate);
        auto const numSamples = static_cast<size_t>(decay * 5.0 * sampleRate);
        for(size_t index = 0; index < numSamples && startSample + index < signal.size(); ++index)
        {
            seed = seed * 1664525u + 1013904223u;
            auto const noise = static_cast<double>(seed >> 8) / static_cast<double>(1u << 24) * 2.0 - 1.0;
            auto const time = static_cast<double>(index) / sampleRate;
            signal[startSample + index] += static_cast<float>(gain * noise * std::exp(-time / decay));
        }
    }

    // A piece with a melody over sustained chords and a drum pattern, so that
    // the notes overlap (several voices) and cross the boundaries of the
    // segments.
    std::vector<float> makePiece(double duration, float sampleRate)
    {
        std::vector<float> signal(static_cast<size_t>(duration * sampleRate), 0.0f);
        std::vector<std::vector<int>> const chords{{48, 55, 64}, {53, 57, 65}, {55, 59, 62}, {48, 52, 60}};
        std::vector<int> const melody{72, 74, 76, 77, 79, 77, 76, 74};
        auto step = 0;
        for(auto time = 0.25; time < duration - 0.5; time += 0.25, ++step)
        {
            if(step % 12 == 0)
            {
                for(auto const pitch : chords.at(static_cast<size_t>(step / 12) % chords.size()))
                {
                    addTone(signal, sampleRate, toFrequency(pitch), time, std::min(2.9, duration - time), 0.15);
                }
            }
            if(step % 2 == 0)
            {
                addTone(signal, sampleRate, toFrequency(melody.at(static_cast<size_t>(step / 2) % melody.size())), time, 0.45, 0.2);
            }
            addNoise(signal, sampleRate, time, step % 4 == 2 ? 0.06 : 0.01, step % 4 == 2 ? 0.3 : 0.08, static_cast<unsigned int>(step) * 7919u);
        }
        return signal;
    }

    // The notes of the voices of the plugin (the empty features mark the ends
    // of the notes).
    std::vector<Vamp::Plugin::FeatureList> getVoiceNotes(Vamp::Plugin::FeatureSet const& result, size_t numVoices)
    {
        std::vector<Vamp::Plugin::FeatureList> voices(numVoices);
        for(size_t voice = 0; voice < numVoices; ++voice)
        {
            if(result.count(static_cast<int>(voice)) > 0)
            {
                auto const& features = result.at(static_cast<int>(voice));
                std::copy_if(features.cbegin(), features.cend(), std::back_inserter(voices[voice]), [](auto const& feature)
                             {
                                 return !feature.values.empty();
                             });
            }
        }
        return voices;
    }

    Mtvp::Note makeNote(double start, double end, int pitch, int program = 0)
    {
        Mtvp::Note note;
        note.start = start;
        note.end = end;
        note.pitch = pitch;
        note.program = program;
        return note;
    }

    void testSplitVoices()
    {
        // A chord C-E-G with a melody note above that overlaps the end of the
        // chord, the C doubled by another instrument and a later C alone.
        std::vector<Mtvp::Note> const notes{
            makeNote(0.0, 1.0, 64),
            makeNote(0.0, 1.0, 60),
            makeNote(0.0, 1.0, 60, 40),
            makeNote(0.5, 1.5, 72),
            makeNote(0.0, 1.0, 67),
            makeNote(1.0, 2.0, 60),
        };
        auto const voices = Mtvp::splitVoices(notes, 8);
        auto const getPitches = [&](size_t voice)
        {
            std::vector<int> pitches;
            for(auto const& note : voices.at(voice))
            {
                pitches.push_back(note.pitch);
            }
            return pitches;
        };
        check(getPitches(0) == std::vector<int>{60, 60}, "the lowest voice contains the C of the first instrument and the later C");
        check(voices.at(1).size() == 1 && voices.at(1).at(0).pitch == 60 && voices.at(1).at(0).program == 40, "the doubled C is in the second voice");
        check(getPitches(2) == std::vector<int>{64}, "the E is in the third voice");
        check(getPitches(3) == std::vector<int>{67}, "the G is in the fourth voice");
        check(getPitches(4) == std::vector<int>{72}, "the melody note is in the fifth voice");
        check(Mtvp::splitVoices(notes, 2).size() == 2 && Mtvp::splitVoices(notes, 2).at(1).size() == 1, "the notes of the higher voices are ignored");

        // The streaming splitter generates the same voices whatever the
        // updates (the notes are first active, then closed).
        std::vector<Mtvp::Note> sorted(notes);
        std::sort(sorted.begin(), sorted.end(), [](auto const& lhs, auto const& rhs)
                  {
                      return lhs.start < rhs.start;
                  });
        Mtvp::VoiceSplitter splitter(8);
        std::vector<std::vector<Mtvp::Note>> streamed;
        for(auto time = 0.0; time < 2.5; time += 0.25)
        {
            std::vector<Mtvp::Note> closed;
            std::vector<Mtvp::Note> active;
            for(auto const& note : sorted)
            {
                if(note.end > time - 0.25 && note.end <= time)
                {
                    closed.push_back(note);
                }
                else if(note.start <= time && note.end > time)
                {
                    active.push_back(note);
                }
            }
            splitter.update(closed, active, time, streamed);
        }
        splitter.finish({}, streamed);
        auto identical = streamed.size() == voices.size();
        for(size_t voice = 0; identical && voice < voices.size(); ++voice)
        {
            identical = streamed.at(voice).size() == voices.at(voice).size();
            for(size_t index = 0; identical && index < voices.at(voice).size(); ++index)
            {
                auto const& lhs = streamed.at(voice).at(index);
                auto const& rhs = voices.at(voice).at(index);
                identical = lhs.start == rhs.start && lhs.end == rhs.end && lhs.pitch == rhs.pitch && lhs.program == rhs.program;
            }
        }
        check(identical, "the streaming splitter generates the same voices as the split of all the notes");
    }

    void testDescriptors()
    {
        Mtvp::Plugin plugin(gSampleRate, getTestModelPath());
        auto const voiceDescriptor = plugin.getOutputVoiceDescriptor(0);
        check(voiceDescriptor.has_value() && voiceDescriptor->defaultValue == static_cast<float>(Mtvp::Plugin::defaultNumVoices), "the notes have voices");
        check(!plugin.getOutputVoiceDescriptor(1).has_value(), "only the first output has voices");
        auto outputs = plugin.getOutputDescriptors();
        check(outputs.size() == Mtvp::Plugin::defaultNumVoices + 1, "the plugin has the default number of voices and the drums output");
        check(outputs.front().identifier == "notes" && outputs.back().identifier == "drums", "the identifiers of the outputs");

        plugin.setOutputVoiceCount("notes", 3);
        outputs = plugin.getOutputDescriptors();
        check(outputs.size() == 4 && outputs.at(2).identifier == "notes3" && outputs.at(3).identifier == "drums", "the number of voices is set by the host");
        check(plugin.getOutputVoiceCount(0) == 3, "the number of voices of the notes");

        auto const noteExtras = plugin.getOutputExtraDescriptors(0);
        check(noteExtras.size() == 2 && noteExtras.at(0).identifier == "midi" && noteExtras.at(1).identifier == "program", "the extra outputs of the notes");
        if(noteExtras.size() == 2)
        {
            check(noteExtras.at(0).valueNames.size() == 128 && noteExtras.at(0).valueNames.at(60) == "60 (C4)", "the MIDI notes are named");
            check(noteExtras.at(1).valueNames.size() == 128 && noteExtras.at(1).valueNames.at(0) == "0 (Acoustic Grand Piano)" && noteExtras.at(1).valueNames.at(40) == "40 (Violin)", "the programs are named");
        }
        auto const drumExtras = plugin.getOutputExtraDescriptors(3);
        check(drumExtras.size() == 1 && drumExtras.at(0).valueNames.size() == 128 && drumExtras.at(0).valueNames.at(38) == "38 (Acoustic Snare)", "the percussion keys are named");
    }

    void testNotes()
    {
        Mtvp::Plugin plugin(gSampleRate, getTestModelPath());
        std::vector<float> signal(static_cast<size_t>(7.0 * gSampleRate), 0.0f);
        std::vector<int> const melody{60, 64, 67, 72};
        for(size_t index = 0; index < melody.size(); ++index)
        {
            addTone(signal, gSampleRate, toFrequency(melody.at(index)), 0.5 + static_cast<double>(index), 0.9, 0.4);
        }
        // A chord C3-G3-E4 (each note in its own voice, from the lowest)
        std::vector<int> const chord{48, 55, 64};
        for(auto const pitch : chord)
        {
            addTone(signal, gSampleRate, toFrequency(pitch), 4.5, 2.0, 0.3);
        }
        auto const result = analyse(plugin, signal);
        auto const voices = getVoiceNotes(result, Mtvp::Plugin::defaultNumVoices);
        std::cout << "Notes: ";
        for(size_t voice = 0; voice < voices.size(); ++voice)
        {
            for(auto const& note : voices.at(voice))
            {
                std::cout << "[" << voice + 1 << " " << toSeconds(note.timestamp) << "s";
                if(note.values.size() == 3)
                {
                    std::cout << " " << Mtvp::getNoteName(static_cast<int>(note.values.at(1))) << " " << Mtvp::getProgramName(static_cast<int>(note.values.at(2)));
                }
                std::cout << "] ";
            }
        }
        std::cout << "\n";
        auto const hasValues = std::all_of(voices.cbegin(), voices.cend(), [](auto const& notes)
                                           {
                                               return std::all_of(notes.cbegin(), notes.cend(), [](auto const& note)
                                                                  {
                                                                      return note.values.size() == 3 && std::abs(note.values.at(0) - Mtvp::getFrequency(static_cast<int>(note.values.at(1)))) < 0.01f && note.hasDuration;
                                                                  });
                                           });
        check(hasValues, "each note has its pitch in Hz, its MIDI note and its program");
        if(result.count(static_cast<int>(Mtvp::Plugin::defaultNumVoices)) > 0)
        {
            auto const& drums = result.at(static_cast<int>(Mtvp::Plugin::defaultNumVoices));
            auto const hasLabels = std::all_of(drums.cbegin(), drums.cend(), [](auto const& drum)
                                               {
                                                   return drum.values.size() == 1 && drum.label == Mtvp::getPercussionLabel(static_cast<int>(drum.values.at(0)));
                                               });
            check(hasLabels, "each drum hit is labelled with the name of its percussion key and has its key");
        }
        auto const findNote = [&](int pitch, double onset) -> std::optional<size_t>
        {
            for(size_t voice = 0; voice < voices.size(); ++voice)
            {
                auto const& notes = voices.at(voice);
                auto const found = std::any_of(notes.cbegin(), notes.cend(), [&](auto const& note)
                                               {
                                                   return static_cast<int>(note.values.at(1)) == pitch && std::abs(toSeconds(note.timestamp) - onset) < 0.1;
                                               });
                if(found)
                {
                    return voice;
                }
            }
            return {};
        };
        for(size_t index = 0; index < melody.size(); ++index)
        {
            auto const onset = 0.5 + static_cast<double>(index);
            check(findNote(melody.at(index), onset).has_value(), "the note " + std::to_string(melody.at(index)) + " at " + std::to_string(onset) + "s is transcribed");
        }
        std::vector<std::optional<size_t>> chordVoices;
        for(auto const pitch : chord)
        {
            chordVoices.push_back(findNote(pitch, 4.5));
            check(chordVoices.back().has_value(), "the note " + std::to_string(pitch) + " of the chord is transcribed");
        }
        if(std::all_of(chordVoices.cbegin(), chordVoices.cend(), [](auto const& voice)
                       {
                           return voice.has_value();
                       }))
        {
            check(*chordVoices.at(0) < *chordVoices.at(1) && *chordVoices.at(1) < *chordVoices.at(2), "the notes of the chord are in distinct voices from the lowest");
        }
    }

    // Transcribes the whole signal as CrispASR (resampling with
    // core_audio::resample_polyphase then mt3_transcribe) and splits the notes
    // into voices.
    void transcribeWholeSignal(mt3_context* context, std::vector<float> const& signal, int sampleRate, size_t numVoices, std::vector<std::vector<Mtvp::Note>>& voices, std::vector<Mtvp::Note>& drums)
    {
        auto const modelRate = static_cast<int>(mt3_sample_rate(context));
        auto const audio = core_audio::resample_polyphase(signal.data(), static_cast<int>(signal.size()), sampleRate, modelRate);
        mt3_result result{};
        check(mt3_transcribe(context, audio.data(), static_cast<int>(audio.size()), &result) == 0, "the whole signal is transcribed");
        std::vector<Mtvp::Note> notes;
        for(int index = 0; index < result.n_notes; ++index)
        {
            auto const& event = result.notes[index];
            Mtvp::Note note;
            note.start = static_cast<double>(event.start_time);
            note.end = static_cast<double>(event.end_time);
            note.pitch = event.pitch;
            note.program = event.is_drum ? 0 : event.program;
            note.drum = event.is_drum;
            (note.drum ? drums : notes).push_back(note);
        }
        mt3_result_free(&result);
        voices = Mtvp::splitVoices(notes, numVoices);
    }

    bool isIdentical(std::vector<Mtvp::Note> lhs, std::vector<Mtvp::Note> rhs)
    {
        auto const sort = [](std::vector<Mtvp::Note>& notes)
        {
            std::sort(notes.begin(), notes.end(), [](auto const& a, auto const& b)
                      {
                          return std::tie(a.start, a.pitch, a.program, a.end) < std::tie(b.start, b.pitch, b.program, b.end);
                      });
        };
        sort(lhs);
        sort(rhs);
        if(lhs.size() != rhs.size())
        {
            return false;
        }
        for(size_t index = 0; index < lhs.size(); ++index)
        {
            auto const& a = lhs.at(index);
            auto const& b = rhs.at(index);
            if(a.start != b.start || a.end != b.end || a.pitch != b.pitch || a.program != b.program || a.drum != b.drum)
            {
                std::cerr << "  note " << index << ": " << a.start << "-" << a.end << " " << a.pitch << " (" << a.program << ") instead of " << b.start << "-" << b.end << " " << b.pitch << " (" << b.program << ")\n";
                return false;
            }
        }
        return true;
    }

    void testNotesStreaming()
    {
        auto const path = getTestModelPath();
        auto params = mt3_default_params();
        params.n_threads = Mtvp::getNumThreads();
        params.verbosity = 0;
        params.use_gpu = Mtvp::useGpu();
        std::unique_ptr<mt3_context, decltype(&mt3_free)> context(mt3_init_from_file(Mtvp::toUtf8(path).c_str(), params), &mt3_free);
        if(context == nullptr)
        {
            check(false, "the model " + Mtvp::toUtf8(path) + " is loaded");
            return;
        }

        // The model processes segments of 32768 samples at 16 kHz. The cases
        // are: a signal shorter than one segment, a signal of exactly three
        // segments at 16 kHz (no resampling), and a longer signal at 44.1 kHz
        // and 48 kHz with various block sizes.
        struct Case
        {
            std::string name;
            std::vector<float> signal;
            int sampleRate;
            size_t blockSize;
            size_t numVoices;
        };
        auto const exactSegments = [&]()
        {
            auto signal = makePiece(7.0, 16000.0f);
            signal.resize(3 * 32768);
            return signal;
        }();
        auto const longPiece = makePiece(14.0, 44100.0f);
        std::vector<Case> cases;
        cases.push_back({"1.5s at 44.1kHz", makePiece(1.5, 44100.0f), 44100, 4096, 8});
        cases.push_back({"3 segments at 16kHz", exactSegments, 16000, 1000, 8});
        cases.push_back({"14s at 44.1kHz (odd blocks)", longPiece, 44100, 777, 4});
        // The piece synthesized at 44.1 kHz is interpreted at 48 kHz (the
        // content does not matter for the equivalence).
        cases.push_back({"14s at 48kHz", longPiece, 48000, 2048, 8});
        for(auto const& testCase : cases)
        {
            std::vector<std::vector<Mtvp::Note>> expectedVoices;
            std::vector<Mtvp::Note> expectedDrums;
            transcribeWholeSignal(context.get(), testCase.signal, testCase.sampleRate, testCase.numVoices, expectedVoices, expectedDrums);

            auto const transcriber = Mtvp::NoteTranscriber::create(*context, testCase.sampleRate, testCase.numVoices);
            check(transcriber != nullptr, "the transcriber is created (" + testCase.name + ")");
            if(transcriber == nullptr)
            {
                continue;
            }
            std::vector<std::vector<Mtvp::Note>> voices;
            std::vector<Mtvp::Note> drums;
            for(size_t position = 0; position < testCase.signal.size(); position += testCase.blockSize)
            {
                if(!transcriber->process(testCase.signal.data() + position, std::min(testCase.blockSize, testCase.signal.size() - position), voices, drums))
                {
                    check(false, "the transcriber processes the stream (" + testCase.name + ")");
                    break;
                }
            }
            size_t numNotesBeforeEnd = 0;
            for(auto const& notes : voices)
            {
                numNotesBeforeEnd += notes.size();
            }
            check(transcriber->finish(voices, drums), "the transcriber processes the end of the stream (" + testCase.name + ")");
            voices.resize(testCase.numVoices);

            size_t numNotes = 0;
            size_t numExpectedNotes = 0;
            auto identical = voices.size() == expectedVoices.size();
            for(size_t voice = 0; voice < voices.size() && voice < expectedVoices.size(); ++voice)
            {
                numNotes += voices.at(voice).size();
                numExpectedNotes += expectedVoices.at(voice).size();
                // The notes of each voice are generated in order.
                check(std::is_sorted(voices.at(voice).cbegin(), voices.at(voice).cend(), [](auto const& lhs, auto const& rhs)
                                     {
                                         return lhs.start < rhs.start;
                                     }),
                      "the notes of the voice " + std::to_string(voice + 1) + " are generated in order (" + testCase.name + ")");
                if(!isIdentical(voices.at(voice), expectedVoices.at(voice)))
                {
                    std::cerr << "  voice " << voice + 1 << ": " << voices.at(voice).size() << " notes instead of " << expectedVoices.at(voice).size() << "\n";
                    identical = false;
                }
            }
            std::cout << "Notes streaming (" << testCase.name << "): " << numNotes << " notes (" << numNotesBeforeEnd << " before the end), " << numExpectedNotes << " expected, " << drums.size() << " drums, " << expectedDrums.size() << " expected\n";
            check(identical, "the voices of the stream are identical to the voices of the whole signal (" + testCase.name + ")");
            check(isIdentical(drums, expectedDrums), "the drums of the stream are identical to the drums of the whole signal (" + testCase.name + ")");
            if(testCase.signal.size() > static_cast<size_t>(10 * testCase.sampleRate))
            {
                check(numNotesBeforeEnd > 0, "the notes are generated before the end of a long stream (" + testCase.name + ")");
            }
        }
    }
} // namespace

int main()
{
    // The outputs are not buffered so that the progress is reported even if
    // the test is interrupted (timeout of CTest).
    std::cout << std::unitbuf;
    std::cerr << std::unitbuf;
    auto const run = [](std::string const& name, void (*function)())
    {
        std::cout << name << "...\n";
        auto const start = std::chrono::steady_clock::now();
        function();
        auto const duration = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::cout << name << ": " << duration << "s\n";
    };
    std::cout << "Threads: " << Mtvp::getNumThreads() << "\n";
    run("testSplitVoices", testSplitVoices);
    run("testDescriptors", testDescriptors);
    run("testNotes", testNotes);
    run("testNotesStreaming", testNotesStreaming);
    if(gFailures > 0)
    {
        std::cerr << gFailures << " test(s) failed\n";
        return 1;
    }
    std::cout << "All tests passed\n";
    return 0;
}
