#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

struct mt3_context;
struct mt3_stream;

namespace Mtvp
{
    // Resamples a mono stream block by block with the polyphase Kaiser-windowed
    // sinc filter of CrispASR (core_audio::resample_polyphase, used by
    // crispasr_audio_resample). The filter is a FIR, hence each output sample
    // only depends on a bounded neighbourhood of input samples: an output
    // sample is computed as soon as its neighbourhood is received, with the
    // same coefficients and the same order of summation as the resampling of
    // the whole signal, so that the output of the stream is identical to the
    // output of the whole signal.
    class StreamResampler
    {
    public:
        // The rates must be positive and at most 384 kHz, and the upsampling
        // ratio at most 64 (as the resampling of CrispASR); otherwise they are
        // clamped (asserted in debug).
        StreamResampler(int sourceRate, int targetRate);

        // Appends the output samples that only depend on the received samples.
        void process(float const* input, size_t numInput, std::vector<float>& output);

        // Appends the remaining output samples (the end of the signal is
        // known, the samples beyond are zero).
        void finish(std::vector<float>& output);

    private:
        void compute(bool final, std::vector<float>& output);

        int mUp{1};   // The upsampling factor (the ratio reduced by the GCD of the rates)
        int mDown{1}; // The downsampling factor
        std::vector<float> mFilter;
        int mHalfLength{0};
        std::vector<float> mInput;
        int64_t mInputOffset{0};
        int64_t mNumInput{0};
        int64_t mNumOutput{0};
    };

    // A note transcribed by MT3 (the times are in seconds from the beginning of
    // the stream).
    struct Note
    {
        double start{0.0};
        double end{0.0};
        int pitch{0};   // The MIDI note number (the General MIDI percussion key for the drums)
        int program{0}; // The General MIDI program (0 for the drums)
        bool drum{false};
    };

    // Splits the notes (except the drums) into monophonic voices that preserve
    // the order of the notes: when two notes overlap, the lower note is in a
    // lower voice (0 is the lowest voice). The notes are ordered by pitch, then
    // by program (the same pitch played by several instruments), then by start
    // and end. The voice of a note is one above the highest voice of the lower
    // notes that overlap it (or 0 if there is none). Returns the notes of the
    // first maxVoices voices sorted by start (the notes of the higher voices
    // are ignored).
    // This is the reference of the analysis of the whole signal, the
    // VoiceSplitter generates the same voices for a stream.
    std::vector<std::vector<Note>> splitVoices(std::vector<Note> const& notes, size_t maxVoices);

    // Splits the notes of a stream into voices (see splitVoices()). The voice
    // of a note is decided as soon as the note is closed and the voices of all
    // the lower notes that overlap it are decided. The notes are generated in
    // the order of their start (hence the notes of each voice are generated in
    // order) as soon as they and all the notes that start before them are
    // decided.
    class VoiceSplitter
    {
    public:
        explicit VoiceSplitter(size_t maxVoices);

        // Updates the splitter with the notes closed since the previous update,
        // the notes that are still active (their end is unknown) and the time
        // of the stream (the notes that are not yet known start at or after
        // this time and the active notes end at or after this time). Appends the
        // generated notes to the voices (resized to maxVoices).
        void update(std::vector<Note> const& closed, std::vector<Note> const& active, double time, std::vector<std::vector<Note>>& voices);

        // Updates the splitter with the last closed notes (there is no active
        // note anymore) and generates all the remaining notes.
        void finish(std::vector<Note> const& closed, std::vector<std::vector<Note>>& voices);

    private:
        struct Entry
        {
            Note note;
            bool closed{false};
            bool decided{false};
            bool generated{false};
            size_t voice{0};
        };

        void decide(double time);
        void generate(std::vector<std::vector<Note>>& voices);
        void prune(double time);

        size_t const mMaxVoices;
        std::vector<Entry> mEntries;
    };

    // Transcribes the notes of an audio stream with MT3, segment by segment
    // (2.048 seconds at 16 kHz), so that the memory is bounded and the notes
    // are generated with a latency of a few seconds (more for the notes that
    // overlap long notes). The result is identical to the analysis of the
    // whole signal with mt3_transcribe() (after crispasr_audio_resample)
    // followed by splitVoices().
    class NoteTranscriber
    {
    public:
        // Returns nullptr if the stream cannot be allocated. The context must
        // remain valid during the lifetime of the transcriber (and must not be
        // used by another transcriber).
        static std::unique_ptr<NoteTranscriber> create(mt3_context& context, int sampleRate, size_t maxVoices);
        ~NoteTranscriber();

        // Processes a block of samples (of any size), appends the notes of the
        // voices and the drums that are final. Returns false if the analysis
        // failed.
        bool process(float const* samples, size_t numSamples, std::vector<std::vector<Note>>& voices, std::vector<Note>& drums);

        // Processes the end of the stream, appends the remaining notes of the
        // voices and the drums. Returns false if the analysis failed.
        bool finish(std::vector<std::vector<Note>>& voices, std::vector<Note>& drums);

    private:
        struct StreamDeleter
        {
            void operator()(mt3_stream* stream) const;
        };
        using StreamPtr = std::unique_ptr<mt3_stream, StreamDeleter>;

        NoteTranscriber(StreamPtr stream, size_t segmentSize, int sampleRate, int modelRate, size_t maxVoices);

        bool transcribe(bool final, std::vector<std::vector<Note>>& voices, std::vector<Note>& drums);
        bool collect(bool final, std::vector<std::vector<Note>>& voices, std::vector<Note>& drums);

        StreamPtr mStream;
        size_t mSegmentSize;
        StreamResampler mResampler;
        VoiceSplitter mSplitter;
        std::vector<float> mSamples;
        std::vector<float> mBuffer;
    };
} // namespace Mtvp
