// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#include "ImageCodec_gif.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <limits>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "tcob/core/Color.hpp"
#include "tcob/core/Rect.hpp"
#include "tcob/core/io/Stream.hpp"
#include "tcob/gfx/Image.hpp"
#include "tcob/gfx/ImageQuant.hpp"

namespace tcob::gfx::detail {

static constexpr i32 MAX_STACK_SIZE {4096};

auto gif::read_color_table(i32 ncolors, io::istream& reader) -> std::vector<color>
{
    std::vector<u8> c(ncolors * 3);
    reader.read_to<u8>(c);

    std::vector<color> retValue;
    retValue.reserve(ncolors);
    for (i32 i {0}, j {0}; i < ncolors; i++) {
        u8 const r {static_cast<u8>(static_cast<u32>(c[j++]) & 0xff)};
        u8 const g {static_cast<u8>(static_cast<u32>(c[j++]) & 0xff)};
        u8 const b {static_cast<u8>(static_cast<u32>(c[j++]) & 0xff)};
        retValue.emplace_back(r, g, b, 255);
    }

    return retValue;
}

auto gif::header::read(io::istream& reader) -> bool
{
    Id = "";
    for (i32 i {0}; i < 6; i++) {
        Id += reader.read<char>();
    }

    //.ReadLogicalScreenDescriptor(s);
    // logical screen size
    Width  = reader.read<u16, std::endian::little>();
    Height = reader.read<u16, std::endian::little>();
    if (Width > image_decoder::MAX_SIZE || Height > image_decoder::MAX_SIZE) { return false; }

    // packed fields
    i32 packed {reader.read<u8>()};
    GlobalColorTableFlag = (packed & 0x80) != 0; // 1   : global color table flag
    // 2-4 : color resolution
    // 5   : gct sort flag
    GlobalColorTableSize = 2 << (packed & 7); // 6-8 : gct size

    BackgroundIndex = reader.read<u8>();      // background color index
    PixelAspect     = reader.read<u8>();      // pixel aspect ratio

    if (GlobalColorTableFlag) {
        GlobalColorTable = read_color_table(GlobalColorTableSize, reader);
    }

    return true;
}

////////////////////////////////////////////////////////////

auto gif_decoder::decode(io::istream& in) -> std::optional<image>
{
    if (decode_info(in) && read_contents(in) == animated_image_decoder::status::NewFrame) {
        return _currentFrame;
    }

    return std::nullopt;
}

auto gif_decoder::decode_info(io::istream& in) -> std::optional<image::information>
{
    if (!_header.read(in)) { return std::nullopt; }
    if (!_header.Id.starts_with("GIF")) { return std::nullopt; }

    _pixelCache.resize(_header.Height * _header.Width * gif::BPP);
    reset_state();
    return image::information {.Size = {_header.Width, _header.Height}, .Format = image::format::RGBA};
}

////////////////////////////////////////////////////////////

auto gif_decoder::open() -> std::optional<image::information>
{
    auto&      in {stream()};
    auto const info {decode_info(in)};
    if (!info) { return std::nullopt; }

    _contentOffset = in.tell();
    if (read_contents(in) == animated_image_decoder::status::DecodeFailure) { return std::nullopt; }

    return info;
}

auto gif_decoder::current_frame() const -> std::span<u8 const>
{
    return _currentFrame.data();
}

auto gif_decoder::advance_to(milliseconds ts) -> animated_image_decoder::status
{
    if (!_header.Id.starts_with("GIF")) {
        return animated_image_decoder::status::DecodeFailure;
    }

    if (ts <= _currentTimestamp) {
        return animated_image_decoder::status::OldFrame;
    }

    auto& in {stream()};
    for (;;) {
        auto const status {read_contents(in)};
        if (status == animated_image_decoder::status::NoMoreFrames) { break; }
        if (status == animated_image_decoder::status::DecodeFailure) { return status; }
        if (ts <= _currentTimestamp) {
            return animated_image_decoder::status::NewFrame;
        }
    }

    return animated_image_decoder::status::NoMoreFrames;
}

void gif_decoder::reset()
{
    reset_state();
    stream().seek(_contentOffset, io::seek_dir::Begin);
}

void gif_decoder::reset_state()
{
    _dispose         = 0;
    _hasTransparency = false;
    _transIndex      = 0;

    _prevDispose = 0;
    _prevRect    = {};
    _restoreCache.clear();
    std::ranges::fill(_pixelCache, u8 {0});

    _currentTimestamp = milliseconds::zero();
}

////////////////////////////////////////////////////////////

auto gif_decoder::read_contents(io::istream& reader) -> animated_image_decoder::status
{
    auto retValue {animated_image_decoder::status::NoMoreFrames};

    // read GIF file content blocks
    bool done {false};

    while (!done) {
        switch (reader.read<u8>()) {

        case 0x21:     // extension
            switch (reader.read<u8>()) {
            case 0xf9: // graphics control extension
                read_graphic_control_ext(reader);
                break;

            default: // uninteresting extension
                skip_blocks(reader);
                break;
            }
            break;

        case 0x2C: // image separator
            retValue         = read_frame(reader)
                ? animated_image_decoder::status::NewFrame
                : animated_image_decoder::status::DecodeFailure;
            done             = true; // stop after one image
            _dispose         = 0;    // graphic control extension applies to one image only
            _hasTransparency = false;
            break;

        case 0x3b: // terminator
            done = true;
            break;

        case 0x00: // bad byte, but keep going and see what happens
            break;
        }

        if (reader.is_eof()) {
            done = true; // unexpected eof; missing terminator
        }
    }

    return retValue;
}

auto gif_decoder::decode_frame_data(io::istream& reader, u16 iw, u16 ih) -> std::vector<u8>
{
    std::array<u8, MAX_STACK_SIZE + 1> pixelStack {};
    std::array<i16, MAX_STACK_SIZE>    prefix {};
    std::array<u8, MAX_STACK_SIZE>     suffix {};

    //  Initialize GIF data stream decoder.
    i32 const dataSize {reader.read<u8>()};
    i32 const clear {1 << dataSize};
    if (clear >= MAX_STACK_SIZE) { // TODO: error
        skip_blocks(reader);
        return {};
    }

    i32 const endOfInformation {clear + 1};
    i32       available {clear + 2};
    i32       codeSize {dataSize + 1};
    i32       codeMask {(1 << codeSize) - 1};

    i32 nullCode {-1}, inCode {0}, code {0};
    i32 oldCode {nullCode};

    for (; code < clear; code++) {
        prefix[code] = 0;
        suffix[code] = static_cast<u8>(code);
    }

    //  Decode GIF pixel stream.
    i32 datum {0}, bits {0}, count {0}, first {0}, top {0}, index {0}, bi {0};

    std::vector<u8> retValue(iw * ih);

    i32 const npix {iw * ih};
    bool      terminated {false};
    for (i32 i {0}; i < npix;) {
        if (top == 0) {
            if (bits < codeSize) {
                //  Load bytes until there are enough bits for a code.
                if (count == 0) {
                    // Read a new data block.
                    count = read_block(reader);
                    if (count <= 0) {
                        terminated = true;
                        break;
                    }
                    bi = 0;
                }
                datum += (static_cast<i32>(_block[bi]) & 0xff) << bits;
                bits += 8;
                bi++;
                count--;
                continue;
            }

            //  Get the next code.
            code = datum & codeMask;
            datum >>= codeSize;
            bits -= codeSize;

            //  interpret the code
            if ((code > available) || (code == endOfInformation)) {
                break;
            }
            if (code == clear) {
                //  Reset decoder.
                codeSize  = dataSize + 1;
                codeMask  = (1 << codeSize) - 1;
                available = clear + 2;
                oldCode   = nullCode;
                continue;
            }
            if (oldCode == nullCode) {
                if (code >= clear) { break; } // first code must be a literal
                pixelStack[top++] = suffix[code];
                oldCode           = code;
                first             = code;
                continue;
            }
            inCode = code;
            if (code == available) {
                pixelStack[top++] = static_cast<u8>(first);
                code              = oldCode;
            }
            while (code > clear) {
                pixelStack[top++] = suffix[code];
                code              = prefix[code];
            }
            first = static_cast<i32>(suffix[code]) & 0xff;

            pixelStack[top++] = static_cast<u8>(first);

            //  Add a new string to the string table, unless it is full
            if (available < MAX_STACK_SIZE) {
                prefix[available] = static_cast<i16>(oldCode);
                suffix[available] = static_cast<u8>(first);
                available++;
                if (((available & codeMask) == 0) && (available < MAX_STACK_SIZE)) {
                    codeSize++;
                    codeMask += available;
                }
            }
            oldCode = inCode;
        }

        top--;
        retValue[index++] = pixelStack[top];

        i++;
    }

    for (i32 i {index}; i < npix; i++) {
        retValue[i] = 0;                      // clear missing pixels
    }

    if (!terminated) { skip_blocks(reader); } // consume remaining sub-blocks

    return retValue;
}

auto gif_decoder::read_block(io::istream& reader) -> i32
{
    if (reader.is_eof()) {
        _blockSize = 0;
        return 0;
    }

    _blockSize = reader.read<u8>();
    usize n {0};
    while (n < _blockSize) {
        usize count {0};
        count = reader.read_to<u8>({_block.data() + n, (_blockSize - n)});
        if (count == 0) { break; }
        n += count;
    }
    return static_cast<i32>(n);
}

void gif_decoder::skip_blocks(io::istream& reader)
{
    while (read_block(reader) > 0) { }
}

void gif_decoder::read_graphic_control_ext(io::istream& reader)
{
    reader.read<u8>();                    // block size
    i32 const packed {reader.read<u8>()}; // packed fields
    _dispose = (packed & 0x1c) >> 2;      // disposal method
    if (_dispose == 0) {
        _dispose = 1;                     // elect to keep old image if discretionary
    }

    _hasTransparency = (packed & 1) != 0;

    milliseconds const delay {reader.read<u16, std::endian::little>() * 10};
    _currentTimestamp += delay;

    _transIndex = reader.read<u8>(); // transparent color index
    reader.read<u8>();               // block terminator
}

auto gif_decoder::read_frame(io::istream& reader) -> bool
{
    u16 const ix {reader.read<u16, std::endian::little>()}; // (sub)image position & size
    u16 const iy {reader.read<u16, std::endian::little>()};
    u16 const iw {reader.read<u16, std::endian::little>()};
    u16 const ih {reader.read<u16, std::endian::little>()};

    u8 const   packed {reader.read<u8>()};
    bool const lctFlag {(packed & 0x80) != 0};    // 1 - local color table flag
    bool const interlaced {(packed & 0x40) != 0}; // 2 - interlace flag
    // 3 - sort flag
    // 4-5 - reserved
    i32 const  lctSize {2 << (packed & 7)}; // 6-8 - local color table size

    std::vector<color> const act {lctFlag
                                      ? gif::read_color_table(lctSize, reader)
                                      : _header.GlobalColorTable};

    if (iw > MAX_SIZE || ih > MAX_SIZE || act.empty()) { // TODO: error
        reader.read<u8>();                               // minimum code size
        skip_blocks(reader);
        return false;
    }

    auto const data {decode_frame_data(reader, iw, ih)}; // decode pixel data
    if (data.empty()) { return false; }                  // TODO: error

    // dispose of the previous frame
    if (_prevDispose == 2) {
        clear_pixel_cache(_prevRect);
    } else if (_prevDispose == 3 && !_restoreCache.empty()) {
        _pixelCache = _restoreCache;
    }
    if (_dispose == 3) { _restoreCache = _pixelCache; }

    _prevDispose = _dispose;
    _prevRect    = {ix, iy, iw, ih};

    // draw
    struct pass {
        i32 Start;
        i32 Step;
    };
    static constexpr std::array<pass, 4> interlacedPasses {{{0, 8}, {4, 8}, {2, 4}, {1, 2}}};
    static constexpr std::array<pass, 1> progressivePasses {{{0, 1}}};

    std::span<pass const> const passes {interlaced
                                            ? std::span<pass const> {interlacedPasses}
                                            : std::span<pass const> {progressivePasses}};

    usize index {0};
    for (auto const [start, step] : passes) {
        for (i32 y {start}; y < ih; y += step) {
            for (i32 x {0}; x < iw; ++x) {
                u8 const palIdx {data[index++]};
                if (_hasTransparency && palIdx == _transIndex) { continue; }
                if (palIdx >= act.size()) { return false; } // TODO: error
                if ((x + ix) >= _header.Width || (y + iy) >= _header.Height) { continue; }

                auto [r, g, b, a] {act[palIdx]};
                usize const pixInd {((static_cast<usize>(y + iy) * _header.Width) + (x + ix)) * gif::BPP};
                _pixelCache[pixInd + 0] = r;
                _pixelCache[pixInd + 1] = g;
                _pixelCache[pixInd + 2] = b;
                _pixelCache[pixInd + 3] = a;
            }
        }
    }

    _currentFrame = image::Create({_header.Width, _header.Height}, image::format::RGBA, _pixelCache);
    return true;
}

void gif_decoder::clear_pixel_cache(rect_i const& rect)
{
    i32 const left {rect.left()};
    i32 const right {std::min<i32>(left + rect.width(), _header.Width)};
    i32 const bottom {std::min<i32>(rect.top() + rect.height(), _header.Height)};
    if (left >= right) { return; }

    for (i32 y {rect.top()}; y < bottom; ++y) {
        usize const offset {((static_cast<usize>(y) * _header.Width) + left) * gif::BPP};
        std::fill_n(_pixelCache.begin() + offset, (right - left) * gif::BPP, u8 {0});
    }
}

////////////////////////////////////////////////////////////

auto gif_encoder::encode(image const& image, io::ostream& out) -> bool
{
    start(out);
    image_frame const frame {.Image = image, .Duration = milliseconds::zero()};
    if (add_frame(frame, out)) { return finish(out); }
    return false;
}

void gif_encoder::start()
{
    start(stream());
}

auto gif_encoder::add_frame(image_frame const& frame) -> bool
{
    return add_frame(frame, stream());
}

auto gif_encoder::finish() -> bool
{
    return finish(stream());
}

void gif_encoder::start(io::ostream& out)
{
    _transIndex = 0;
    _firstFrame = true;
    out.write("GIF89a"); // header
}

auto gif_encoder::add_frame(image_frame const& frame, io::ostream& out) -> bool
{
    auto const size {frame.Image.info().Size};
    i32 const  maxValue {std::numeric_limits<u16>::max()};
    if (size.Width <= 0 || size.Height <= 0 || size.Width > maxValue || size.Height > maxValue) { return false; }

    if (!_sizeSet) {
        _width  = static_cast<u16>(size.Width);
        _height = static_cast<u16>(size.Height);
    }

    auto const palette {octree_quant::GetPalette(frame.Image, 256)};
    auto const newFrame {floyd_steinberg_dither {palette}.to_indexed(frame.Image)};

    if (_firstFrame) {
        write_lsd(out);              // logical screen descriptior
        write_palette(out, palette); // global color table
        write_netscape_loop(out);
    }

    _delay = static_cast<u16>(std::clamp(static_cast<i64>(frame.Duration.count() / 10), i64 {0}, i64 {maxValue}));

    write_graphic_ctrl_ext(out);     // write graphic control extension
    write_image_desc(out);           // image descriptor
    if (!_firstFrame) {
        write_palette(out, palette); // local color table
    }
    write_pixels(out, newFrame);     // encode and write pixel data
    _firstFrame = false;
    return true;
}

auto gif_encoder::finish(io::ostream& out) -> bool
{
    out.write<u8>(0x3b); // gif trailer
    return true;
}

void gif_encoder::write_graphic_ctrl_ext(io::ostream& out) const
{
    out.write<u8>(0x21); // extension introducer
    out.write<u8>(0xf9); // GCE label
    out.write<u8>(4);    // data block size
    i32 transp {0}, disp {0};
    if (_transparent == colors::Transparent) {
        transp = 0;
        disp   = 0;          // dispose = no action
    } else {
        transp = 1;
        disp   = 2;          // force clear if using transparent color
    }
    if (_dispose >= 0) {
        disp = _dispose & 7; // user override
    }
    disp <<= 2;

    // packed fields
    out.write<u8>(static_cast<u8>(0 | disp | 0 | transp));

    out.write<u16, std::endian::little>(_delay); // delay x 1/100 sec
    out.write<u8>(_transIndex);                  // transparent color index
    out.write<u8>(0);                            // block terminator
}

void gif_encoder::write_image_desc(io::ostream& out) const
{
    out.write<u8>(0x2c);                         // image separator
    out.write<u16, std::endian::little>(0);      // image position x,y = 0,0
    out.write<u16, std::endian::little>(0);
    out.write<u16, std::endian::little>(_width); // image size
    out.write<u16, std::endian::little>(_height);
    // packed fields
    if (_firstFrame) {
        // no LCT  - GCT is used for first (or only) frame
        out.write<u8>(0);
    } else {
        // specify normal LCT
        out.write<u8>(static_cast<u8>(0x80 | // 1 local color table  1=yes
                                      0 |    // 2 interlace - 0=no
                                      0 |    // 3 sorted - 0=no
                                      0 |    // 4-5 reserved
                                      7));   // 6-8 size of color table
    }
}

void gif_encoder::write_lsd(io::ostream& out) const
{
    // logical screen size
    out.write<u16, std::endian::little>(_width);
    out.write<u16, std::endian::little>(_height);
    // packed fields
    out.write<u8>(static_cast<u8>(0x80 | // 1   : global color table flag = 1 (gct used)
                                  0x70 | // 2-4 : color resolution = 7
                                  0x00 | // 5   : gct sort flag = 0
                                  7));   // 6-8 : gct size

    out.write<u8>(0);                    // background color index
    out.write<u8>(0);                    // pixel aspect ratio - assume 1:1
}

void gif_encoder::write_palette(io::ostream& out, std::span<color const> pal) const
{
    for (auto c : pal) {
        out.write<u8>(c.R);
        out.write<u8>(c.G);
        out.write<u8>(c.B);
    }
    i32 const n {static_cast<i32>((3 * 256) - (3 * pal.size()))};
    for (i32 i = 0; i < n; i++) {
        out.write<u8>(0);
    }
}

void gif_encoder::write_netscape_loop(io::ostream& out)
{
    out.write<u8>(0x21);      // Extension Introducer
    out.write<u8>(0xFF);      // Application Label
    out.write<u8>(0x0B);      // Block Size
    out.write("NETSCAPE2.0"); // App Identifier
    out.write<u8>(0x03);      // Sub-block data size
    out.write<u8>(0x01);      // Sub-block ID
    out.write<u8>(0x00);      // Loop Count LSB (0 = infinite)
    out.write<u8>(0x00);      // Loop Count MSB
    out.write<u8>(0x00);      // Block Terminator
}

class lzw_encoder {
    class bit_encoder {
    public:
        std::vector<u8> OutList;
        i32             InBit;

        bit_encoder(i32 init)
            : InBit {init}
        {
            OutList.reserve(1024);
        }

        void add(i32 inCode)
        {
            _currentVal |= (static_cast<u32>(inCode) << _currentBit);
            _currentBit += InBit;

            while (_currentBit >= 8) {
                OutList.push_back(static_cast<u8>(_currentVal & 0xFF));
                _currentVal >>= 8;
                _currentBit -= 8;
            }
        }

        void end()
        {
            if (_currentBit > 0) {
                OutList.push_back(static_cast<u8>(_currentVal & 0xFF));
            }
            _currentVal = 0;
            _currentBit = 0;
        }

    private:
        i32 _currentBit {0};
        u32 _currentVal {0};
    };

public:
    lzw_encoder(std::span<u32 const> pixel, u8 cd)
        : _colorDepth {std::max<u8>(2, cd)}
        , _indexedPixel {pixel}
    {
    }

    void encode(io::ostream& out)
    {
        i32 const clearCode {(1 << _colorDepth)};
        i32 const endCode {clearCode + 1};

        i32 availableCode {endCode + 1};
        i32 currentCodeSize {_colorDepth + 1};

        std::unordered_map<u32, i32> codeTable;
        codeTable.reserve(MAX_STACK_SIZE);

        bit_encoder bitEncoder {currentCodeSize};
        out.write<u8>(_colorDepth);
        bitEncoder.add(clearCode);

        i32 prefix {-1};

        for (u32 suffix : _indexedPixel) {
            if (prefix == -1) {
                prefix = suffix;
                continue;
            }

            u32 const key {(static_cast<u32>(prefix) << 8) | suffix};

            if (auto it {codeTable.find(key)}; it != codeTable.end()) {
                prefix = it->second;
            } else {
                bitEncoder.add(prefix);

                if (availableCode < MAX_STACK_SIZE) {
                    codeTable[key] = availableCode++;
                }

                if (availableCode > (1 << currentCodeSize) && currentCodeSize < 12) {
                    currentCodeSize++;
                    bitEncoder.InBit = currentCodeSize;
                }

                if (availableCode >= MAX_STACK_SIZE) {
                    bitEncoder.add(clearCode);
                    codeTable.clear();
                    currentCodeSize  = _colorDepth + 1;
                    bitEncoder.InBit = currentCodeSize;
                    availableCode    = endCode + 1;
                }

                prefix = suffix;
            }

            flush_blocks(out, bitEncoder.OutList, false);
        }

        if (prefix != -1) {
            bitEncoder.add(prefix);
            // the decoder adds one more entry for this code and may widen before the end code
            if (availableCode == (1 << currentCodeSize) && currentCodeSize < 12) {
                bitEncoder.InBit = ++currentCodeSize;
            }
        }
        bitEncoder.add(endCode);
        bitEncoder.end();
        flush_blocks(out, bitEncoder.OutList, true);

        out.write<u8>(0x00);
    }

private:
    void flush_blocks(io::ostream& stream, std::vector<u8>& list, bool finish)
    {
        while (list.size() >= 255 || (finish && !list.empty())) {
            usize const chunkSize {std::min<usize>(list.size(), 255)};
            if (chunkSize == 0) { break; }

            stream.write<u8>(static_cast<u8>(chunkSize));
            stream.write<u8>(std::span {list.data(), chunkSize});

            list.erase(list.begin(), list.begin() + chunkSize);
        }
    }

    u8                   _colorDepth;
    std::span<u32 const> _indexedPixel;
};

void gif_encoder::write_pixels(io::ostream& out, std::vector<u32> const& buffer) const
{
    lzw_encoder enc {buffer, 8};
    enc.encode(out);
}

}
