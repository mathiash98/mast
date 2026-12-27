<sub>[Mast](../README.md) / [Docs](../README.md#docs) / Performance</sub>

# Performance

**Mast beside native arm64 code, and beside Wine with FEX.** Measured on 25 December 2026, and the first table again on 26 December, on an Apple M6 with macOS 27.4. Wine is MetalSharp-Wine 17.0 with
FEX; Mast is a development build for Apple silicon, newer than 1.0.1: there the AVX2 row takes 1.27× as long as native code.

> [!NOTE]
> Mast is in early development. These numbers are from one Mac and change from build to build. The build for Rosetta 2 has speeds of its own, which are still to be measured.

**On this page:** [Running code](#running-code) · [Opening a window](#opening-a-window) · [Measure it yourself](#measure-it-yourself)

## Running code

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="../assets/docs/performance-code-dark.svg">
  <img src="../assets/docs/performance-code-light.svg" width="100%" alt="Mast and Wine with FEX next to native arm64 code, in nanoseconds for one step of seventeen tests. The numbers are in the table below.">
</picture>

<details>
<summary>The numbers as text</summary>

<!-- python3 tools/performance.py -->

| Test | Native arm64 | Mast | | Wine with FEX | |
| --- | --: | --: | --: | --: | --: |
| Integer, dependent | 1.049 ns | 1.057 ns | 1.01× | 1.060 ns | 1.01× |
| Integer, side by side | 0.092 ns | 0.092 ns | 1.00× | 0.092 ns | 1.01× |
| FP64 | 0.312 ns | 0.312 ns | 1.00× | 0.317 ns | 1.01× |
| FP32 | 0.305 ns | 0.313 ns | 1.03× | 0.313 ns | 1.03× |
| FP32, shuffled | 0.424 ns | 0.499 ns | 1.18× | 0.527 ns | 1.24× |
| AVX2 i32x8 | 1.680 ns | 1.696 ns | 1.01× | 2.610 ns | 1.55× |
| Branches | 0.440 ns | 0.448 ns | 1.02× | 0.480 ns | 1.09× |
| Memory read | 0.210 ns | 0.218 ns | 1.04× | 0.217 ns | 1.03× |
| Memory write | 0.105 ns | 0.106 ns | 1.01× | 0.105 ns | 1.00× |
| Pointer chase | 6.199 ns | 6.410 ns | 1.03× | 6.404 ns | 1.03× |
| Call | 0.629 ns | 0.637 ns | 1.01× | 0.637 ns | 1.01× |
| Indirect call | 0.629 ns | 1.185 ns | 1.88× | 1.354 ns | 2.15× |
| Atomic, one thread | 1.290 ns | 1.289 ns | 1.00× | 1.290 ns | 1.00× |
| Atomic, contended | 22.10 ns | 21.83 ns | 0.99× | 21.81 ns | 0.99× |
| Thread-local | 0.726 ns | 0.376 ns | 0.52× | 0.435 ns | 0.60× |
| 4 threads | 0.116 ns | 0.119 ns | 1.02× | 0.123 ns | 1.06× |
| 10 threads | 0.166 ns | 0.172 ns | 1.03× | 0.182 ns | 1.09× |

</details>

- **Indirect call** swings with FEX: 1.86× to 2.63× between rounds. With Mast it was 1.87× to 1.90×.

## Opening a window

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="../assets/docs/performance-window-dark.svg">
  <img src="../assets/docs/performance-window-light.svg" width="100%" alt="Opening a window in Mast and in Wine with FEX: milliseconds until the program starts, the window is shown and the first picture is there, and the memory while idle, for eight ways to draw. The numbers are in the table below.">
</picture>

<details>
<summary>The numbers as text</summary>

Mast / Wine cold / Wine warm, and for the memory Mast / Wine.

| Path | Program starts | Window shown | First picture | Memory |
| --- | --: | --: | --: | --: |
| Plain window | 28 / 265 / 60 | 52 / 1,337 / 223 | 65 / 1,337 / 223 | 43 / 151 |
| Direct3D 9, Mullion | 43 / 280 / 90 | 72 / 1,368 / 257 | 199 / 2,152 / 1,074 | 97 / 216 |
| Direct3D 11, Mullion | 46 / 276 / 90 | 74 / 1,401 / 265 | 190 / 2,218 / 1,078 | 58 / 173 |
| Direct3D 12, Mullion | 45 / 277 / 91 | 74 / 1,373 / 262 | 195 / 2,178 / 1,067 | 66 / 183 |
| Direct3D 11, DXVK | 44 / 279 / 84 | 74 / 1,391 / 256 | 194 / 2,230 / 1,108 | 72 / 226 |
| Direct3D 12, VKD3D | 48 / 268 / 81 | 76 / 1,368 / 253 | 228 / 2,265 / 1,100 | 134 / 282 |
| Vulkan | 48 / 281 / 89 | 75 / 1,419 / 272 | 189 / 2,266 / 1,108 | 53 / 200 |
| OpenGL | 49 / 1,319 / 157 | 80 / 1,431 / 266 | 191 / 2,250 / 1,069 | 79 / 227 |

</details>

- The first picture is when the first `Present`, `SwapBuffers` or painting has returned. The programs also read their first frame back, and all were correct.

## Measure it yourself

On a quiet Mac, with nothing else running:

```sh
bash tests/speed/table.sh build/mast.framework 7            # running code, seven rounds
python3 tests/speed/window.py build/mast.framework 5        # opening a window, five launches
```

`OTHER=PATH/TO/wine` before either adds another program that runs `.exe` files as a second column.

How the numbers come about: [Speed](speed.md) and the [Full Mast Specification](specification.md#18-speed).

---

← [Speed](speed.md) · [Docs](../README.md#docs) · Next: [Full Mast Specification](specification.md) →
