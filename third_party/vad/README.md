# Bundled CPU VAD components

These two pinned binaries let subtitle fine tuning run without installing
PotPlayer's optional Whisper components. The plugin calls only `whisper_vad_*`
functions, with two CPU threads and GPU disabled. No transcription model or
speech recognition workflow is included.

- `whisper64.dll`: the tested CPU build of whisper.cpp distributed with
  PotPlayer 1.7.23172 x64 (`Module/Whisper/CPU`). This library also contains ggml
  and llama.cpp code. It imports only Windows `KERNEL32.dll` and `ADVAPI32.dll`.
  The exact upstream commit for this PotPlayer build is not published here;
  its SHA-256 identifies the supported VAD ABI. Do not substitute arbitrary
  whisper.cpp builds without testing their ABI and updating the pinned hash.
- `whisper.bin`: GGML Silero VAD v6.2.0. Its bytes match the
  [upstream model](https://huggingface.co/ggml-org/whisper-vad/blob/main/ggml-silero-v6.2.0.bin)
  exactly; the filename retains PotPlayer's naming convention.

`manifest.json` records sizes, origins and SHA-256 hashes. `build.ps1` verifies
these hashes before packaging. The installer checks the extracted payload,
and the VAD loader checks both files again before use. They are installed beside
`subtitle-tools.exe` in the plugin's version directory, never into PotPlayer's
Whisper directories. Uninstall removes the plugin's copies.

The components use the MIT license. Full notices are in
[`native/THIRD-PARTY.txt`](../../native/THIRD-PARTY.txt), which is also installed.
Upstream sources: [whisper.cpp](https://github.com/ggml-org/whisper.cpp),
[ggml](https://github.com/ggml-org/ggml),
[llama.cpp](https://github.com/ggml-org/llama.cpp),
[Silero VAD](https://github.com/snakers4/silero-vad).
