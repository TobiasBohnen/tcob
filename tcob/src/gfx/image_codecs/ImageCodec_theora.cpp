// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#include "ImageCodec_theora.hpp"

#if defined(TCOB_ENABLE_FILETYPES_GFX_THEORA)

    #include <chrono>
    #include <cstddef>
    #include <optional>
    #include <span>
    #include <thread>
    #include <utility>

    #include <theoraplay.h>

    #include "tcob/core/io/Stream.hpp"
    #include "tcob/gfx/Image.hpp"

namespace tcob::gfx::detail {

extern "C" {
static auto Read(THEORAPLAY_Io* io, void* buf, long buflen) -> long
{
    auto* stream {static_cast<io::istream*>(io->userdata)};
    return static_cast<long>(stream->read_to<std::byte>({static_cast<std::byte*>(buf), static_cast<usize>(buflen)}));
}

static auto Streamlen(THEORAPLAY_Io* io) -> long
{
    auto* stream {static_cast<io::istream*>(io->userdata)};
    return static_cast<long>(stream->size_in_bytes());
}

static auto Seek(THEORAPLAY_Io* io, long absolute_offset) -> int
{
    auto* stream {static_cast<io::istream*>(io->userdata)};
    return stream->seek(absolute_offset, io::seek_dir::Begin) ? 0 : -1;
}

static void Close(THEORAPLAY_Io*)
{
    // stream is closed in theora_anim_decoder destructor
}
}

constexpr i32                  MAX_FRAMES {20};
constexpr std::chrono::seconds WAIT_TIMEOUT {5};

    #if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
constexpr bool MULTI_THREADED {true};
    #else
constexpr bool MULTI_THREADED {false};
    #endif

// waits until ready() returns true; fails on error, end of decoding or timeout
static auto WaitFor(THEORAPLAY_Decoder* decoder, auto&& ready) -> bool
{
    auto const deadline {std::chrono::steady_clock::now() + WAIT_TIMEOUT};
    while (!ready()) {
        if (THEORAPLAY_decodingError(decoder) || std::chrono::steady_clock::now() > deadline) { return false; }
        if (!THEORAPLAY_isDecoding(decoder)) { return ready(); }
        std::this_thread::yield();
    }

    return true;
}

theora_decoder::theora_decoder()
{
    _io.read      = &Read;
    _io.streamlen = &Streamlen;
    _io.seek      = &Seek;
    _io.close     = &Close;
}

theora_decoder::~theora_decoder()
{
    stop();
}

auto theora_decoder::open() -> std::optional<image::information>
{
    stop();

    _io.userdata = &stream();
    _startPos    = stream().tell();
    if (!start()) { return std::nullopt; }

    return image::information {.Size = _size, .Format = image::format::RGBA};
}

auto theora_decoder::current_frame() const -> std::span<u8 const>
{
    if (!_currentFrame) { return {}; }
    return {_currentFrame->pixels, _currentFrame->height * _currentFrame->width * 4};
}

auto theora_decoder::advance_to(milliseconds ts) -> animated_image_decoder::status
{
    if (!_decoder) { return animated_image_decoder::status::DecodeFailure; }

    auto const timestamp {static_cast<i64>(ts.count())};
    bool       newFrame {false};

    for (;;) {
        if (!_nextFrame) { _nextFrame = fetch_frame(); }
        if (!_nextFrame || std::cmp_greater(_nextFrame->playms, timestamp)) { break; }

        if (_currentFrame) { THEORAPLAY_freeVideo(_currentFrame); }
        _currentFrame = _nextFrame;
        _nextFrame    = nullptr;
        newFrame      = true;
    }

    if (newFrame) { return animated_image_decoder::status::NewFrame; }
    if (THEORAPLAY_decodingError(_decoder)) { return animated_image_decoder::status::DecodeFailure; }
    if (_nextFrame || THEORAPLAY_isDecoding(_decoder)) { return animated_image_decoder::status::OldFrame; }

    return animated_image_decoder::status::NoMoreFrames;
}

void theora_decoder::reset()
{
    if (!_decoder) { return; }

    stop();
    stream().seek(_startPos, io::seek_dir::Begin);
    start(); // on failure advance_to returns DecodeFailure
}

auto theora_decoder::start() -> bool
{
    _decoder = THEORAPLAY_startDecode(&_io, MAX_FRAMES, THEORAPLAY_VIDFMT_RGBA, nullptr, MULTI_THREADED);
    if (!_decoder) { return false; }

    // wait til initialized
    bool const initialized {WaitFor(_decoder, [this] {
        THEORAPLAY_pumpDecode(_decoder, 1); // no-op if multithreaded
        return THEORAPLAY_isInitialized(_decoder) != 0;
    })};

    // get first frame
    if (!initialized
        || !THEORAPLAY_hasVideoStream(_decoder)
        || !WaitFor(_decoder, [this] { return (_currentFrame = fetch_frame()) != nullptr; })) {
        stop();
        return false;
    }

    _size = {static_cast<i32>(_currentFrame->width), static_cast<i32>(_currentFrame->height)};
    return true;
}

void theora_decoder::stop()
{
    if (_currentFrame) {
        THEORAPLAY_freeVideo(_currentFrame);
        _currentFrame = nullptr;
    }

    if (_nextFrame) {
        THEORAPLAY_freeVideo(_nextFrame);
        _nextFrame = nullptr;
    }

    if (_decoder) {
        THEORAPLAY_stopDecode(_decoder);
        _decoder = nullptr;
    }
}

auto theora_decoder::fetch_frame() -> THEORAPLAY_VideoFrame const*
{
    THEORAPLAY_pumpDecode(_decoder, 1);

    // audio is not used; discard it so it doesn't pile up
    while (auto const* audio {THEORAPLAY_getAudio(_decoder)}) {
        THEORAPLAY_freeAudio(audio);
    }

    return THEORAPLAY_getVideo(_decoder);
}

}

#endif
