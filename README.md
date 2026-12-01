# MT3 Vamp Plugin

<p align="center">
    <a href="https://github.com/Ircam-Partiels/mt3-vamp-plugin/actions/workflows/ci.yml"><img src="https://github.com/Ircam-Partiels/mt3-vamp-plugin/actions/workflows/ci.yml/badge.svg" alt="Workflows"></a>
  </p>

The MT3 plugin is an implementation of the [MT3](https://github.com/magenta/mt3) multi-instrument music transcription model, developed by Magenta (Google), as a [Vamp plugin](https://www.vamp-plugins.org/). It generates the **notes** with their pitch (in Hz) and their duration, with the **MIDI note** and the **program** (General MIDI instrument) as extra outputs. The notes are split into monophonic **voices** (when two notes overlap, the lower note is in a lower voice), and the **drum hits** are generated on a dedicated output, labelled with the name of their General MIDI percussion key.

The audio stream is analyzed by segments of 2.048 seconds, with exactly the same result as the analysis of the whole stream (the notes are generated with a latency of a few seconds and the memory does not depend on the duration of the audio).

The MT3 model is embedded in the plugin (so you don't have to download anything to start experimenting).

The MT3 Vamp Plugin has been designed for use in the free audio analysis application [Partiels](https://forum.ircam.fr/projects/detail/partiels/). The names of the notes, of the instruments and of the percussions are defined with the version 0.0.9 of the [Ircam Vamp Extension](https://github.com/Ircam-Partiels/ircam-vamp-extension) (names of the values of the extra outputs).

## Installation

Download the MT3 Vamp plugin installation package for your operating system from the [Releases](https://github.com/Ircam-Partiels/mt3-vamp-plugin/releases) section and run the installer.

## Use

Launch the Partiels application. In a new or existing document, create a new analysis track with the MT3 plugin and select the Notes output (or the Drums output). The number of voices of the notes can be changed in the properties of the track, and the MIDI note and the program of each note are displayed with their number and their name (for example *60 (C4)* and *40 (Violin)*), as the percussion keys of the drum hits (for example *38 (Acoustic Snare)*). Please refer to the manual available in the [Releases](https://github.com/Ircam-Partiels/mt3-vamp-plugin/releases) section for further information.

## Compilation

The compilation system is based on [CMake](https://cmake.org/), for example:
```
git submodule update --init --recursive
cmake . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest -C Release -VV --test-dir build
```

Only the implementation of MT3 of [CrispASR](https://github.com/CrispStrobe/CrispASR) (and its ggml library) is compiled. The submodule is the `dev/mt3-vamp` branch of the [Ircam-Partiels fork](https://github.com/Ircam-Partiels/CrispASR/tree/dev/mt3-vamp) of CrispASR, which exposes the streaming transcription of MT3 (`mt3_stream_*`) so that the audio stream can be analyzed segment by segment (it should be proposed upstream).

## Credits

- **[MT3 Vamp plugin](https://www.ircam.fr/)** by Pierre Guillot at IRCAM IMR Department
- **[MT3](https://github.com/magenta/mt3)** model by Josh Gardner, Ian Simon, Ethan Manilow, Curtis Hawthorne and Jesse Engel, Magenta
- **[CrispASR](https://github.com/CrispStrobe/CrispASR)** by CrispStrobe for the implementation of MT3 with ggml
- **[Vamp SDK](https://github.com/vamp-plugins/vamp-plugin-sdk)** by Chris Cannam, copyright (c) 2005-2024 Chris Cannam and Centre for Digital Music, Queen Mary, University of London.
- **[Ircam Vamp Extension](https://github.com/Ircam-Partiels/ircam-vamp-extension)** by Pierre Guillot at [IRCAM IMR department](https://www.ircam.fr/).
- **[Afternoon latin Guitar](https://freemusicarchive.org/music/greg-kirkelie/acoustic-guitar/afternoon-latin-guitar/)** by [Greg Kirkelie](https://freemusicarchive.org/music/greg-kirkelie/) (album [Acoustic Guitar](https://freemusicarchive.org/music/greg-kirkelie/acoustic-guitar), Free Music Archive), licensed under [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/), for the audio excerpt of the test document.

## License

The MT3 Vamp Plugin is distributed under the [MIT License](LICENSE). It includes third-party software and models that remain under their own licenses:

| Component | License |
| --- | --- |
| [CrispASR](https://github.com/CrispStrobe/CrispASR) (implementation of MT3 and loader of the GGUF models) | [MIT License](CrispASR/LICENSE) |
| [ggml](https://github.com/CrispStrobe/ggml) (included in CrispASR) | [MIT License](CrispASR/ggml/LICENSE) |
| [Vamp Plugin SDK](https://github.com/vamp-plugins/vamp-plugin-sdk) | MIT-style license (and BSD 3-Clause for KissFFT) |
| [Ircam Vamp Extension](https://github.com/Ircam-Partiels/ircam-vamp-extension) | [MIT License](ircam-vamp-extension/LICENSE) |
| [MT3](https://github.com/magenta/mt3) model (multi-instrument checkpoint) by Magenta | [Apache License 2.0](resource/MT3-LICENSE.txt) |

The embedded model is the GGUF conversion of the [CrispASR](https://huggingface.co/cstr/mt3-GGUF) project. The [third-party notices](resource/ThirdPartyNotices.txt) and the full texts of the licenses are copied into the `Resources/licenses` folder of the plugin bundle, hence they are distributed with the plugin and the installers.

The audio excerpt of the Partiels test document ([test/Greg Kirkelie - Afternoon latin Guitar.wav](test/Greg%20Kirkelie%20-%20Afternoon%20latin%20Guitar.wav)) is a mono excerpt of [Afternoon latin Guitar](https://freemusicarchive.org/music/greg-kirkelie/acoustic-guitar/afternoon-latin-guitar/) by [Greg Kirkelie](https://freemusicarchive.org/music/greg-kirkelie/), licensed under the [Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International License](https://creativecommons.org/licenses/by-nc-sa/4.0/). It is not covered by the MIT License and is not distributed with the plugin and the installers.
