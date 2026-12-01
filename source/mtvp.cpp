#include "mtvp.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <ggml.h>
#include <iostream>
#include <mt3.h>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vamp-sdk/PluginAdapter.h>
#include <vector>

#if !defined(_WIN32)
#include <dlfcn.h>
#else
// Prevents Windows.h from defining the min and max macros that break std::min and std::max.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace
{
    // The names of the General MIDI programs
    std::array<std::string_view, 128> const gProgramNames{{
        "Acoustic Grand Piano",
        "Bright Acoustic Piano",
        "Electric Grand Piano",
        "Honky-tonk Piano",
        "Electric Piano 1",
        "Electric Piano 2",
        "Harpsichord",
        "Clavinet",
        "Celesta",
        "Glockenspiel",
        "Music Box",
        "Vibraphone",
        "Marimba",
        "Xylophone",
        "Tubular Bells",
        "Dulcimer",
        "Drawbar Organ",
        "Percussive Organ",
        "Rock Organ",
        "Church Organ",
        "Reed Organ",
        "Accordion",
        "Harmonica",
        "Tango Accordion",
        "Acoustic Guitar (nylon)",
        "Acoustic Guitar (steel)",
        "Electric Guitar (jazz)",
        "Electric Guitar (clean)",
        "Electric Guitar (muted)",
        "Overdriven Guitar",
        "Distortion Guitar",
        "Guitar Harmonics",
        "Acoustic Bass",
        "Electric Bass (finger)",
        "Electric Bass (pick)",
        "Fretless Bass",
        "Slap Bass 1",
        "Slap Bass 2",
        "Synth Bass 1",
        "Synth Bass 2",
        "Violin",
        "Viola",
        "Cello",
        "Contrabass",
        "Tremolo Strings",
        "Pizzicato Strings",
        "Orchestral Harp",
        "Timpani",
        "String Ensemble 1",
        "String Ensemble 2",
        "Synth Strings 1",
        "Synth Strings 2",
        "Choir Aahs",
        "Voice Oohs",
        "Synth Voice",
        "Orchestra Hit",
        "Trumpet",
        "Trombone",
        "Tuba",
        "Muted Trumpet",
        "French Horn",
        "Brass Section",
        "Synth Brass 1",
        "Synth Brass 2",
        "Soprano Sax",
        "Alto Sax",
        "Tenor Sax",
        "Baritone Sax",
        "Oboe",
        "English Horn",
        "Bassoon",
        "Clarinet",
        "Piccolo",
        "Flute",
        "Recorder",
        "Pan Flute",
        "Blown Bottle",
        "Shakuhachi",
        "Whistle",
        "Ocarina",
        "Lead 1 (square)",
        "Lead 2 (sawtooth)",
        "Lead 3 (calliope)",
        "Lead 4 (chiff)",
        "Lead 5 (charang)",
        "Lead 6 (voice)",
        "Lead 7 (fifths)",
        "Lead 8 (bass + lead)",
        "Pad 1 (new age)",
        "Pad 2 (warm)",
        "Pad 3 (polysynth)",
        "Pad 4 (choir)",
        "Pad 5 (bowed)",
        "Pad 6 (metallic)",
        "Pad 7 (halo)",
        "Pad 8 (sweep)",
        "FX 1 (rain)",
        "FX 2 (soundtrack)",
        "FX 3 (crystal)",
        "FX 4 (atmosphere)",
        "FX 5 (brightness)",
        "FX 6 (goblins)",
        "FX 7 (echoes)",
        "FX 8 (sci-fi)",
        "Sitar",
        "Banjo",
        "Shamisen",
        "Koto",
        "Kalimba",
        "Bagpipe",
        "Fiddle",
        "Shanai",
        "Tinkle Bell",
        "Agogo",
        "Steel Drums",
        "Woodblock",
        "Taiko Drum",
        "Melodic Tom",
        "Synth Drum",
        "Reverse Cymbal",
        "Guitar Fret Noise",
        "Breath Noise",
        "Seashore",
        "Bird Tweet",
        "Telephone Ring",
        "Helicopter",
        "Applause",
        "Gunshot",
    }};

    // The names of the General MIDI percussion keys (from 35 to 81)
    int constexpr gFirstPercussionKey = 35;
    std::array<std::string_view, 47> const gPercussionNames{{
        "Acoustic Bass Drum",
        "Bass Drum 1",
        "Side Stick",
        "Acoustic Snare",
        "Hand Clap",
        "Electric Snare",
        "Low Floor Tom",
        "Closed Hi-Hat",
        "High Floor Tom",
        "Pedal Hi-Hat",
        "Low Tom",
        "Open Hi-Hat",
        "Low-Mid Tom",
        "Hi-Mid Tom",
        "Crash Cymbal 1",
        "High Tom",
        "Ride Cymbal 1",
        "Chinese Cymbal",
        "Ride Bell",
        "Tambourine",
        "Splash Cymbal",
        "Cowbell",
        "Crash Cymbal 2",
        "Vibraslap",
        "Ride Cymbal 2",
        "Hi Bongo",
        "Low Bongo",
        "Mute Hi Conga",
        "Open Hi Conga",
        "Low Conga",
        "High Timbale",
        "Low Timbale",
        "High Agogo",
        "Low Agogo",
        "Cabasa",
        "Maracas",
        "Short Whistle",
        "Long Whistle",
        "Short Guiro",
        "Long Guiro",
        "Claves",
        "Hi Wood Block",
        "Low Wood Block",
        "Mute Cuica",
        "Open Cuica",
        "Mute Triangle",
        "Open Triangle",
    }};
} // namespace

std::string Mtvp::toUtf8(std::filesystem::path const& path)
{
    auto const u8 = path.u8string();
    return std::string(u8.cbegin(), u8.cend());
}

// The functions of std::filesystem are used with error codes because an
// exception must not cross the C interface of the Vamp plugin.
static std::filesystem::path getContentsDir()
{
    static auto const dir = []() -> std::filesystem::path
    {
        std::error_code ec;
#if !defined(_WIN32)
        Dl_info info;
        if(dladdr(reinterpret_cast<void const*>(&getContentsDir), &info) != 0 && info.dli_fname != nullptr)
        {
            auto const path = std::filesystem::absolute(std::filesystem::path(info.dli_fname), ec);
            if(!ec)
            {
                return path.parent_path().parent_path();
            }
        }
#else
        HMODULE module = nullptr;
        if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPWSTR>(&getContentsDir), &module) != 0)
        {
            std::vector<wchar_t> filename(MAX_PATH);
            auto capacity = static_cast<DWORD>(filename.size());
            auto length = GetModuleFileNameW(module, filename.data(), capacity);
            while(length == capacity)
            {
                filename.resize(filename.size() * 2);
                capacity = static_cast<DWORD>(filename.size());
                length = GetModuleFileNameW(module, filename.data(), capacity);
            }
            if(length != 0)
            {
                return std::filesystem::path(filename.data()).parent_path().parent_path();
            }
        }
#endif
        return std::filesystem::current_path(ec) / "Contents";
    }();
    return dir;
}

std::filesystem::path Mtvp::getModelPath()
{
    return getContentsDir() / "Resources" / "models" / MTVP_MODEL_FILE;
}

int Mtvp::getNumThreads()
{
    // The decoder computes a small graph for each token, so the
    // synchronization of the threads exceeds the gain beyond 4 threads (twice
    // slower with 8 threads on an Apple M4 Max). The number of threads must
    // not exceed the number of cores because the threads of ggml spin while
    // waiting for each other.
    return static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 4u));
}

bool Mtvp::useGpu()
{
#if defined(__APPLE__)
    return true;
#else
    return false;
#endif
}

std::string Mtvp::getNoteName(int note)
{
    static std::array<std::string_view, 12> const names{{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}};
    auto const octave = static_cast<int>(std::floor(static_cast<double>(note) / 12.0)) - 1;
    auto const pitchClass = ((note % 12) + 12) % 12;
    return std::to_string(note) + " (" + std::string(names.at(static_cast<size_t>(pitchClass))) + std::to_string(octave) + ")";
}

float Mtvp::getFrequency(int note)
{
    return static_cast<float>(440.0 * std::pow(2.0, (static_cast<double>(note) - 69.0) / 12.0));
}

std::string Mtvp::getProgramName(int program)
{
    if(program >= 0 && program < static_cast<int>(gProgramNames.size()))
    {
        return std::to_string(program) + " (" + std::string(gProgramNames.at(static_cast<size_t>(program))) + ")";
    }
    return std::to_string(program);
}

std::string Mtvp::getPercussionLabel(int key)
{
    auto const index = key - gFirstPercussionKey;
    if(index >= 0 && index < static_cast<int>(gPercussionNames.size()))
    {
        return std::string(gPercussionNames.at(static_cast<size_t>(index)));
    }
    return std::to_string(key);
}

std::string Mtvp::getPercussionName(int key)
{
    auto const index = key - gFirstPercussionKey;
    if(index >= 0 && index < static_cast<int>(gPercussionNames.size()))
    {
        return std::to_string(key) + " (" + getPercussionLabel(key) + ")";
    }
    return std::to_string(key);
}

Mtvp::Plugin::Plugin(float inputSampleRate, std::filesystem::path modelPath)
: Vamp::Plugin(inputSampleRate)
, mModelPath(std::move(modelPath))
{
    // The logs of ggml are only reported from the warnings.
    ggml_log_set([](enum ggml_log_level level, char const* text, [[maybe_unused]] void* userData)
                 {
                     if(level >= GGML_LOG_LEVEL_WARN && level != GGML_LOG_LEVEL_CONT)
                     {
                         std::cerr << text;
                     }
                 },
                 nullptr);
}

Mtvp::Plugin::~Plugin() = default;

void Mtvp::Plugin::ContextDeleter::operator()(mt3_context* context) const
{
    mt3_free(context);
}

bool Mtvp::Plugin::initialise(size_t channels, size_t stepSize, size_t blockSize)
{
    if(channels != static_cast<size_t>(1) || stepSize != blockSize || blockSize == 0)
    {
        return false;
    }
    // The model is only loaded once (at the first initialization rather than
    // in the constructor because the hosts instantiate the plugin to list it).
    if(mContext == nullptr)
    {
        std::error_code ec;
        if(!std::filesystem::exists(mModelPath, ec))
        {
            std::cerr << "The model does not exist : " << toUtf8(mModelPath) << "\n";
        }
        else
        {
            auto params = mt3_default_params();
            params.n_threads = getNumThreads();
            params.verbosity = 0;
            params.use_gpu = useGpu();
            mContext.reset(mt3_init_from_file(toUtf8(mModelPath).c_str(), params));
            if(mContext == nullptr)
            {
                std::cerr << "Failed to load the model : " << toUtf8(mModelPath) << "\n";
            }
        }
    }
    mBlockSize = blockSize;
    reset();
    return mTranscriber != nullptr;
}

Mtvp::Plugin::InputDomain Mtvp::Plugin::getInputDomain() const
{
    return TimeDomain;
}

std::string Mtvp::Plugin::getIdentifier() const
{
    return "mt3";
}

std::string Mtvp::Plugin::getName() const
{
    return "MT3";
}

std::string Mtvp::Plugin::getDescription() const
{
    return "Multi-instrument note transcription using the MT3 model (Magenta, ICLR 2022). "
           "The plugin generates the notes with their pitch (in Hz), their duration, their MIDI "
           "note and their instrument (General MIDI program) as extra outputs, split into "
           "monophonic voices (when two notes overlap, the lower note is in a lower voice), "
           "and the drum hits with their General MIDI percussion key on a dedicated output. "
           "The audio stream is analyzed by segments of 2.048 seconds with exactly the same "
           "result as the analysis of the whole stream.";
}

std::string Mtvp::Plugin::getMaker() const
{
    return "Ircam";
}

int Mtvp::Plugin::getPluginVersion() const
{
    return PLUGIN_VERSION;
}

std::string Mtvp::Plugin::getCopyright() const
{
    return "MT3 by Magenta (Apache License 2.0). Implementation by CrispASR (MIT License). MT3 Vamp Plugin by Pierre Guillot. Copyright 2026 Ircam. MIT License.";
}

size_t Mtvp::Plugin::getPreferredBlockSize() const
{
    return static_cast<size_t>(4096);
}

size_t Mtvp::Plugin::getPreferredStepSize() const
{
    return static_cast<size_t>(0);
}

Mtvp::Plugin::OutputList Mtvp::Plugin::getOutputDescriptors() const
{
    // The first outputs are the voices of the notes (the identifier of the
    // first voice doesn't depend on the number of voices), followed by the
    // drums.
    OutputList list;
    for(size_t voice = 0; voice < mNumVoices; ++voice)
    {
        OutputDescriptor d;
        d.identifier = voice == 0 ? std::string("notes") : "notes" + std::to_string(voice + 1);
        d.name = "Notes " + std::to_string(voice + 1);
        d.description = "The notes of the voice " + std::to_string(voice + 1) + " (the voice 1 is the lowest voice) with their pitch in Hz (equal temperament with A4 at 440 Hz), with the MIDI note and the General MIDI program of the instrument as extra outputs";
        d.unit = "Hz";
        d.hasFixedBinCount = true;
        d.binCount = static_cast<size_t>(1);
        d.hasKnownExtents = true;
        // The extents match the frequency range of a spectrogram of the audio
        // (from 0 Hz to the Nyquist frequency) so that the notes can be
        // overlaid on it.
        d.minValue = 0.0f;
        d.maxValue = getInputSampleRate() / 2.0f;
        d.isQuantized = false;
        d.sampleType = OutputDescriptor::SampleType::VariableSampleRate;
        d.hasDuration = true;
        list.push_back(std::move(d));
    }

    OutputDescriptor drums;
    drums.identifier = "drums";
    drums.name = "Drums";
    drums.description = "The drum hits labelled with the name of their General MIDI percussion key, with the key as extra output";
    drums.unit = "";
    drums.hasFixedBinCount = true;
    drums.binCount = static_cast<size_t>(0);
    drums.hasKnownExtents = false;
    drums.isQuantized = false;
    drums.sampleType = OutputDescriptor::SampleType::VariableSampleRate;
    drums.hasDuration = false;
    list.push_back(std::move(drums));
    return list;
}

Mtvp::Plugin::OutputExtraList Mtvp::Plugin::getOutputExtraDescriptors(size_t outputDescriptorIndex) const
{
    OutputExtraList list;
    if(outputDescriptorIndex < mNumVoices)
    {
        OutputExtraDescriptor midi;
        midi.identifier = "midi";
        midi.name = "MIDI Note";
        midi.description = "The MIDI note number of the note (60 for C4)";
        midi.unit = "";
        midi.hasKnownExtents = true;
        midi.minValue = 0.0f;
        midi.maxValue = 127.0f;
        midi.isQuantized = true;
        midi.quantizeStep = 1.0f;
        for(int note = 0; note < 128; ++note)
        {
            midi.valueNames.push_back(getNoteName(note));
        }
        list.push_back(std::move(midi));

        OutputExtraDescriptor program;
        program.identifier = "program";
        program.name = "Program";
        program.description = "The General MIDI program of the instrument of the note (0 for the Acoustic Grand Piano)";
        program.unit = "";
        program.hasKnownExtents = true;
        program.minValue = 0.0f;
        program.maxValue = 127.0f;
        program.isQuantized = true;
        program.quantizeStep = 1.0f;
        for(int index = 0; index < 128; ++index)
        {
            program.valueNames.push_back(getProgramName(index));
        }
        list.push_back(std::move(program));
    }
    else if(outputDescriptorIndex == mNumVoices)
    {
        OutputExtraDescriptor key;
        key.identifier = "key";
        key.name = "Percussion Key";
        key.description = "The General MIDI percussion key of the drum hit (36 for the Bass Drum 1, 38 for the Acoustic Snare, 42 for the Closed Hi-Hat...)";
        key.unit = "";
        key.hasKnownExtents = true;
        key.minValue = 0.0f;
        key.maxValue = 127.0f;
        key.isQuantized = true;
        key.quantizeStep = 1.0f;
        for(int index = 0; index < 128; ++index)
        {
            key.valueNames.push_back(getPercussionName(index));
        }
        list.push_back(std::move(key));
    }
    return list;
}

std::optional<Mtvp::Plugin::VoiceDescriptor> Mtvp::Plugin::getOutputVoiceDescriptor(size_t outputDescriptorIndex) const
{
    if(outputDescriptorIndex != 0)
    {
        return {};
    }
    VoiceDescriptor d;
    d.identifier = "voices";
    d.name = "Number of Voices";
    d.description = "The number of monophonic voices of the notes (the voices are ordered from the lowest to the highest, the notes of the higher voices are ignored)";
    d.unit = "";
    d.minValue = 1.0f;
    d.maxValue = static_cast<float>(maxNumVoices);
    d.defaultValue = static_cast<float>(defaultNumVoices);
    d.isQuantized = true;
    d.quantizeStep = 1.0f;
    return d;
}

size_t Mtvp::Plugin::getOutputVoiceCount(size_t outputDescriptorIndex) const
{
    return outputDescriptorIndex == 0 ? mNumVoices : 1;
}

void Mtvp::Plugin::setOutputVoiceCount(std::string const& identifier, size_t count)
{
    if(identifier == "notes")
    {
        mNumVoices = std::clamp(count, static_cast<size_t>(1), maxNumVoices);
    }
}

void Mtvp::Plugin::setPreComputingFeatures([[maybe_unused]] FeatureSet const& fs)
{
}

int Mtvp::Plugin::getSampleRate() const
{
    return static_cast<int>(std::lround(getInputSampleRate()));
}

Vamp::RealTime Mtvp::Plugin::toRealTime(double seconds)
{
    return Vamp::RealTime::fromSeconds(std::max(seconds, 0.0));
}

void Mtvp::Plugin::reset()
{
    mTranscriber.reset();
    if(mContext != nullptr)
    {
        // The model rejects the audio at another sample rate than its own
        // (16 kHz), the transcriber resamples the stream.
        mTranscriber = std::make_unique<NoteTranscriber>(mContext.get(), getSampleRate(), mNumVoices);
        if(!mTranscriber->isValid())
        {
            std::cerr << "Unsupported sample rate : " << getSampleRate() << "\n";
            mTranscriber.reset();
        }
    }
    mFailed = false;
}

Mtvp::Plugin::FeatureSet Mtvp::Plugin::process(float const* const* inputBuffers, [[maybe_unused]] Vamp::RealTime timestamp)
{
    FeatureSet fs;
    if(mTranscriber == nullptr || mFailed)
    {
        return fs;
    }
    std::vector<std::vector<Note>> voices;
    std::vector<Note> drums;
    if(!mTranscriber->process(inputBuffers[0], mBlockSize, voices, drums))
    {
        std::cerr << "Failed to transcribe the notes\n";
        mFailed = true;
    }
    generate(voices, drums, fs);
    return fs;
}

Mtvp::Plugin::FeatureSet Mtvp::Plugin::getRemainingFeatures()
{
    FeatureSet fs;
    if(mTranscriber == nullptr || mFailed)
    {
        return fs;
    }
    std::vector<std::vector<Note>> voices;
    std::vector<Note> drums;
    if(!mTranscriber->finish(voices, drums))
    {
        std::cerr << "Failed to transcribe the notes\n";
        mFailed = true;
    }
    generate(voices, drums, fs);
    return fs;
}

void Mtvp::Plugin::generate(std::vector<std::vector<Note>> const& voices, std::vector<Note> const& drums, FeatureSet& fs) const
{
    for(size_t voice = 0; voice < voices.size() && voice < mNumVoices; ++voice)
    {
        for(auto const& note : voices.at(voice))
        {
            auto& fl = fs[static_cast<int>(voice)];
            Feature feature;
            feature.hasTimestamp = true;
            feature.timestamp = toRealTime(note.start);
            feature.hasDuration = true;
            feature.duration = toRealTime(note.end - note.start);
            feature.values = {getFrequency(note.pitch), static_cast<float>(note.pitch), static_cast<float>(note.program)};
            fl.push_back(std::move(feature));
            // As in the Basic Pitch Vamp plugin, an empty feature marks the end
            // of the note so that the hosts don't join the consecutive notes of
            // a voice.
            Feature end;
            end.hasTimestamp = true;
            end.timestamp = toRealTime(note.end);
            end.hasDuration = true;
            end.duration = Vamp::RealTime();
            fl.push_back(std::move(end));
        }
    }
    for(auto const& drum : drums)
    {
        Feature feature;
        feature.hasTimestamp = true;
        feature.timestamp = toRealTime(drum.start);
        feature.hasDuration = false;
        feature.label = getPercussionLabel(drum.pitch);
        feature.values = {static_cast<float>(drum.pitch)};
        fs[static_cast<int>(mNumVoices)].push_back(std::move(feature));
    }
}

#ifdef __cplusplus
extern "C"
{
#endif
    VampPluginDescriptor const* vampGetPluginDescriptor(unsigned int version, unsigned int index)
    {
        if(version < 1)
        {
            return nullptr;
        }
        switch(index)
        {
            case 0:
            {
                static Vamp::PluginAdapter<Mtvp::Plugin> adaptater;
                return adaptater.getDescriptor();
            }
            default:
            {
                return nullptr;
            }
        }
    }

    IVE_EXTERN IvePluginDescriptor const* iveGetPluginDescriptor(unsigned int version, unsigned int index)
    {
        if(version < 1)
        {
            return nullptr;
        }
        switch(index)
        {
            case 0:
            {
                return Ive::PluginAdapter::getDescriptor<Mtvp::Plugin>();
            }
            default:
            {
                return nullptr;
            }
        }
    }
#ifdef __cplusplus
}
#endif
