// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#include "ImageCodec_bmp.hpp"

#include <bit>
#include <cmath>
#include <ios>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include "tcob/core/Color.hpp"
#include "tcob/core/Size.hpp"
#include "tcob/core/io/Stream.hpp"
#include "tcob/gfx/Image.hpp"

namespace tcob::gfx::detail {

namespace bmp {

    void bitmap_file_header::read(io::istream& reader)
    {
        Signature = reader.read<u16, std::endian::little>();
        Size      = reader.read<u32, std::endian::little>();
        reader.read<u32, std::endian::little>();
        BitsOffset = reader.read<u32, std::endian::little>();
    }

    void bitmap_info_header::read(io::istream& reader)
    {
        read40(reader);
        RedMask   = reader.read<u32, std::endian::little>();
        GreenMask = reader.read<u32, std::endian::little>();
        BlueMask  = reader.read<u32, std::endian::little>();
        AlphaMask = reader.read<u32, std::endian::little>();
        CsType    = reader.read<u32, std::endian::little>();
        for (auto& endpoint : Endpoints) { endpoint = reader.read<u32, std::endian::little>(); }
        GammaRed   = reader.read<u32, std::endian::little>();
        GammaGreen = reader.read<u32, std::endian::little>();
        GammaBlue  = reader.read<u32, std::endian::little>();
    }

    void bitmap_info_header::read40(io::istream& reader)
    {
        HeaderSize    = reader.read<u32, std::endian::little>();
        Width         = reader.read<i32, std::endian::little>();
        Height        = reader.read<i32, std::endian::little>();
        Planes        = reader.read<u16, std::endian::little>();
        BitCount      = reader.read<u16, std::endian::little>();
        Compression   = static_cast<compression>(reader.read<u32, std::endian::little>());
        SizeImage     = reader.read<u32, std::endian::little>();
        PelsPerMeterX = reader.read<i32, std::endian::little>();
        PelsPerMeterY = reader.read<i32, std::endian::little>();
        ClrUsed       = reader.read<u32, std::endian::little>();
        ClrImportant  = reader.read<u32, std::endian::little>();
    }
}

constexpr i16 SIGNATURE {0x4d42};

////////////////////////////////////////////////////////////

auto bmp_decoder::decode(io::istream& in) -> std::optional<image>
{
    auto const offset {in.tell()};

    if (auto info {decode_info(in)}) {
        in.seek(offset + _infoHeader.HeaderSize + 14, io::seek_dir::Begin);

        auto const palette {get_palette(in)};

        size_i const size {std::abs(_infoHeader.Width), std::abs(_infoHeader.Height)};
        u16 const    bitCount {_infoHeader.BitCount};

        in.seek(offset + _header.BitsOffset, io::seek_dir::Begin);

        std::vector<u8> data;
        if (_infoHeader.Compression == bmp::compression::Rgb) {
            data = get_rgb_data(in, size, bitCount, palette);
        } else if (_infoHeader.Compression == bmp::compression::Rle8) {
            return std::nullopt; // TODO
        } else if (_infoHeader.Compression == bmp::compression::Rle4) {
            return std::nullopt; // TODO
        } else if (_infoHeader.Compression == bmp::compression::Bitfields) {
            return std::nullopt; // TODO
        } else {
            return std::nullopt;
        }

        if (!data.empty()) {
            return image::Create(size, image::format::RGBA, data);
        }
    }

    return std::nullopt;
}

auto bmp_decoder::decode_info(io::istream& in) -> std::optional<image::information>
{
    _header.read(in);
    if (_header.Signature == SIGNATURE) {
        _infoHeader.read(in);
        if (_infoHeader.Width > MAX_SIZE || _infoHeader.Height > MAX_SIZE || _infoHeader.Width <= 0 || _infoHeader.Height <= 0) { return std::nullopt; };

        _info = image::information {.Size = {std::abs(_infoHeader.Width), std::abs(_infoHeader.Height)}, .Format = image::format::RGBA};
        return _info;
    }
    return std::nullopt;
}

auto bmp_decoder::get_palette(io::istream& in) const -> std::vector<color>
{
    u32 colorTableSize {0};
    if (_infoHeader.BitCount == 1) {
        colorTableSize = 2;
    } else if (_infoHeader.BitCount == 4) {
        colorTableSize = 16;
    } else if (_infoHeader.BitCount == 8) {
        colorTableSize = 256;
    }

    if (colorTableSize > 0) {
        std::vector<color> palette {};
        palette.reserve(colorTableSize);

        for (u32 i {0}; i < colorTableSize; i++) {
            u8 const b {in.read<u8>()};
            u8 const g {in.read<u8>()};
            u8 const r {in.read<u8>()};
            in.read<u8>(); // reserved
            palette.emplace_back(r, g, b, 255);
        }

        return palette;
    }

    return {};
}

static void CheckAlpha(std::vector<u8>& data)
{
    for (u32 i {3}; i < data.size(); i += 4) {
        if (data[i] != 0) { return; }
    }

    for (u32 i {3}; i < data.size(); i += 4) {
        data[i] = 255;
    }
}

auto bmp_decoder::get_rgb_data(io::istream& in, size_i size, u16 bitCount, std::span<color const> palette) const -> std::vector<u8>
{
    auto const [width, height] {size};

    // only supported formats
    if (bitCount != 4 && bitCount != 8 && bitCount != 24 && bitCount != 32) { return {}; }

    constexpr i64 MaxImageBytes {512ll * 1024ll * 1024ll};

    auto static const safeMul {[](i64 a, i64 b) -> std::optional<i64> {
        if (a != 0 && b > (std::numeric_limits<i64>::max() / a)) {
            return std::nullopt;
        }

        return a * b;
    }};

    auto const bitsPerRow {safeMul(static_cast<i64>(width), static_cast<i64>(bitCount))};
    if (!bitsPerRow) { return {}; }

    i64 const srcStride64 {(((*bitsPerRow) + 31ll) / 32ll) * 4ll};
    if (srcStride64 <= 0 || srcStride64 > std::numeric_limits<i32>::max()) { return {}; }

    i32 const srcStride {static_cast<i32>(srcStride64)};

    i64 const totalBytes64 {static_cast<i64>(width) * static_cast<i64>(height) * 4ll};
    if (totalBytes64 <= 0 || totalBytes64 > MaxImageBytes || static_cast<usize>(totalBytes64) > std::numeric_limits<usize>::max()) { return {}; }

    if (in.size_in_bytes() - in.tell() < srcStride64 * height) { return {}; }

    std::vector<u8> retValue(static_cast<usize>(totalBytes64));

    i32 const dstStride {_info.stride()};

    auto const writePixel {[&](i32& index, color const& c) {
        if ((index + 3) >= static_cast<i32>(retValue.size())) {
            return false;
        }

        retValue[index++] = c.R;
        retValue[index++] = c.G;
        retValue[index++] = c.B;
        retValue[index++] = c.A == 0 ? 255 : c.A;

        return true;
    }};

    if (bitCount == 4) {
        i32 const pad {srcStride - ((width + 1) / 2)};
        i32       index {dstStride * (height - 1)};

        for (i32 y {0}; y < height; y++) {
            for (i32 x {0}; x < width;) {
                u8 const idx {in.read<u8>()};
                u8 const idx1 {static_cast<u8>(idx >> 4)};
                if (idx1 >= palette.size()) { return {}; }
                if (!writePixel(index, palette[idx1])) { return {}; }

                x++;

                if (x < width) {
                    u8 const idx2 {static_cast<u8>(idx & 0x0F)};
                    if (idx2 >= palette.size()) { return {}; }
                    if (!writePixel(index, palette[idx2])) { return {}; }

                    x++;
                }
            }

            index -= dstStride * 2;
            in.read_n<u8>(pad);
        }
    } else if (bitCount == 8) {
        i32 const pad {srcStride - width};
        if (pad < 0 || pad > 3) { return {}; }
        i32 index {dstStride * (height - 1)};

        for (i32 y {0}; y < height; y++) {
            for (i32 x {0}; x < width; x++) {
                u8 const idx {in.read<u8>()};
                if (idx >= palette.size()) { return {}; }
                if (!writePixel(index, palette[idx])) { return {}; }
            }

            index -= dstStride * 2;
            in.read_n<u8>(pad);
        }
    } else if (bitCount == 24) {
        auto const rowBytes64 {safeMul(static_cast<i64>(width), 3ll)};

        if (!rowBytes64 || *rowBytes64 > std::numeric_limits<i32>::max()) { return {}; }

        i32 const rowBytes {static_cast<i32>(*rowBytes64)};
        if (rowBytes > srcStride) { return {}; }

        i32 const pad {srcStride - rowBytes};
        if (pad < 0 || pad > 3) { return {}; }

        i32 index {dstStride * (height - 1)};
        for (i32 y {0}; y < height; y++) {
            for (i32 x {0}; x < width; x++) {
                u8 const b {in.read<u8>()};
                u8 const g {in.read<u8>()};
                u8 const r {in.read<u8>()};
                if ((index + 3) >= static_cast<i32>(retValue.size())) { return {}; }

                retValue[index++] = r;
                retValue[index++] = g;
                retValue[index++] = b;
                retValue[index++] = 255;
            }

            index -= dstStride * 2;
            in.read_n<u8>(pad);
        }
    } else if (bitCount == 32) {
        i32 index {dstStride * (height - 1)};
        for (i32 y {0}; y < height; y++) {
            for (i32 x {0}; x < width; x++) {
                u8 const b {in.read<u8>()};
                u8 const g {in.read<u8>()};
                u8 const r {in.read<u8>()};
                u8 const a {in.read<u8>()};

                if ((index + 3) >= static_cast<i32>(retValue.size())) { return {}; }

                retValue[index++] = r;
                retValue[index++] = g;
                retValue[index++] = b;
                retValue[index++] = a;
            }

            index -= dstStride * 2;
        }

        CheckAlpha(retValue);
    }

    return retValue;
}

////////////////////////////////////////////////////////////

static void WriteFileHeader(std::streamoff imageOffset, std::streamoff fileSize, io::ostream& writer)
{
    writer.write<i16, std::endian::little>(SIGNATURE);
    writer.write<u32, std::endian::little>(static_cast<u32>(fileSize));
    writer.write<u32, std::endian::little>(0);
    writer.write<u32, std::endian::little>(static_cast<u32>(imageOffset));
}

static void WriteImageData(image const& img, io::ostream& writer)
{
    auto const& info {img.info()};
    auto const  data {img.data()};
    i32 const   stride {info.stride()};
    i32 const   bpp {info.bytes_per_pixel()};

    std::vector<u8> buffer(info.Size.Height * info.Size.Width * bmp::BPP);

    usize dstIndex {0};
    for (i32 y {info.Size.Height - 1}; y >= 0; y--) {
        i32 srcIndex {stride * y};
        for (i32 x {0}; x < info.Size.Width; x++) {
            buffer[dstIndex++] = data[srcIndex + 2];
            buffer[dstIndex++] = data[srcIndex + 1];
            buffer[dstIndex++] = data[srcIndex + 0];
            buffer[dstIndex++] = info.Format == image::format::RGBA ? data[srcIndex + 3] : 255;
            srcIndex += bpp;
        }
    }

    writer.write<u8>(buffer);
}

static void WriteInfoHeader(image::information const& info, io::ostream& writer)
{
    writer.write<u32, std::endian::little>(40);
    writer.write<i32, std::endian::little>(info.Size.Width);
    writer.write<i32, std::endian::little>(info.Size.Height);
    writer.write<i16, std::endian::little>(1);
    writer.write<i16, std::endian::little>(32);
    writer.write<i32, std::endian::little>(static_cast<i32>(bmp::compression::Rgb));
    writer.write<u32, std::endian::little>(static_cast<u32>(info.Size.Width * info.Size.Height * bmp::BPP));
    writer.write<u32, std::endian::little>(0);
    writer.write<u32, std::endian::little>(0);
    writer.write<u32, std::endian::little>(0);
    writer.write<u32, std::endian::little>(0);
}

auto bmp_encoder::encode(image const& img, io::ostream& out) -> bool
{
    auto const& info {img.info()};

    auto startPos {out.tell()};
    out.seek(14, io::seek_dir::Current);

    WriteInfoHeader(info, out);

    auto const imageOffset {out.tell()};
    WriteImageData(img, out);

    auto endPos {out.tell()};
    out.seek(startPos, io::seek_dir::Begin);
    WriteFileHeader(imageOffset - startPos, endPos - startPos, out);
    out.seek(endPos, io::seek_dir::Begin);

    return true;
}
}
