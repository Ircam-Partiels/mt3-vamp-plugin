<h1 align="center">MT3 Vamp Plugin Manual</h1>

<p align="center">
<i>Version APPVERSION for Windows, Mac & Linux</i><br>
<i>Manual by Pierre Guillot</i><br>
<a href="https://www.ircam.fr">www.ircam.fr</a><br><br>
</p>

<p align="center">
<img src="../resource/Ircam-logo-noir-RS.png" alt="Example" width="200"/>
</p>

## Table of contents

1. [Introduction](#introduction)
2. [Requirements](#requirements)
3. [Installation](#installation)
4. [Outputs](#outputs)
5. [Analysis](#analysis)
6. [Model](#model)
7. [Use cases and limitations](#use-cases-and-limitations)
8. [Credits](#credits)

## Introduction

The MT3 plugin is an implementation of the [MT3](https://github.com/magenta/mt3) multi-instrument music transcription model, developed by Magenta (Google), as a [Vamp plugin](https://www.vamp-plugins.org/).

MT3 is a transformer model (T5 architecture) that reads the spectrogram of the audio and writes a sequence of MIDI-like events: the onsets and the offsets of the notes with their pitch and their instrument (General MIDI program), and the drum hits. A single model transcribes several instruments at once (piano, guitar, bass, strings, winds, voice, synthesizers, drums, etc.).

The MT3 Vamp Plugin has been designed for use in the free audio analysis application [Partiels](https://forum.ircam.fr/projects/detail/partiels/).

## Requirements

- Windows 10
- MacOS 13.3 (ARM)
- Linux

## Installation

Use the installer for your operating system (on Linux, run the *Install.sh* script of the archive). The plugin bundle *ircammt3.vamp*, which contains the dynamic library, the category file and the model, will be installed in your operating system's Vamp plugin installation directory:
- Linux: `~/vamp`
- MacOS: `/Library/Audio/Plug-Ins/Vamp`
- Windows: `C:\Program Files\Vamp Plugins`

## Outputs

The plugin has two kinds of outputs:

- **Notes**: the notes with their pitch in Hz (equal temperament with A4 at 440 Hz) and their duration. As MT3 transcribes polyphonic music (several notes and several instruments at the same time), the notes are split into monophonic **voices**: when two notes overlap, the lower note is in a lower voice (the voice *1* is the lowest voice), and the same pitch played by two instruments is split into two voices (ordered by program). The number of voices is controlled by the host (8 by default, up to 32), the notes of the higher voices are ignored. The value range of the notes goes from 0 Hz to half the sample rate of the audio (the Nyquist frequency), like a spectrogram, so that the notes can be overlaid on it. Each note also has extra outputs:
  - **MIDI Note**: the MIDI note number of the note, named with the number and the name of the note (for example *60 (C4)*).
  - **Program**: the General MIDI program of the instrument (*0* for the Acoustic Grand Piano, *40* for the Violin...), named with the number and the name of the instrument (for example *40 (Violin)*).

  In Partiels, the voices are displayed in a single track, and the program of a note is displayed with the name of its instrument.
- **Drums**: the drum hits labelled with the name of their General MIDI percussion key (for example *Acoustic Snare*), with an extra output:
  - **Percussion Key**: the General MIDI percussion key of the drum hit (*36* for the Bass Drum 1, *38* for the Acoustic Snare, *42* for the Closed Hi-Hat...), named with the number and the name of the percussion (for example *38 (Acoustic Snare)*).

The names of the values of the extra outputs (the notes, the instruments and the percussions) are defined with the Ircam Vamp Extension (version 0.0.9) and are displayed by the hosts that support them (Partiels).

## Analysis

The model analyzes the audio at 16 kHz (the audio stream is resampled) and mono (the plugin only accepts one channel, the host mixes the channels). The plugin has no parameter (the number of voices is controlled by the host).

The audio stream is analyzed by segments of 2.048 seconds, as the reference implementation of the model does: each segment is transcribed independently by the model, and the notes that cross the boundaries of the segments are continued by the decoding of the following segment. The notes are generated progressively, as soon as they are finished and their voice is known (the notes that overlap a long note are generated once the long note is finished), and the memory used by the analysis does not depend on the duration of the audio stream. The result is exactly the same as the analysis of the whole audio stream at once.

## Model

The plugin uses the multi-instrument checkpoint of MT3 converted to the GGUF format by the [CrispASR](https://huggingface.co/cstr/mt3-GGUF) project, with its weights stored as 16-bit floating-point numbers. It is embedded in the Resources folder of the plugin bundle.

## Use cases and limitations

MT3 transcribes polyphonic and multi-instrument music, but its accuracy depends on the instrumentation: it is better on the instruments and the styles of its training datasets than on other timbres. The identification of the instrument is less reliable than the transcription of the notes: the notes of a phrase can be split between several instruments of the same family, and the same note can be transcribed for several instruments (the doubled notes are then in distinct voices). The model doesn't estimate the velocity of the notes, and the drum hits have no duration. As the model decodes the events one by one, a passage can occasionally contain missing or repeated notes, in particular in very dense music.

## Credits

- **[MT3 Vamp plugin](https://www.ircam.fr/)** by Pierre Guillot at IRCAM
- **[MT3](https://github.com/magenta/mt3)** model by Josh Gardner, Ian Simon, Ethan Manilow, Curtis Hawthorne and Jesse Engel, Magenta (*MT3: Multi-Task Multitrack Music Transcription*, ICLR 2022)
- **[CrispASR](https://github.com/CrispStrobe/CrispASR)** for the implementation of MT3 with [ggml](https://github.com/ggml-org/ggml) and the conversion of the model
- **[Vamp](https://www.vamp-plugins.org)** by the Centre for Digital Music, Queen Mary, University of London

The MT3 Vamp Plugin is distributed under the MIT License. The code and the weights of MT3 are distributed under the Apache License 2.0, CrispASR and ggml under the MIT License, and the other third-party libraries under permissive licenses (MIT, BSD 3-Clause). The third-party notices and the full texts of the licenses are in the Resources/licenses folder of the plugin bundle.
