# FFmpeg H.264 Motion Vector Extraction (C++)

Boilerplate for extracting motion vectors from H.264 video using FFmpeg's libavcodec. Motion vectors are exported as frame side data when the decoder is opened with `flags2=+export_mvs`.

## Requirements

- CMake ≥ 3.14
- C++17
- FFmpeg development libraries (`libavcodec`, `libavformat`, `libavutil`)

### Install FFmpeg dev (Ubuntu/Debian)

```bash
sudo apt update
sudo apt install build-essential cmake pkg-config
sudo apt install libavcodec-dev libavformat-dev libavutil-dev
```

If your distro bundles FFmpeg as one package, try `libavdevice-dev` or search for `ffmpeg` / `libav*` dev packages so that `pkg-config` can find `libavcodec`, `libavformat`, and `libavutil`.

## Build

```bash
mkdir build && cd build
cmake ..
make
```

## Usage

```bash
./extract_mvs <path_to_h264_video>
```

Output is CSV to stdout: one line per motion vector, with columns:

- `framenum` – decoded frame index
- `source` – prediction direction (-1 forward, 0 current, 1 backward)
- `blockw`, `blockh` – block size
- `srcx`, `srcy` – source block position
- `dstx`, `dsty` – destination block position
- `flags` – MV flags (hex)
- `motion_x`, `motion_y` – motion in x/y (in `motion_scale` units)
- `motion_scale` – scale for motion_x/motion_y

## API (in-code)

- **`H264MvExtractor`** – open a file, then call `decodeNextFrame()` in a loop. After each `true` return, use `getMotionVectors(std::vector<MotionVector>&)` to get MVs for that frame.
- **`MotionVector`** – struct with the fields above (C++ view of `AVMotionVector`).

## Notes

- Motion vectors are only present when the decoder supports and exports them (e.g. H.264 with `export_mvs`). Not all frames or codecs will have MVs.
- Values are in luma block units; scale to pixel resolution using block size and `motion_scale` as needed.
