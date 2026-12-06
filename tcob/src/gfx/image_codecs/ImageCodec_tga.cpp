// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#include "ImageCodec_tga.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <ios>
#include <iterator>
#include <optional>
#include <vector>

#include "tcob/core/Color.hpp"
#include "tcob/core/Common.hpp"
#include "tcob/core/Size.hpp"
#include "tcob/core/io/Stream.hpp"
#include "tcob/gfx/Image.hpp"

namespace tcob::gfx::detail {

constexpr std::array<u8, 18> SIGNATURE {'T', 'R', 'U', 'E', 'V', 'I', 'S', 'I', 'O', 'N', '-', 'X', 'F', 'I', 'L', 'E', '.', '\0'};

static auto IsRle(tga::header const& h) -> bool
{
    return h.ImageType == tga::image_type::RLEBlackAndWhiteImage
        || h.ImageType == tga::image_type::RLEColorMappedImage
        || h.ImageType == tga::image_type::RLETrueColorImage;
}

static auto IsTruecolor(tga::header const& h) -> bool
{
    return h.ImageType == tga::image_type::RLETrueColorImage || h.ImageType == tga::image_type::UncompressedTrueColorImage;
}

static auto IsColormapped(tga::header const& h) -> bool
{
    return h.ColorMapIncluded && (h.ImageType == tga::image_type::RLEColorMappedImage || h.ImageType == tga::image_type::UncompressedColorMappedImage);
}

static auto IsBlackandwhite(tga::header const& h) -> bool
{
    return h.ImageType == tga::image_type::RLEBlackAndWhiteImage || h.ImageType == tga::image_type::UncompressedBlackAndWhiteImage;
}

static auto CheckSupported(tga::header const& h) -> bool
{
    if (IsTruecolor(h)) {
        return !h.ColorMapIncluded && (h.ImageSpecs.PixelDepth == 24 || h.ImageSpecs.PixelDepth == 32);
    }
    if (IsBlackandwhite(h)) {
        return !h.ColorMapIncluded && h.ImageSpecs.PixelDepth == 8;
    }
    if (IsColormapped(h)) {
        auto const& specs {h.ColorMapSpecs};
        return h.ImageSpecs.PixelDepth == 8
            && specs.ColorMapLength > 0
            && specs.FirstEntryIndex <= 255
            && specs.FirstEntryIndex + specs.ColorMapLength <= 256
            && (specs.ColorMapEntrySize == 15 || specs.ColorMapEntrySize == 16
                || specs.ColorMapEntrySize == 24 || specs.ColorMapEntrySize == 32);
    }

    return false;
}

static auto GetPaddingBytes(i32 bitsPerPixel, i32 stride, i32 width) -> i32
{
    if (bitsPerPixel < 8) {
        return stride - static_cast<i32>(std::ceil(static_cast<f32>(width) * (static_cast<f32>(bitsPerPixel) / 8.0f)));
    }

    return stride - (width * (bitsPerPixel / 8));
}

static auto HasBytes(io::istream& reader, i64 count) -> bool
{
    return reader.size_in_bytes() - reader.tell() >= count;
}

static auto GetColor(u8 one, u8 two, bool hasAlpha) -> color
{
    u32 const r1 {helper::extract_bits(one, 2, 5)};
    u8 const  r {static_cast<u8>(r1 << 3)};

    u32       bit {helper::extract_bits(one, 0, 2)};
    u32 const g1 {bit << 6};

    bit = helper::extract_bits(two, 5, 3);
    u32 const g2 {bit << 3};
    u8 const  g {static_cast<u8>(g1 + g2)};

    u32 const b1 {helper::extract_bits(two, 0, 5)};
    u8 const  b {static_cast<u8>(b1 << 3)};

    u32 const a1 {helper::extract_bits(one, 7, 1)};
    u8 const  a {hasAlpha ? static_cast<u8>(a1 * 255) : u8 {255}};

    return {r, g, b, a};
}

auto tga::read_color_map(io::istream& reader, i32 colorMapLength, i32 colorMapEntrySize) -> std::vector<color>
{
    std::vector<color> retValue;
    retValue.reserve(colorMapLength);

    for (i32 i {0}; i < colorMapLength; ++i) {
        switch (colorMapEntrySize) {
        case 15:
        case 16: {
            std::array<u8, 2> color16 {};
            reader.read_to<u8>(color16);
            retValue.push_back(GetColor(color16[1], color16[0], colorMapEntrySize == 16));
        } break;
        case 24: {
            u8 const b {reader.read<u8>()};
            u8 const g {reader.read<u8>()};
            u8 const r {reader.read<u8>()};
            retValue.emplace_back(r, g, b, 255);
        } break;
        case 32: {
            u8 const b {reader.read<u8>()};
            u8 const g {reader.read<u8>()};
            u8 const r {reader.read<u8>()};
            u8 const a {reader.read<u8>()};
            retValue.emplace_back(r, g, b, a);
        } break;
        }
    }

    return retValue;
}

auto tga::read_data(io::istream& reader, header const& h) -> std::vector<u8>
{
    i32 const imgRowSize {h.ImageSpecs.Width * h.ImageSpecs.BytesPerPixel};
    i32 const imgSize {imgRowSize * h.ImageSpecs.Height};

    std::vector<std::vector<u8>> rows;
    std::vector<u8>              row;

    if (IsRle(h)) {
        u8              rlePacket {};
        std::vector<u8> rlePixel;

        i64 bytesRead {0};
        i64 rowBytesRead {0};

        while (bytesRead < imgSize) {
            if (!HasBytes(reader, 1)) { return {}; }
            rlePacket = reader.read<u8>();
            auto const rlePacketType {static_cast<rle_packet_type>(rlePacket >> 7)};

            switch (rlePacketType) {
            case rle_packet_type::Compressed: {
                i32       rlePixelCount {rlePacket - 127};
                i32 const remainingPixels {(imgSize - static_cast<i32>(bytesRead)) / h.ImageSpecs.BytesPerPixel};
                rlePixelCount = std::min(rlePixelCount, remainingPixels);
                rlePixel.resize(h.ImageSpecs.BytesPerPixel);
                if (!HasBytes(reader, h.ImageSpecs.BytesPerPixel)) { return {}; }
                reader.read_to<u8>(rlePixel);
                for (i32 i {0}; i < rlePixelCount; ++i) {
                    row.insert(row.end(), rlePixel.begin(), rlePixel.end());

                    rowBytesRead += rlePixel.size();
                    bytesRead += rlePixel.size();

                    if (rowBytesRead == imgRowSize) {
                        rows.push_back(row);
                        row.clear();
                        rowBytesRead = 0;
                    }
                }
            } break;

            case rle_packet_type::Raw: {
                i32 const remainingPixels {(imgSize - static_cast<i32>(bytesRead)) / h.ImageSpecs.BytesPerPixel};
                i32 const pixelCount {std::min(static_cast<i32>(rlePacket + 1), remainingPixels)};
                if (!HasBytes(reader, pixelCount * h.ImageSpecs.BytesPerPixel)) { return {}; }

                for (i32 i {0}; i < pixelCount; ++i) {
                    for (i32 j {0}; j < h.ImageSpecs.BytesPerPixel; ++j) {
                        row.push_back(reader.read<u8>());

                        bytesRead++;
                        rowBytesRead++;
                    }

                    if (rowBytesRead == imgRowSize) {
                        rows.push_back(row);
                        row.clear();
                        rowBytesRead = 0;
                    }
                }
            } break;
            }
        }

    } else {
        if (!HasBytes(reader, imgSize)) { return {}; }

        for (i32 i {0}; i < h.ImageSpecs.Height; ++i) {
            for (i32 j {0}; j < imgRowSize; ++j) {
                row.push_back(reader.read<u8>());
            }

            rows.push_back(row);
            row.clear();
        }
    }

    bool flipV {false}, flipH {false};

    switch (h.ImageSpecs.ImageDescriptor.FirstPixelDestination) {
    case first_pixel_destination::TopLeft:
        flipV = flipH = false;
        break;

    case first_pixel_destination::TopRight:
        flipV = false;
        flipH = true;
        break;

    case first_pixel_destination::BottomLeft:
        flipV = true;
        flipH = false;
        break;

    case first_pixel_destination::BottomRight:
        flipV = flipH = true;
        break;
    }

    if (flipV) {
        std::ranges::reverse(rows);
    }

    std::vector<u8> retValue;
    for (auto& r : rows) {
        if (flipH) {
            for (i32 x {0}; x < h.ImageSpecs.Width / 2; ++x) {
                i32 const left {x * h.ImageSpecs.BytesPerPixel};
                i32 const right {(h.ImageSpecs.Width - x - 1) * h.ImageSpecs.BytesPerPixel};
                for (i32 i {0}; i < h.ImageSpecs.BytesPerPixel; ++i) {
                    std::swap(r[left + i], r[right + i]);
                }
            }
        }

        retValue.insert(retValue.end(), r.begin(), r.end());
    }

    if (IsTruecolor(h)) {
        // BGRA -> RGBA
        for (i32 i {0}; i < std::ssize(retValue); i += h.ImageSpecs.BytesPerPixel) {
            std::swap(retValue[i], retValue[i + 2]);
        }
    } else if (IsColormapped(h)) {
        u16 const firstIndex {h.ColorMapSpecs.FirstEntryIndex};
        u32 const lastIndex {static_cast<u32>(firstIndex + h.ColorMapSpecs.ColorMapLength)};
        for (i32 i {0}; i < std::ssize(retValue); ++i) {
            if (retValue[i] < firstIndex || retValue[i] >= lastIndex) {
                retValue[i] = static_cast<u8>(firstIndex);
            }
        }
    }

    return retValue;
}

void tga::footer::read(io::istream& reader)
{
    reader.seek(-Offset + SignatureOffset, io::seek_dir::End);

    // try reading the signature
    std::array<u8, SIGNATURE.size()> sig {};
    reader.read_to<u8>(sig);

    if (sig == SIGNATURE) {
        Format = format::New;

        reader.seek(-(SignatureOffset + static_cast<i32>(SIGNATURE.size())), io::seek_dir::Current);
        ExtensionAreaOffset      = reader.read<u32, std::endian::little>();
        DeveloperDirectoryOffset = reader.read<u32, std::endian::little>();
    } else {
        Format = format::Original;
    }

    reader.seek(0, io::seek_dir::Begin); // FIXME: store position
}

void tga::image_descriptor::read(io::istream& reader)
{
    u8 imgDesc            = reader.read<u8>();
    AttributeBits         = helper::extract_bits(imgDesc, 0, 4);
    FirstPixelDestination = static_cast<first_pixel_destination>(helper::extract_bits(imgDesc, 4, 2));
}

void tga::image_specifications::read(io::istream& reader)
{
    XOrigin       = reader.read<u16, std::endian::little>();
    YOrigin       = reader.read<u16, std::endian::little>();
    Width         = reader.read<u16, std::endian::little>();
    Height        = reader.read<u16, std::endian::little>();
    PixelDepth    = reader.read<u8>();
    BytesPerPixel = PixelDepth / 8;

    ImageDescriptor.read(reader);
}

void tga::color_map_specifications::read(io::istream& reader)
{
    FirstEntryIndex   = reader.read<u16, std::endian::little>();
    ColorMapLength    = reader.read<u16, std::endian::little>();
    ColorMapEntrySize = reader.read<u8>();

    i32 bytes {0};
    switch (ColorMapEntrySize) {
    case 15:
    case 16:
        bytes = 2;
        break;
    case 24:
        bytes = 3;
        break;
    case 32:
        bytes = 4;
        break;
    }
    ColorMapTotalSize = ColorMapLength * bytes;
}

void tga::header::read(io::istream& reader)
{
    IDLength         = reader.read<u8>();
    ColorMapIncluded = reader.read<color_map_type>() == tga::color_map_type::ColorMapIncluded;
    ImageType        = reader.read<image_type>();

    // Color Map Specs
    ColorMapSpecs.read(reader);

    // Image Specs
    ImageSpecs.read(reader);
}

////////////////////////////////////////////////////////////

auto tga_decoder::decode(io::istream& in) -> std::optional<image>
{
    if (decode_info(in)) {
        in.seek(18 + _header.IDLength, io::seek_dir::Begin); // skip ID
        auto const colorMap {_header.ColorMapIncluded
                                 ? tga::read_color_map(in, _header.ColorMapSpecs.ColorMapLength, _header.ColorMapSpecs.ColorMapEntrySize)
                                 : std::vector<color> {}};

        auto const   imgData {tga::read_data(in, _header)};
        size_i const imgSize {_header.ImageSpecs.Width, _header.ImageSpecs.Height};
        if (std::ssize(imgData) != imgSize.Width * imgSize.Height * _header.ImageSpecs.BytesPerPixel) {
            return {};              // invalid image data
        }

        if (IsTruecolor(_header)) { // RGBA
            if (_header.ImageSpecs.BytesPerPixel == 4) {
                return image::Create(imgSize, image::format::RGBA, imgData);
            }
            if (_header.ImageSpecs.BytesPerPixel == 3) {
                return image::Create(imgSize, image::format::RGB, imgData);
            }
            return std::nullopt;
        }

        std::vector<u8> pixels(imgSize.Width * imgSize.Height * 4);
        u8*             pixPtr {pixels.data()};

        if (IsColormapped(_header) && !colorMap.empty()) {
            // indexed
            for (u8 ind : imgData) {
                usize const paletteIndex {static_cast<usize>(ind - _header.ColorMapSpecs.FirstEntryIndex)};
                auto [r, g, b, a] {colorMap[paletteIndex]};
                *pixPtr++ = r;
                *pixPtr++ = g;
                *pixPtr++ = b;
                *pixPtr++ = a;
            }
        } else if (IsBlackandwhite(_header)) {
            // grayscale
            for (u8 ind : imgData) {
                *pixPtr++ = ind;
                *pixPtr++ = ind;
                *pixPtr++ = ind;
                *pixPtr++ = 255;
            }
        }

        return image::Create(imgSize, image::format::RGBA, pixels);
    }

    return std::nullopt;
}

auto tga_decoder::decode_info(io::istream& in) -> std::optional<image::information>
{
    _footer.read(in);
    _header.read(in);

    if (_header.ImageSpecs.Width > MAX_SIZE || _header.ImageSpecs.Height > MAX_SIZE
        || _header.ImageSpecs.Width <= 0 || _header.ImageSpecs.Height <= 0) { return std::nullopt; };

    i32 bpp {_header.ImageSpecs.BytesPerPixel};
    if (!IsTruecolor(_header)) {
        bpp = 4;
    }

    return (_footer.Format == tga::format::New || _footer.Format == tga::format::Original) && CheckSupported(_header)
        ? std::optional {image::information {
              .Size   = {_header.ImageSpecs.Width, _header.ImageSpecs.Height},
              .Format = bpp == 4 ? image::format::RGBA : image::format::RGB}}
        : std::nullopt;
}

////////////////////////////////////////////////////////////

auto tga_encoder::encode(image const& img, io::ostream& out) -> bool
{
    auto const& info {img.info()};
    if (info.Size.Width <= 0 || info.Size.Height <= 0 || info.Size.Width > image_decoder::MAX_SIZE || info.Size.Height > image_decoder::MAX_SIZE
        || (info.Format != image::format::RGB && info.Format != image::format::RGBA)) {
        return false;
    }

    write_header(info, out);
    write_image_data(img, out);

    auto const extOffset {out.tell()};
    write_extension_area(out);

    write_footer(out, extOffset);

    return true;
}

void tga_encoder::write_header(image::information const& image, io::ostream& out) const
{
    out.write<u8>(0);
    out.write<u8>(static_cast<u8>(tga::color_map_type::NoColorMapIncluded));
    out.write<u8>(static_cast<u8>(tga::image_type::RLETrueColorImage));
    std::array<u8, 5> colorMapSpec {};
    colorMapSpec.fill(0);
    out.write(colorMapSpec);

    out.write<u16, std::endian::little>(0);
    out.write<u16, std::endian::little>(0);
    out.write<u16, std::endian::little>(static_cast<u16>(image.Size.Width));
    out.write<u16, std::endian::little>(static_cast<u16>(image.Size.Height));
    out.write<u8>(static_cast<u8>(image.bytes_per_pixel() * 8));
    out.write<u8>(static_cast<u8>(image.bytes_per_pixel() == 4 ? 40 : 32));
}

void tga_encoder::write_image_data(image const& img, io::ostream& out) const
{
    std::vector<u8> rle;
    std::vector<u8> rawPackage;
    std::vector<u8> rlePackage;

    auto const& imgInfo {img.info()};
    i32 const   bytesPerPixel {imgInfo.bytes_per_pixel()};
    i32 const   paddingByteCount {GetPaddingBytes(bytesPerPixel * 8, imgInfo.stride(), imgInfo.Size.Width)};

    // RGBA -> BGRA
    image      imgCopy {img};
    auto const data {imgCopy.data()};
    i32        index {0};
    for (i32 y {0}; y < imgInfo.Size.Height; ++y) {
        for (i32 x {0}; x < imgInfo.Size.Width; ++x) {
            u8 buf {data[index]};
            data[index]     = data[index + 2];
            data[index + 2] = buf;
            index += bytesPerPixel;
        }
        index += paddingByteCount;
    }

    index = 0;
    for (i32 y {0}; y < imgInfo.Size.Height; ++y) {
        i32 runCount {-1};

        for (i32 x {0}; x < imgInfo.Size.Width; ++x) {
            bool isRle {true};
            for (i32 i {0}; i < bytesPerPixel; ++i) {
                if (x + 1 < imgInfo.Size.Width) {
                    isRle &= (data[index + i] == data[index + i + bytesPerPixel]);
                }
            }

            if (!isRle) {
                if (!rlePackage.empty()) {
                    rle.push_back(static_cast<u8>(128 + runCount));
                    rle.insert(rle.end(), rlePackage.begin(), rlePackage.end());
                    rlePackage.clear();
                    runCount = -1;
                }

                for (i32 i {0}; i < bytesPerPixel; ++i) {
                    rawPackage.push_back(data[index + i]);
                }
            } else {
                if (!rawPackage.empty()) {
                    rle.push_back(static_cast<u8>(runCount));
                    rle.insert(rle.end(), rawPackage.begin(), rawPackage.end());
                    rawPackage.clear();
                    runCount = -1;
                }

                if (rlePackage.empty()) {
                    for (i32 i {0}; i < bytesPerPixel; ++i) {
                        rlePackage.push_back(data[index + i]);
                    }
                }
            }

            runCount++;
            if (runCount == 127 || x == imgInfo.Size.Width - 1) {
                if (!rawPackage.empty()) {
                    rle.push_back(static_cast<u8>(runCount));
                    rle.insert(rle.end(), rawPackage.begin(), rawPackage.end());
                    rawPackage.clear();
                }

                if (!rlePackage.empty()) {
                    rle.push_back(static_cast<u8>(128 + runCount));
                    rle.insert(rle.end(), rlePackage.begin(), rlePackage.end());
                    rlePackage.clear();
                }

                runCount = -1;
            }

            index += bytesPerPixel;
        }

        index += paddingByteCount;
    }

    out.write<u8>(rle);
}

void tga_encoder::write_extension_area(io::ostream& out) const
{
    out.write<u16, std::endian::little>(495);

    std::array<u8, 492> buffer {};
    buffer.fill(0);
    out.write(buffer);

    out.write<u8>(static_cast<u8>(tga::attribute_type::Alpha));
}

void tga_encoder::write_footer(io::ostream& out, std::streamoff extOffset) const
{
    out.write<u32, std::endian::little>(static_cast<u32>(extOffset));
    out.write<u32, std::endian::little>(0);
    out.write<u8>(SIGNATURE);
}

}
