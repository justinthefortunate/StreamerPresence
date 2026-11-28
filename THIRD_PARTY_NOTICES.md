# Third-party notices

Streamer Presence uses third-party software under its own licenses. The MIT license for original application source does not replace their terms.

| Component | Upstream | License |
|---|---|---|
| OpenCV 4.14.0 | https://opencv.org/License/ | Apache-2.0 and included third-party notices |
| NanoDet detector model | https://github.com/opencv/opencv_zoo/tree/main/models/object_detection_nanodet | Apache-2.0 |
| wxWidgets 3.3.3 | https://wxwidgets.org/about/licence/ | wxWindows Library Licence 3.1 with binary distribution exception |
| Boost 1.92.0 | https://www.boost.org/LICENSE_1_0.txt | BSL-1.0 |
| Inno Setup | https://jrsoftware.org/isinfo.php | Inno Setup License |

This software is based in part on the work of the Independent JPEG Group.

The installer is built using Inno Setup by Jordan Russell and Martijn Laan. The installed licenses directory contains the dependency notices collected from vcpkg and the installer tool's license. The model's Apache 2.0 license is in the models directory.

The bundled `object_detection_nanodet_2022nov.onnx` matches the SHA-256 published by OpenCV at https://huggingface.co/opencv/object_detection_nanodet/blob/main/object_detection_nanodet_2022nov.onnx:

`4b82da9944b88577175ee23a459dce2e26e6e4be573def65b1055dc2d9720186`

See [dependency review](docs/dependency-audit.md) for the audited revision, remaining limitations, and the build-only exception. This is a noncommercial release candidate. Inno Setup requests commercial users purchase a license; reassess that requirement if the project is used commercially.

Streamer Presence is not affiliated with Streamlabs or the listed third-party projects.
