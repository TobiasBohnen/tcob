// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#include "ImageCodec_pcx.hpp"

#include <bit>
#include <optional>
#include <span>
#include <vector>

#include "tcob/core/Color.hpp"
#include "tcob/core/Common.hpp"
#include "tcob/core/io/Stream.hpp"
#include "tcob/gfx/Image.hpp"

/*
supported formats:
 Bit Depth    Planes    Number of Colors
 8            1         indexed 8-bit
 8            3         RGB
 1            1         monochrome
 1            4         indexed 4-bit
*/

namespace tcob::gfx::detail {

constexpr i32 HeaderPaletteLength {48};
constexpr i32 HeaderPaletteOffset {16};
constexpr u8  ManufacturerMagicNumber {0x0a};
constexpr u8  PaletteMagicNumber {12};
constexpr i32 PaletteOffset {769};
constexpr i32 HeaderLength {128};
constexpr i32 Palette256Colors {256};
constexpr i64 MAX_PCX_SIZE {image_decoder::MAX_SIZE * image_decoder::MAX_SIZE};

////////////////////////////////////////////////////////////

auto pcx::read_image_data(io::istream& reader, header const& h) -> std::vector<u8>
{
    i64 const lineSize {static_cast<i64>(h.BytesPerLine) * h.ColorPlanesCount};
    i64 const allocSize {lineSize * h.Height()};

    if (lineSize <= 0 || allocSize <= 0 || allocSize > MAX_PCX_SIZE * 4) {
        return {};
    }

    reader.seek(HeaderLength, io::seek_dir::Begin);

    std::vector<u8> retValue(static_cast<usize>(allocSize));

    for (i32 y {0}; y < h.Height(); ++y) {
        i64 index {0};

        while (index < lineSize) {
            if (reader.tell() >= reader.size_in_bytes()) {
                return {};
            }

            u8 const b {reader.read<u8>()};

            i32 count {1};
            u8  value {b};

            if (h.Encoding == encoding::Rle && (b & 0xc0) == 0xc0) {
                count = b & 0x3f;

                if (count == 0 || reader.tell() >= reader.size_in_bytes()) {
                    return {};
                }

                value = reader.read<u8>();
            }

            // A run must never cross a scanline boundary.
            if (count > lineSize - index) {
                return {};
            }

            for (i32 i {0}; i < count; ++i) {
                retValue[static_cast<usize>((y * lineSize) + index++)] = value;
            }
        }
    }

    return retValue;
}

auto pcx::read_color_palette(io::istream& reader, i32 size) -> std::vector<color>
{
    std::vector<color> retValue;
    retValue.reserve(size);

    for (i32 i {0}; i < size; ++i) {
        u8 const r {reader.read<u8>()};
        u8 const g {reader.read<u8>()};
        u8 const b {reader.read<u8>()};

        retValue.emplace_back(r, g, b, 255);
    }

    return retValue;
}

////////////////////////////////////////////////////////////

void pcx::header::read(io::istream& reader)
{
    Manufacturer = reader.read<u8>();
    Version      = static_cast<version>(reader.read<u8>());
    Encoding     = static_cast<encoding>(reader.read<u8>());
    BitsPerPixel = reader.read<u8>();

    XMin    = reader.read<u16, std::endian::little>();
    YMin    = reader.read<u16, std::endian::little>();
    XMax    = reader.read<u16, std::endian::little>();
    YMax    = reader.read<u16, std::endian::little>();
    HortDPI = reader.read<u16, std::endian::little>();
    VertDPI = reader.read<u16, std::endian::little>();

    reader.seek(HeaderPaletteLength, io::seek_dir::Current);

    Reserved         = reader.read<u8>();
    ColorPlanesCount = reader.read<u8>();
    BytesPerLine     = reader.read<u16, std::endian::little>();
    PaletteType      = static_cast<palette_type>(reader.read<u16, std::endian::little>());

    HScrSize = reader.read<u16, std::endian::little>();
    VScrSize = reader.read<u16, std::endian::little>();

    reader.seek(54, io::seek_dir::Current);
}

void pcx::header::Write(image::information const& info, io::ostream& writer)
{
    i32 const bytesPerLine {(info.Size.Width + 1) & ~1};

    writer.write<u8>(ManufacturerMagicNumber);
    writer.write<u8>(5); // Version 3.0
    writer.write<u8>(1); // RLE encoding
    writer.write<u8>(8); // Bits per pixel

    writer.write<u16, std::endian::little>(0);
    writer.write<u16, std::endian::little>(0);
    writer.write<u16, std::endian::little>(static_cast<u16>(info.Size.Width - 1));
    writer.write<u16, std::endian::little>(static_cast<u16>(info.Size.Height - 1));
    writer.write<u16, std::endian::little>(72);
    writer.write<u16, std::endian::little>(72);

    // Header palette (48 bytes).
    for (i32 i {0}; i < HeaderPaletteLength; ++i) { writer.write<u8>(0); }

    writer.write<u8>(0);                       // Reserved
    writer.write<u8>(3);                       // Color planes

    writer.write<u16, std::endian::little>(static_cast<u16>(bytesPerLine));
    writer.write<u16, std::endian::little>(1); // Color palette
    writer.write<u16, std::endian::little>(0);
    writer.write<u16, std::endian::little>(0);

    // Remaining header filler.
    for (i32 i {0}; i < 54; ++i) { writer.write<u8>(0); }
}

////////////////////////////////////////////////////////////

auto pcx_decoder::decode_info(io::istream& in) -> std::optional<image::information>
{
    if (in.size_in_bytes() < HeaderLength) { return std::nullopt; }

    in.seek(0, io::seek_dir::Begin);
    _header.read(in);

    i32 const width {_header.Width()};
    i32 const height {_header.Height()};

    if (_header.Manufacturer != ManufacturerMagicNumber || width <= 0 || height <= 0 || width > MAX_SIZE || height > MAX_SIZE || _header.BytesPerLine <= 0 || (_header.BytesPerLine & 1) != 0) {
        return std::nullopt;
    }

    if (_header.Encoding != pcx::encoding::Rle && static_cast<u8>(_header.Encoding) != 0) {
        return std::nullopt;
    }

    bool const validFormat {(_header.BitsPerPixel == 8 && (_header.ColorPlanesCount == 1 || _header.ColorPlanesCount == 3) && _header.BytesPerLine >= width)
                            || (_header.BitsPerPixel == 1 && (_header.ColorPlanesCount == 1 || _header.ColorPlanesCount == 4) && _header.BytesPerLine >= (width + 7) / 8)};

    if (!validFormat) { return std::nullopt; }

    return image::information {.Size   = {width, height},
                               .Format = image::format::RGB};
}

auto pcx_decoder::read_palette(io::istream& in) const -> std::vector<color>
{
    if (_header.BitsPerPixel == 1 && _header.ColorPlanesCount == 4) {
        in.seek(HeaderPaletteOffset, io::seek_dir::Begin);

        return pcx::read_color_palette(in, HeaderPaletteLength / 3);
    }

    if (_header.BitsPerPixel == 8 && _header.ColorPlanesCount == 1) {

        if (in.size_in_bytes() < PaletteOffset) { return {}; }

        in.seek(in.size_in_bytes() - PaletteOffset, io::seek_dir::Begin);

        if (in.read<u8>() == PaletteMagicNumber) {
            return pcx::read_color_palette(in, Palette256Colors);
        }
    }

    return {};
}

////////////////////////////////////////////////////////////

auto pcx_decoder::decode(io::istream& in) -> std::optional<image>
{
    if (!decode_info(in)) { return std::nullopt; }

    auto const palette {read_palette(in)};

    if (_header.BitsPerPixel == 8 && _header.ColorPlanesCount == 1 && palette.size() != Palette256Colors) {
        return std::nullopt;
    }

    if (_header.BitsPerPixel == 1 && _header.ColorPlanesCount == 4 && palette.size() != 16) {
        return std::nullopt;
    }

    auto const data {pcx::read_image_data(in, _header)};

    if (data.empty()) { return std::nullopt; }

    i32 const width {_header.Width()};
    i32 const height {_header.Height()};
    i32 const bpl {_header.BytesPerLine};

    image retValue {image::CreateEmpty({width, height}, image::format::RGB)};

    auto* imgData {retValue.ptr()};

    i32 index {0};

    ////////////////////////////////////////////////////////////
    // 8-bit indexed

    if (_header.BitsPerPixel == 8 && _header.ColorPlanesCount == 1) {

        for (i32 y {0}; y < height; ++y) {
            for (i32 x {0}; x < width; ++x) {
                usize const srcIndex {(static_cast<usize>(y) * bpl) + x};
                usize const paletteIndex {data[srcIndex]};
                if (paletteIndex >= palette.size()) { return std::nullopt; }
                color const c {palette[paletteIndex]};

                imgData[index++] = c.R;
                imgData[index++] = c.G;
                imgData[index++] = c.B;
            }
        }
    }

    ////////////////////////////////////////////////////////////
    // 8-bit RGB

    else if (_header.BitsPerPixel == 8 && _header.ColorPlanesCount == 3) {

        for (i32 y {0}; y < height; ++y) {
            usize const rowOffset {static_cast<usize>(y) * bpl * 3};

            for (i32 x {0}; x < width; ++x) {
                usize const offset {rowOffset + x};

                imgData[index++] = data[offset];
                imgData[index++] = data[offset + bpl];
                imgData[index++] = data[offset + (bpl * 2)];
            }
        }
    }

    ////////////////////////////////////////////////////////////
    // 4-bit indexed (four 1-bit planes)

    else if (_header.BitsPerPixel == 1 && _header.ColorPlanesCount == 4) {

        for (i32 y {0}; y < height; ++y) {
            usize const rowOffset {static_cast<usize>(y) * bpl * 4};

            for (i32 x {0}; x < width; ++x) {
                u32 paletteIndex {0};

                for (i32 plane {0}; plane < 4; ++plane) {
                    usize const offset {rowOffset + (static_cast<usize>(plane) * bpl) + (x / 8)};
                    u32 const   bit {helper::extract_bits(data[offset], 7 - (x % 8), 1)};

                    paletteIndex |= bit << plane;
                }

                if (paletteIndex >= palette.size()) { return std::nullopt; }

                color const c {palette[paletteIndex]};

                imgData[index++] = c.R;
                imgData[index++] = c.G;
                imgData[index++] = c.B;
            }
        }
    }

    ////////////////////////////////////////////////////////////
    // Monochrome

    else if (_header.BitsPerPixel == 1 && _header.ColorPlanesCount == 1) {

        for (i32 y {0}; y < height; ++y) {
            usize const rowOffset {static_cast<usize>(y) * bpl};

            for (i32 x {0}; x < width; ++x) {
                usize const offset {rowOffset + (x / 8)};
                u32 const   bit {helper::extract_bits(data[offset], 7 - (x % 8), 1)};
                u8 const    col {bit ? u8 {255} : u8 {0}};

                imgData[index++] = col;
                imgData[index++] = col;
                imgData[index++] = col;
            }
        }
    }

    else {
        return std::nullopt;
    }

    return retValue;
}

////////////////////////////////////////////////////////////

static auto Compress(std::span<u8 const> buf, i32 lineWidth) -> std::vector<u8>
{
    std::vector<u8> retValue {};

    if (lineWidth <= 0 || buf.empty() || buf.size() % lineWidth != 0) {
        return retValue;
    }

    retValue.reserve(buf.size());

    for (usize y {0}; y < buf.size() / lineWidth; ++y) {
        auto const line {buf.subspan(y * lineWidth, lineWidth)};

        usize x {0};

        while (x < line.size()) {
            u8 const value {line[x]};

            usize count {1};

            while (x + count < line.size() && line[x + count] == value && count < 63) {
                ++count;
            }

            if (count > 1 || value >= 0xc0) {
                retValue.push_back(static_cast<u8>(0xc0 | count));
                retValue.push_back(value);
            } else {
                retValue.push_back(value);
            }

            x += count;
        }
    }

    return retValue;
}

////////////////////////////////////////////////////////////

auto pcx_encoder::encode(image const& img, io::ostream& out) -> bool
{
    auto const& info {img.info()};

    i32 const width {info.Size.Width};
    i32 const height {info.Size.Height};

    if (width <= 0 || height <= 0 || width > image_decoder::MAX_SIZE || height > image_decoder::MAX_SIZE) {
        return false;
    }

    i32 const bytesPerLine {(width + 1) & ~1};
    i32 const lineSize {bytesPerLine * 3};

    // PCX uses unsigned 16-bit fields for coordinates and BytesPerLine.
    if (bytesPerLine > 0xffff) { return false; }

    pcx::header::Write(info, out);

    std::vector<u8> buffer(static_cast<usize>(height) * lineSize, 0);

    for (i32 y {0}; y < height; ++y) {
        usize const rowOffset {static_cast<usize>(y) * lineSize};

        for (i32 x {0}; x < width; ++x) {
            color pix {img.get_pixel({x, y})};

            if (pix == colors::Transparent) {
                pix = colors::White;
            }

            usize const offset {rowOffset + x};
            buffer[offset]                      = pix.R;
            buffer[offset + bytesPerLine]       = pix.G;
            buffer[offset + (bytesPerLine * 2)] = pix.B;
        }
    }

    auto const compressed {Compress(buffer, lineSize)};
    out.write<u8>(compressed);
    return true;
}

}
