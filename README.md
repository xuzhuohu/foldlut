# FoldLUT ×4

This is a CPU reference implementation of FoldLUT in C++11. It includes the
weights, a sample input, and a reference output for checking your build.
You only need a C++ compiler and the standard library.

## Build and verify

Run the commands from the directory containing `weights.txt` and `baby_lr.png`.
Each run writes `baby_hr.png` and replaces any existing file with that name.

### Linux or WSL (GCC)

```sh
g++ -O2 -std=c++11 main.cpp foldlut_core.cpp process.cpp -o infer
./infer --verify
```

### Windows (Visual Studio 2022)

Open **x64 Native Tools Command Prompt for VS 2022** with the C++ build
tools installed, then change to the project directory.

```bat
cl /nologo /O2 /EHsc /std:c++14 /utf-8 /D_CRT_SECURE_NO_WARNINGS main.cpp foldlut_core.cpp process.cpp /Fe:infer.exe
.\infer.exe --verify
```

### Expected output

```text
wrote baby_hr.png (512x512)
pixels compared : 786432
mismatches      : 0
max abs diff    : 0
BIT-EXACT PASS
```

The sample input is a 128 × 128 RGB image. The output is 512 × 512.
The `pixels compared` line counts individual RGB channel values
(512 × 512 × 3 = 786,432).

`--verify` compares the computed RGB values with the decoded reference
image, `baby_hr_golden.png`. An exact match returns exit code 0. A mismatch
or a reported file error returns 1. Two PNG files can encode identical RGB
values even if their file sizes or checksums differ.

The reference image is the expected program output. Use a separate
ground-truth image for quality metrics such as PSNR or SSIM.

## Use your own image

1. Copy the example directory to preserve the original files.
2. In the copy, replace `baby_lr.png` with an 8-bit, non-interlaced RGB or
   RGBA PNG. The program ignores alpha. Grayscale and indexed PNGs are
   unsupported.
3. Run `./infer` on Linux or WSL, or `.\infer.exe` on Windows.
4. Open `baby_hr.png`. The output is an 8-bit RGB image with four times
   the input width and height.

**Use images at least 4 pixels wide and 4 pixels high.** The program
assumes this minimum and does not check it. Rectangular images work.
Use trusted input files and the supplied weights.

For a custom `--verify` run, replace `baby_hr_golden.png` with the expected
output for your input. The bundled reference only applies to the sample.

## Files

| File | Purpose |
| --- | --- |
| `main.cpp` | Command-line entry point and verification |
| `foldlut_core.hpp`, `foldlut_core.cpp` | C++ inference interface and implementation |
| `process.cpp` | PNG reader and writer |
| `weights.txt` | Weights required at runtime |
| `baby_lr.png` | Sample input |
| `baby_hr_golden.png` | Reference for the sample |
| `baby_hr.png` | Generated output |

## Related work

1. Younghyun Jo and Seon Joo Kim. [Practical Single-Image Super-Resolution Using Look-Up Table](https://openaccess.thecvf.com/content/CVPR2021/papers/Jo_Practical_Single-Image_Super-Resolution_Using_Look-Up_Table_CVPR_2021_paper.pdf). CVPR 2021.
2. Jiacheng Li et al. [MuLUT: Cooperating Multiple Look-Up Tables for Efficient Image Super-Resolution](https://www.ecva.net/papers/eccv_2022/papers_ECCV/papers/136780234.pdf). ECCV 2022.
3. Cheng Ma et al. [Learning Series-Parallel Lookup Tables for Efficient Image Super-Resolution](https://www.ecva.net/papers/eccv_2022/papers_ECCV/papers/136770309.pdf). ECCV 2022.
4. Huanan Li et al. [TinyLUT: Tiny Look-Up Table for Efficient Image Restoration at the Edge](https://proceedings.neurips.cc/paper_files/paper/2024/hash/9b01c4a7d3fc49875dad3c13848bcd9e-Abstract-Conference.html). NeurIPS 2024.

## License

The [MIT License](LICENSE) applies only to `main.cpp`, `foldlut_core.cpp`,
`foldlut_core.hpp`, and `process.cpp`.

The model weights (`weights.txt`) require separate permission from the
rights holder. The PNG images are also excluded from the MIT License.
