# Third-Party Notices and Licenses

KastCity is an open-source Turkish fork/derivative built upon open-source projects and libraries. All original copyright notices, SPDX headers (including `src/kc_ttpf.cpp`), and license terms are preserved below.

---

## 1. Kerosene (MIT License)

KastCity is developed as a Turkish fork/derivative based on **Kerosene** (<https://github.com/ACDevkit/Kerosene> | <https://kerosene.gg>).

```text
MIT License

Copyright (c) 2026 ACDevkit and the Kerosene contributors (https://github.com/ACDevkit/Kerosene, https://kerosene.gg)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

---

## 2. Microsoft silicon-rans (MIT License)

The rANS model tables (`kBase`, `kFreq`, `kRf`, `kRs`, `kRn`) and per-lane decoder in `src/kc_ttpf.cpp` are ported from `mdu_minirans.v` in Microsoft's **silicon-rans**.

```text
MIT License

Copyright (c) Microsoft Corporation.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE
```

---

## 3. bcpack-rs (MIT OR Apache-2.0)

The rANS lane decoder, BCPack BC7 block rebuild, Gfx10 mip layout/detiling, and BC7/BC1 pixel decoding in `src/kc_ttpf.cpp` are a C++ port of **bcpack-rs** (<https://github.com/Ahmet-Dedeler/bcpack-rs>), dual-licensed under `MIT OR Apache-2.0` (used under the MIT License).

```text
MIT License

Copyright (c) 2026 Ahmet Dedeler

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

---

## 4. ViceHook SDK (MIT License & CC BY 4.0 NativeDB)

GTA VI 1.0.2.1 plugin/native hook SDK from **ViceHook** (<https://github.com/0x000NULL/vicehook>). See `sdk/vicehook/LICENSE` and `sdk/vicehook/NOTICE.md` for full third-party notices (including GTA VI NativeDB under CC BY 4.0 and MinHook under BSD 2-Clause).

```text
MIT License

Copyright (c) 2026 Ethan Aldrich

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

---

## 5. Additional Technical References & Runtime Components

- **paryzius (`ttpf-viewer`) & SixNG format notes:** Gfx10 detiling, mip-tail placement, and RDS5/ETPF texture store format references used in `src/kc_ttpf.cpp`.
- **MurmurHash3_x64_128:** Austin Appleby's public-domain hashing algorithm.
- **Microsoft Edge WebView2:** Used dynamically at runtime for the in-game 2D Phone and CarPlay interface (requires Microsoft Edge WebView2 Runtime installed on the user's system).


## v1.2.0 Upstream Updates
- **ViceHook SDK & DLL (`v0.38.1`)**: Official signed release by `0x000NULL` (https://github.com/0x000NULL/vicehook/releases).
- **Kerosene (`v0.15.6-alpha`, MIT License)**: Selected MIT-licensed fixes (`search_text.h`, `training_rewards.h`, `vehshop_tires.h`, and Mod Shop wheel/rim repair logic) from https://github.com/ACDevkit/Kerosene.
