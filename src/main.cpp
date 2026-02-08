/**
 * H.264 Motion Vector Extraction - FFmpeg C++ Boilerplate
 *
 * Decodes H.264 video via libavcodec and extracts motion vectors
 * using AV_FRAME_DATA_MOTION_VECTORS side data (requires export_mvs).
 */

#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/motion_vector.h>
}

// -----------------------------------------------------------------------------
// RAII deleters for FFmpeg types
// -----------------------------------------------------------------------------
struct AvFormatContextDeleter {
    void operator()(AVFormatContext* p) const {
        if (p) avformat_close_input(&p);
    }
};

struct AvCodecContextDeleter {
    void operator()(AVCodecContext* p) const {
        if (p) avcodec_free_context(&p);
    }
};

struct AvFrameDeleter {
    void operator()(AVFrame* p) const {
        if (p) av_frame_free(&p);
    }
};

struct AvPacketDeleter {
    void operator()(AVPacket* p) const {
        if (p) av_packet_free(&p);
    }
};

using AvFormatContextPtr = std::unique_ptr<AVFormatContext, AvFormatContextDeleter>;
using AvCodecContextPtr = std::unique_ptr<AVCodecContext, AvCodecContextDeleter>;
using AvFramePtr = std::unique_ptr<AVFrame, AvFrameDeleter>;
using AvPacketPtr = std::unique_ptr<AVPacket, AvPacketDeleter>;

// -----------------------------------------------------------------------------
// Motion vector representation (C++-friendly view of AVMotionVector)
// -----------------------------------------------------------------------------
struct MotionVector {
    int32_t source;      // -1 = forward pred, 0 = current, 1 = backward pred
    uint32_t block_w;    // block width
    uint32_t block_h;    // block height
    int32_t src_x;       // source block position
    int32_t src_y;
    int32_t dst_x;       // destination block position
    int32_t dst_y;
    uint64_t flags;      // MV flags
    int32_t motion_x;    // motion vector in x (motion_scale units)
    int32_t motion_y;    // motion vector in y
    uint32_t motion_scale;
};

// -----------------------------------------------------------------------------
// Helper: FFmpeg error code to string
// -----------------------------------------------------------------------------
static std::string avErrorString(int errnum) {
    char errbuf[AV_ERROR_MAX_STRING_SIZE];
    if (av_strerror(errnum, errbuf, sizeof(errbuf)) == 0)
        return std::string(errbuf);
    return "unknown error";
}

// -----------------------------------------------------------------------------
// H.264 MV Extractor
// -----------------------------------------------------------------------------
class H264MvExtractor {
public:
    H264MvExtractor() = default;
    ~H264MvExtractor() = default;

    void open(const std::string& path);

    // Returns true when a frame was decoded; call in a loop until false.
    [[nodiscard]] bool decodeNextFrame();

    // After decodeNextFrame() returns true, call this to get MVs for the frame.
    [[nodiscard]] std::vector<MotionVector> getMotionVectors() const;

    [[nodiscard]] int frameCount() const { return frame_count_; }
    [[nodiscard]] int width() const { return width_; }
    [[nodiscard]] int height() const { return height_; }
    [[nodiscard]] bool isOpen() const { return fmt_ctx_ != nullptr; }

private:
    void openCodecContext();

    AvFormatContextPtr fmt_ctx_;
    AvCodecContextPtr video_dec_ctx_;
    AVStream* video_stream_ = nullptr;
    AvFramePtr frame_;
    AvPacketPtr pkt_;

    std::string path_;
    int video_stream_idx_ = -1;
    int frame_count_ = 0;
    int width_ = 0;
    int height_ = 0;
};

void H264MvExtractor::openCodecContext() {
    AVCodec* dec = nullptr;
    int ret = av_find_best_stream(fmt_ctx_.get(), AVMEDIA_TYPE_VIDEO, -1, -1, &dec, 0);
    if (ret < 0) {
        std::ostringstream oss;
        oss << "Could not find video stream: " << avErrorString(ret);
        throw std::runtime_error(oss.str());
    }

    video_stream_idx_ = ret;
    video_stream_ = fmt_ctx_->streams[video_stream_idx_];

    // Prefer H.264 decoder when available
    if (dec && dec->id != AV_CODEC_ID_H264) {
        const AVCodec* h264 = avcodec_find_decoder(AV_CODEC_ID_H264);
        if (h264) dec = const_cast<AVCodec*>(h264);
    }

    AVCodecContext* ctx = avcodec_alloc_context3(dec);
    if (!ctx)
        throw std::runtime_error("Failed to allocate codec context");

    video_dec_ctx_.reset(ctx);

    ret = avcodec_parameters_to_context(video_dec_ctx_.get(), video_stream_->codecpar);
    if (ret < 0) {
        std::ostringstream oss;
        oss << "Failed to copy codec parameters: " << avErrorString(ret);
        throw std::runtime_error(oss.str());
    }

    AVDictionary* opts = nullptr;
    av_dict_set(&opts, "flags2", "+export_mvs", 0);
    ret = avcodec_open2(video_dec_ctx_.get(), dec, &opts);
    av_dict_free(&opts);
    if (ret < 0) {
        std::ostringstream oss;
        oss << "Failed to open codec: " << avErrorString(ret);
        throw std::runtime_error(oss.str());
    }

    width_ = video_dec_ctx_->width;
    height_ = video_dec_ctx_->height;
}

void H264MvExtractor::open(const std::string& path) {
    path_ = path;

    AVFormatContext* raw_fmt = nullptr;
    int ret = avformat_open_input(&raw_fmt, path_.c_str(), nullptr, nullptr);
    if (ret < 0) {
        std::ostringstream oss;
        oss << "Could not open source file '" << path_ << "': " << avErrorString(ret);
        throw std::runtime_error(oss.str());
    }
    fmt_ctx_.reset(raw_fmt);

    if (avformat_find_stream_info(fmt_ctx_.get(), nullptr) < 0)
        throw std::runtime_error("Could not find stream information");

    openCodecContext();

    AVFrame* raw_frame = av_frame_alloc();
    AVPacket* raw_pkt = av_packet_alloc();
    if (!raw_frame || !raw_pkt)
        throw std::runtime_error("Failed to allocate frame or packet");
    frame_.reset(raw_frame);
    pkt_.reset(raw_pkt);
}

[[nodiscard]] bool H264MvExtractor::decodeNextFrame() {
    if (!isOpen() || !pkt_)
        return false;

    for (;;) {
        int ret = avcodec_receive_frame(video_dec_ctx_.get(), frame_.get());
        if (ret == 0) {
            frame_count_++;
            return true;
        }
        if (ret == AVERROR(EAGAIN)) {
            // need more data
        } else if (ret == AVERROR_EOF) {
            return false;
        } else {
            std::ostringstream oss;
            oss << "Error receiving frame: " << avErrorString(ret);
            throw std::runtime_error(oss.str());
        }

        ret = av_read_frame(fmt_ctx_.get(), pkt_.get());
        if (ret < 0) {
            avcodec_send_packet(video_dec_ctx_.get(), nullptr);
            continue;
        }
        if (pkt_->stream_index != video_stream_idx_) {
            av_packet_unref(pkt_.get());
            continue;
        }
        ret = avcodec_send_packet(video_dec_ctx_.get(), pkt_.get());
        av_packet_unref(pkt_.get());
        if (ret < 0) {
            std::ostringstream oss;
            oss << "Error sending packet: " << avErrorString(ret);
            throw std::runtime_error(oss.str());
        }
    }
}

[[nodiscard]] std::vector<MotionVector> H264MvExtractor::getMotionVectors() const {
    std::vector<MotionVector> out;
    if (!frame_)
        return out;

    AVFrameSideData* sd = av_frame_get_side_data(frame_.get(), AV_FRAME_DATA_MOTION_VECTORS);
    if (!sd)
        return out;

    const AVMotionVector* mvs = reinterpret_cast<const AVMotionVector*>(sd->data);
    const size_t n = sd->size / sizeof(AVMotionVector);
    out.reserve(n);

    for (size_t i = 0; i < n; i++) {
        const AVMotionVector* mv = &mvs[i];
        out.push_back({
            mv->source,
            mv->w,
            mv->h,
            mv->src_x,
            mv->src_y,
            mv->dst_x,
            mv->dst_y,
            mv->flags,
            mv->motion_x,
            mv->motion_y,
            mv->motion_scale
        });
    }
    return out;
}

// -----------------------------------------------------------------------------
// Main
// -----------------------------------------------------------------------------
int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: " << (argv[0] ? argv[0] : "extract_mvs") << " <h264_video>\n";
        return 1;
    }

    try {
        H264MvExtractor ext;
        ext.open(argv[1]);

        std::cout << "Stream: " << ext.width() << "x" << ext.height() << "\n";
        std::cout << "framenum,source,blockw,blockh,srcx,srcy,dstx,dsty,flags,motion_x,motion_y,motion_scale\n";

        while (ext.decodeNextFrame()) {
            std::vector<MotionVector> mvs = ext.getMotionVectors();
            for (const auto& mv : mvs) {
                std::cout << ext.frameCount() << "," << mv.source << ","
                          << mv.block_w << "," << mv.block_h << ","
                          << mv.src_x << "," << mv.src_y << ","
                          << mv.dst_x << "," << mv.dst_y << ","
                          << "0x" << std::hex << mv.flags << std::dec << ","
                          << mv.motion_x << "," << mv.motion_y << "," << mv.motion_scale << "\n";
            }
        }

        std::cout << "Decoded " << ext.frameCount() << " frames.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
}
