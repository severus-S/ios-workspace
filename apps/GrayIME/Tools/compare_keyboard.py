"""Create an iPhone keyboard comparison from two original PNG captures."""
import argparse
import json
from pathlib import Path

from PIL import Image, ImageChops


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("system_png", type=Path)
    parser.add_argument("gray_png", type=Path)
    parser.add_argument("output_dir", type=Path)
    parser.add_argument("--system-top", type=int, required=True, help="First row of the native candidate bar in source pixels")
    parser.add_argument("--gray-top", type=int, required=True, help="First row of the Gray-IME candidate bar in source pixels")
    args = parser.parse_args()
    with Image.open(args.system_png) as image:
        system = image.convert("RGB")
    with Image.open(args.gray_png) as image:
        gray = image.convert("RGB")
    if system.size != gray.size:
        parser.error("Use original screenshots from the same device and orientation.")
    width, height = gray.size
    if any(not 0 <= top < height for top in (args.system_top, args.gray_top)):
        parser.error("Each candidate bar position must be within the image.")

    tallest = min(args.system_top, args.gray_top)
    system_crop = system.crop((0, args.system_top, width, height))
    gray_crop = gray.crop((0, args.gray_top, width, height))
    aligned_system = Image.new("RGB", (width, height - tallest), "#808080")
    aligned_gray = aligned_system.copy()
    aligned_system.paste(system_crop, (0, args.system_top - tallest))
    aligned_gray.paste(gray_crop, (0, args.gray_top - tallest))

    args.output_dir.mkdir(parents=True, exist_ok=True)
    system_crop.save(args.output_dir / "system.png")
    gray_crop.save(args.output_dir / "gray-ime.png")
    Image.blend(aligned_system, aligned_gray, 0.5).save(args.output_dir / "overlay-50.png")
    ImageChops.difference(aligned_system, aligned_gray).save(args.output_dir / "difference.png")
    metrics = {
        "width_px": width,
        "native_height_px": system_crop.height,
        "gray_ime_height_px": gray_crop.height,
        "height_difference_px": gray_crop.height - system_crop.height,
    }
    (args.output_dir / "dimensions.json").write_text(json.dumps(metrics, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
