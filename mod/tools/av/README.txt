dcme_av.dll - reads the videos of mods that Windows itself cannot.

What is in it
  FFmpeg 9.1 as released (https://ffmpeg.org), LGPL 2.1 or later, not changed:
  only the reader of MP4 / MOV and the decoders of H.264 and AAC.
  Two files of the mod: mod\src\runtime\dcme_av.cpp and dc_movie_av.inl.

The source of FFmpeg
  ffmpeg-9.1.tar.xz, from https://ffmpeg.org/releases/
  sha256 1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433

How it is built
  build.sh (under WSL), with the compiler of this package (mod\tools\llvm).

Your own build
  Put your dcme_av.dll into data\ of the game. The calls it needs are at the
  end of dcme_av.cpp. Without the file the game plays only the videos Windows
  can read.
