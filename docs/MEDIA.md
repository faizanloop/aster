# Open pictures and play short clips in Reader

Aster can display pictures and play silent video from an optional read-only library. Import your own trusted files on the build host before starting the VM. The importer decodes them once and writes frames that Reader can display directly. Keep the originals, since the conversion reduces resolution and color depth and drops audio.

## Create a library

Use Python with Pillow for pictures. Video and animated GIFs also use a current FFmpeg build with the `fd` input protocol. Check with `ffmpeg -hide_banner -protocols`. No codecs are needed to list or attach an existing library.

From the repository root, replace the sample filenames with paths to your own media. A single picture works too.

```sh
python3 tools/media.py create Library.disk photo.jpg clip.mp4
python3 tools/media.py list Library.disk
python3 tools/run.py --media media/workshop-core --lite --state ./workshop-state --library Library.disk
```

Use **F1**, type **Reader** and press **Enter**, then press **M**.

| Key | Action |
|---|---|
| Up or Down | Select an item |
| Enter | Open the selected item |
| Space | Play or pause a clip |
| Left or Right | Seek one second |
| Home or End | Jump to the first or last frame |
| Esc | Return from a picture or clip to the library |
| H | Return to Reader's start page |

## Import limits

- Choose 1 to 32 local regular files. Give each one a unique basename of 1 to 39 printable ASCII characters. Symlinks are rejected.
- JPEG, PNG, BMP, WebP and GIF stills can be up to 64 MiB and 36 megapixels. Pictures fit within 640 × 360. Transparency is composited over black.
- MP4, MOV, M4V, WebM and MKV files can be up to 512 MiB. The codecs supported depend on the host FFmpeg build. Animated GIFs use the 64 MiB picture input limit. Convert animated PNG or WebP to a video first.
- Clips fit a 320 × 180 frame with black bars where needed. The default is 10 frames per second. Use `python3 tools/media.py create --fps 6 Smaller.disk clip.mp4` to trade smoothness for disk space. Valid rates run from 1 to 24 fps. Playback speed also depends on VM performance.
- Each clip has a 7,200-frame limit and a 120-second host conversion timeout. The whole library must fit within 1 GiB. At 10 fps a minute takes about 66 MiB. Trim long clips before importing.
- The importer checks the index and publishes a new file only after all conversions succeed. To change the selection, create a library under a new name and supply its path on the next boot.

## Data and trust

The importer runs host codecs with your user privileges. Keep Pillow and FFmpeg updated. Use a private folder and media you trust. The tool accepts local files only. FFmpeg receives an already opened input descriptor and a specific container format. Aster needs neither network access nor a shared host folder for playback. The library is readable in the VM and contains unencrypted pixels and basenames. The index checks do not authenticate the data.

The first 512-byte sector starts with `ASTMED01` and a little-endian 32-bit item count. The next four sectors contain 32 entries, each packed as `<40sIIIIII`. Fields are a zero-padded, NUL-terminated name, width, height, frame count, fps, absolute byte offset and byte length. One frame with zero fps denotes a still. Contiguous, row-major, little-endian RGB565 frames begin at byte 2560. Only the end of the library is padded to a 512-byte boundary.
