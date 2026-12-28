### This folder contains a Bink-video codec

Implementation is based on ffmpeg library source code (LGPLv2.1+).
The license of this folder is therefore the LGPL 2.1 or later ([COPYING.LGPLv2.1](COPYING.LGPLv2.1)), not the MIT license of the rest of the repository.
Copyright of the original: (c) 2007-2011 Peter Ross, (c) 2009 Daniel Verkamp, (c) 2009 Konstantin Shishkov.
Codec itself is completely independent unit, which does not require any other OpenGothic parts in order to work - fell free to use it for your open-source game remake.

Classes:
* Bink::Video - video codec
* Bink::Frame - frame image
* Bink::Video::Input - data input adapter
* Bink::Frame::Plane - one of YUV planes

Usage example:
```c++
#include <bink/video.h>

MyInput     fin(filename); // see Bink::Video::Input
Bink::Video vid(&fin);
for(size_t i=0; i<vid.frameCount(); ++i) {
  auto& f = vid.nextFrame();

  char buf[256]={};
  std::snprintf(buf,sizeof(buf),"%s_%d.tga",savename,i);
  saveImage(f,buf);
  }
```
