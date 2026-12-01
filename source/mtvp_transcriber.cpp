#include "mtvp_transcriber.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <iterator>
#include <mt3.h>
#include <numeric>
#include <tuple>
#include <utility>

// StreamResampler (identical to the resampler of the Beat This! Vamp Plugin)

namespace
{
    // The parameters and the filter of core_audio::resample_polyphase (the
    // computations are reproduced exactly so that the coefficients are
    // identical).
    constexpr int gResampleZeros = 14;
    constexpr double gResampleBeta = static_cast<double>(8.6f);
    constexpr int gResampleMaxRatio = 64;
    constexpr int64_t gResampleMaxTaps = 16 * 1024 * 1024;
    constexpr int gResampleMaxRate = 384000;
    // The input samples that are no longer needed are discarded by blocks to
    // avoid moving the buffer at each call.
    constexpr int64_t gResampleDiscardSize = 16384;
    static_assert(2 * static_cast<int64_t>(gResampleZeros) * gResampleMaxRate + 1 <= gResampleMaxTaps, "the filter of the maximum rate exceeds the maximum number of taps");
    constexpr double gPi = 3.14159265358979323846;

    double besselI0(double x)
    {
        auto sum = 1.0;
        auto term = 1.0;
        auto const xx4 = (x * x) / 4.0;
        for(int k = 1; k < 50; k++)
        {
            term *= xx4 / static_cast<double>(k * k);
            sum += term;
            if(term < sum * 1e-15)
            {
                break;
            }
        }
        return sum;
    }

    std::vector<float> buildFilter(int up, int down)
    {
        auto const maxUpDown = std::max(up, down);
        auto const halfLength = gResampleZeros * maxUpDown;
        auto const totalLength = 2 * halfLength + 1;
        auto const cutoff = 1.0 / static_cast<double>(maxUpDown);
        std::vector<float> filter(static_cast<size_t>(totalLength));
        auto const i0Beta = besselI0(gResampleBeta);
        for(int n = 0; n < totalLength; n++)
        {
            auto const k = static_cast<double>(n - halfLength);
            auto const sincArg = k * cutoff;
            auto const sinc = (k == 0.0) ? 1.0 : std::sin(gPi * sincArg) / (gPi * sincArg);
            auto const t = k / static_cast<double>(halfLength);
            auto const windowArg = gResampleBeta * std::sqrt(std::max(0.0, 1.0 - t * t));
            auto const window = besselI0(windowArg) / i0Beta;
            filter[static_cast<size_t>(n)] = static_cast<float>(sinc * window * cutoff);
        }
        return filter;
    }
} // namespace

Mtvp::StreamResampler::StreamResampler(int sourceRate, int targetRate)
{
    // The rates are clamped to the supported range (the upsampling ratio is
    // limited to 64), the filter then never exceeds the maximum number of
    // taps.
    assert(targetRate > 0 && targetRate <= gResampleMaxRate);
    targetRate = std::clamp(targetRate, 1, gResampleMaxRate);
    auto const minSourceRate = (targetRate + gResampleMaxRatio - 1) / gResampleMaxRatio;
    assert(sourceRate >= minSourceRate && sourceRate <= gResampleMaxRate);
    sourceRate = std::clamp(sourceRate, minSourceRate, gResampleMaxRate);
    auto const divisor = std::gcd(sourceRate, targetRate);
    mUp = targetRate / divisor;
    mDown = sourceRate / divisor;
    if(mUp == mDown)
    {
        // The rates are identical, the samples are copied.
        return;
    }
    mFilter = buildFilter(mUp, mDown);
    mHalfLength = (static_cast<int>(mFilter.size()) - 1) / 2;
}

void Mtvp::StreamResampler::process(float const* input, size_t numInput, std::vector<float>& output)
{
    if(numInput == 0)
    {
        return;
    }
    if(mUp == mDown)
    {
        output.insert(output.end(), input, input + numInput);
        return;
    }
    mInput.insert(mInput.end(), input, input + numInput);
    mNumInput += static_cast<int64_t>(numInput);
    compute(false, output);
}

void Mtvp::StreamResampler::finish(std::vector<float>& output)
{
    if(mUp != mDown)
    {
        compute(true, output);
    }
}

void Mtvp::StreamResampler::compute(bool final, std::vector<float>& output)
{
    // See core_audio::resample_polyphase: the output sample i is at the
    // position i * down of the upsampled stream, the input sample j at the
    // position j * up, and the tap of the input sample j for the output sample
    // i is (i * down - j * up) + halfLength. The taps are in [0, 2 *
    // halfLength], hence the output sample i depends on the input samples from
    // (i * down - halfLength) / up (rounded up) to (i * down + halfLength) / up
    // (rounded down). It is only computed once they are all received, unless
    // the end of the signal is known (the samples beyond are zero).
    auto const up = static_cast<int64_t>(mUp);
    auto const down = static_cast<int64_t>(mDown);
    auto const halfLength = static_cast<int64_t>(mHalfLength);
    auto const firstInput = [&](int64_t outputIndex)
    {
        auto const offset = outputIndex * down - halfLength;
        return offset > 0 ? (offset + up - 1) / up : static_cast<int64_t>(0);
    };
    auto const numInput = mNumInput;
    auto const extent = numInput * up - (final ? 0 : halfLength);
    auto const numOutput = extent > 0 ? (extent + down - 1) / down : 0;
    while(mNumOutput < numOutput)
    {
        auto const upPosition = mNumOutput * down;
        auto const start = firstInput(mNumOutput);
        auto const end = std::min(numInput - 1, (upPosition + halfLength) / up);
        auto sum = 0.0;
        auto tap = upPosition + halfLength - start * up;
        for(auto index = start; index <= end; ++index, tap -= up)
        {
            sum += static_cast<double>(mInput[static_cast<size_t>(index - mInputOffset)]) * static_cast<double>(mFilter[static_cast<size_t>(tap)]);
        }
        output.push_back(static_cast<float>(sum * static_cast<double>(mUp)));
        ++mNumOutput;
    }

    // The next output samples only depend on the input samples from the first
    // input sample of the next output sample, the previous ones are discarded.
    auto const numUnneeded = firstInput(mNumOutput) - mInputOffset;
    assert(numUnneeded <= static_cast<int64_t>(mInput.size()));
    if(numUnneeded > gResampleDiscardSize)
    {
        mInput.erase(mInput.begin(), mInput.begin() + static_cast<std::ptrdiff_t>(numUnneeded));
        mInputOffset += numUnneeded;
    }
}

// Voices

namespace
{
    // The end of an active note is unknown (it is after the end of any closed
    // note that it is compared with).
    constexpr double gUnknownEnd = std::numeric_limits<double>::infinity();

    // The order of the notes in the voices: pitch, program, start and end.
    bool isLower(Mtvp::Note const& lhs, Mtvp::Note const& rhs)
    {
        return std::tie(lhs.pitch, lhs.program, lhs.start, lhs.end) < std::tie(rhs.pitch, rhs.program, rhs.start, rhs.end);
    }

    bool overlap(Mtvp::Note const& lhs, Mtvp::Note const& rhs)
    {
        return lhs.start < rhs.end && rhs.start < lhs.end;
    }

    bool isSameOnset(Mtvp::Note const& lhs, Mtvp::Note const& rhs)
    {
        return lhs.pitch == rhs.pitch && lhs.program == rhs.program && lhs.start == rhs.start;
    }

    bool isEarlier(Mtvp::Note const& lhs, Mtvp::Note const& rhs)
    {
        return std::tie(lhs.start, lhs.pitch, lhs.program, lhs.end) < std::tie(rhs.start, rhs.pitch, rhs.program, rhs.end);
    }

    // The times of the notes are single-precision floats (see mt3_note_event),
    // the time of the stream is rounded the same way so that the comparisons
    // with the times of the notes are consistent.
    double toNoteTime(double time)
    {
        return std::isinf(time) ? time : static_cast<double>(static_cast<float>(time));
    }
} // namespace

std::vector<std::vector<Mtvp::Note>> Mtvp::splitVoices(std::vector<Note> const& notes, size_t maxVoices)
{
    std::vector<Note> sorted;
    std::copy_if(notes.cbegin(), notes.cend(), std::back_inserter(sorted), [](auto const& note)
                 {
                     return !note.drum;
                 });
    std::sort(sorted.begin(), sorted.end(), isLower);
    std::vector<size_t> noteVoices(sorted.size(), 0);
    std::vector<std::vector<Note>> voices(maxVoices);
    for(size_t index = 0; index < sorted.size(); ++index)
    {
        auto const& note = sorted.at(index);
        size_t voice = 0;
        for(size_t lowerIndex = 0; lowerIndex < index; ++lowerIndex)
        {
            auto const& lowerNote = sorted.at(lowerIndex);
            if(isLower(lowerNote, note) && overlap(lowerNote, note))
            {
                voice = std::max(voice, noteVoices.at(lowerIndex) + 1);
            }
        }
        noteVoices[index] = voice;
        if(voice < maxVoices)
        {
            voices[voice].push_back(note);
        }
    }
    for(auto& voiceNotes : voices)
    {
        std::sort(voiceNotes.begin(), voiceNotes.end(), isEarlier);
    }
    return voices;
}

Mtvp::VoiceSplitter::VoiceSplitter(size_t maxVoices)
: mMaxVoices(maxVoices)
{
}

void Mtvp::VoiceSplitter::update(std::vector<Note> const& closed, std::vector<Note> const& active, double time, std::vector<std::vector<Note>>& voices)
{
    // The closed notes end the active notes with the same onset (or are new
    // notes if they were never active at an update).
    for(auto const& note : closed)
    {
        auto it = std::find_if(mEntries.begin(), mEntries.end(), [&](auto const& entry)
                               {
                                   return !entry.closed && isSameOnset(entry.note, note);
                               });
        if(it != mEntries.end())
        {
            it->note.end = note.end;
            it->closed = true;
        }
        else
        {
            mEntries.push_back({note, true});
        }
    }
    // The active notes that are not yet known are added.
    std::vector<bool> matched(mEntries.size(), false);
    for(auto const& note : active)
    {
        auto found = false;
        for(size_t index = 0; index < matched.size() && !found; ++index)
        {
            auto const& entry = mEntries.at(index);
            if(!matched.at(index) && !entry.closed && isSameOnset(entry.note, note))
            {
                matched[index] = true;
                found = true;
            }
        }
        if(!found)
        {
            Entry entry;
            entry.note = note;
            entry.note.end = gUnknownEnd;
            mEntries.push_back(entry);
        }
    }
    auto const noteTime = toNoteTime(time);
    decide(noteTime);
    generate(voices);
    prune(noteTime);
}

void Mtvp::VoiceSplitter::finish(std::vector<Note> const& closed, std::vector<std::vector<Note>>& voices)
{
    update(closed, {}, gUnknownEnd, voices);
    // All the notes are closed at the end of the stream (the remaining notes
    // are generated anyway).
    for(auto& entry : mEntries)
    {
        if(!entry.closed)
        {
            std::cerr << "MT3: a note is still active at the end of the stream\n";
            entry.closed = true;
        }
    }
    decide(gUnknownEnd);
    generate(voices);
    mEntries.clear();
}

void Mtvp::VoiceSplitter::decide(double time)
{
    // The notes are decided in the order of the voices, hence the lower notes
    // are decided before the notes that they overlap. A note can be decided
    // once it is closed and the stream has reached its end (the unknown notes
    // start after its end, hence they don't overlap it).
    std::vector<size_t> indices;
    for(size_t index = 0; index < mEntries.size(); ++index)
    {
        if(!mEntries.at(index).decided)
        {
            indices.push_back(index);
        }
    }
    std::sort(indices.begin(), indices.end(), [this](auto lhs, auto rhs)
              {
                  return isLower(mEntries.at(lhs).note, mEntries.at(rhs).note);
              });
    for(auto const index : indices)
    {
        auto& entry = mEntries.at(index);
        if(!entry.closed || entry.note.end > time)
        {
            continue;
        }
        size_t voice = 0;
        auto decidable = true;
        for(auto const& lowerEntry : mEntries)
        {
            if(isLower(lowerEntry.note, entry.note) && overlap(lowerEntry.note, entry.note))
            {
                if(!lowerEntry.decided)
                {
                    decidable = false;
                    break;
                }
                voice = std::max(voice, lowerEntry.voice + 1);
            }
        }
        if(decidable)
        {
            entry.decided = true;
            entry.voice = voice;
        }
    }
}

void Mtvp::VoiceSplitter::generate(std::vector<std::vector<Note>>& voices)
{
    voices.resize(mMaxVoices);
    std::vector<size_t> indices;
    for(size_t index = 0; index < mEntries.size(); ++index)
    {
        if(!mEntries.at(index).generated)
        {
            indices.push_back(index);
        }
    }
    std::sort(indices.begin(), indices.end(), [this](auto lhs, auto rhs)
              {
                  return isEarlier(mEntries.at(lhs).note, mEntries.at(rhs).note);
              });
    for(auto const index : indices)
    {
        auto& entry = mEntries.at(index);
        if(!entry.decided)
        {
            break;
        }
        entry.generated = true;
        if(entry.voice < mMaxVoices)
        {
            voices[entry.voice].push_back(entry.note);
        }
    }
}

void Mtvp::VoiceSplitter::prune(double time)
{
    // The generated notes are kept as long as they can overlap a note that
    // is not decided or not yet known.
    auto bound = time;
    for(auto const& entry : mEntries)
    {
        if(!entry.decided)
        {
            bound = std::min(bound, entry.note.start);
        }
    }
    mEntries.erase(std::remove_if(mEntries.begin(), mEntries.end(), [&](auto const& entry)
                                  {
                                      return entry.generated && entry.note.end <= bound;
                                  }),
                   mEntries.end());
}

// NoteTranscriber

void Mtvp::NoteTranscriber::StreamDeleter::operator()(mt3_stream* stream) const
{
    mt3_stream_free(stream);
}

std::unique_ptr<Mtvp::NoteTranscriber> Mtvp::NoteTranscriber::create(mt3_context& context, int sampleRate, size_t maxVoices)
{
    StreamPtr stream(mt3_stream_init(&context));
    auto const segmentSize = static_cast<size_t>(mt3_segment_samples(&context));
    if(stream == nullptr || segmentSize == 0)
    {
        return nullptr;
    }
    // The constructor is private (std::make_unique cannot be used).
    return std::unique_ptr<NoteTranscriber>(new NoteTranscriber(std::move(stream), segmentSize, sampleRate, static_cast<int>(mt3_sample_rate(&context)), maxVoices));
}

Mtvp::NoteTranscriber::NoteTranscriber(StreamPtr stream, size_t segmentSize, int sampleRate, int modelRate, size_t maxVoices)
: mStream(std::move(stream))
, mSegmentSize(segmentSize)
, mResampler(sampleRate, modelRate)
, mSplitter(maxVoices)
{
}

Mtvp::NoteTranscriber::~NoteTranscriber() = default;

bool Mtvp::NoteTranscriber::process(float const* samples, size_t numSamples, std::vector<std::vector<Note>>& voices, std::vector<Note>& drums)
{
    mResampler.process(samples, numSamples, mSamples);
    return transcribe(false, voices, drums);
}

bool Mtvp::NoteTranscriber::finish(std::vector<std::vector<Note>>& voices, std::vector<Note>& drums)
{
    mResampler.finish(mSamples);
    return transcribe(true, voices, drums);
}

bool Mtvp::NoteTranscriber::transcribe(bool final, std::vector<std::vector<Note>>& voices, std::vector<Note>& drums)
{
    // The complete segments are transcribed as soon as they are received, the
    // last segment of the stream can be shorter (it is padded by MT3).
    size_t position = 0;
    auto result = true;
    while(result && mSamples.size() - position >= mSegmentSize)
    {
        result = mt3_stream_segment(mStream.get(), mSamples.data() + position, static_cast<int>(mSegmentSize)) == 0;
        position += mSegmentSize;
        result = result && collect(false, voices, drums);
    }
    if(result && final)
    {
        if(position < mSamples.size())
        {
            result = mt3_stream_segment(mStream.get(), mSamples.data() + position, static_cast<int>(mSamples.size() - position)) == 0;
            position = mSamples.size();
        }
        result = result && mt3_stream_finish(mStream.get()) == 0 && collect(true, voices, drums);
    }
    mSamples.erase(mSamples.begin(), mSamples.begin() + static_cast<std::ptrdiff_t>(std::min(position, mSamples.size())));
    return result;
}

bool Mtvp::NoteTranscriber::collect(bool final, std::vector<std::vector<Note>>& voices, std::vector<Note>& drums)
{
    auto const toNote = [](mt3_note_event const& event)
    {
        Note note;
        note.start = static_cast<double>(event.start_time);
        note.end = static_cast<double>(event.end_time);
        note.pitch = event.pitch;
        note.program = event.is_drum ? 0 : event.program;
        note.drum = event.is_drum;
        return note;
    };

    mt3_result result{};
    if(mt3_stream_take_notes(mStream.get(), &result) != 0)
    {
        return false;
    }
    std::vector<Note> closed;
    std::vector<Note> newDrums;
    for(int index = 0; index < result.n_notes; ++index)
    {
        auto const note = toNote(result.notes[index]);
        (note.drum ? newDrums : closed).push_back(note);
    }
    mt3_result_free(&result);

    // The drums are closed at their onset (with a fixed duration), hence they
    // are final.
    std::sort(newDrums.begin(), newDrums.end(), isEarlier);
    drums.insert(drums.end(), newDrums.cbegin(), newDrums.cend());

    if(final)
    {
        mSplitter.finish(closed, voices);
        return true;
    }
    std::vector<mt3_note_event> events(static_cast<size_t>(std::max(mt3_stream_active_notes(mStream.get(), nullptr, 0), 0)));
    auto const numActive = mt3_stream_active_notes(mStream.get(), events.data(), static_cast<int>(events.size()));
    std::vector<Note> active;
    for(int index = 0; index < numActive && index < static_cast<int>(events.size()); ++index)
    {
        active.push_back(toNote(events.at(static_cast<size_t>(index))));
    }
    mSplitter.update(closed, active, mt3_stream_time(mStream.get()), voices);
    return true;
}
