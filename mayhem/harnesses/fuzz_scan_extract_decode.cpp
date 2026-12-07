// Fuzz the receiver C API cimbard_scan_extract_decode (src/lib/cimbar_js/cimbar_recv_js.h): a raw
// camera frame (RGB / RGBA / NV12 / YUV420p) goes through get_rgb, Extractor::extract and
// Decoder::decode_fountain into the caller's buffer.
// Input header: byte0 mode, byte1 format, u16 width (LE), then pixel data. The frame height is
// derived from the pixel bytes that follow (as many whole rows as fit), and both sides are clamped
// to [kMinDim, kMaxDim]; the pixel bytes are tiled to fill the frame, so every input reaches the
// scanner, whatever its length.
//
// Why kMinDim: Scanner sets _skip = min(rows, cols) / 60 (src/lib/extractor/Scanner.h:170), which is
// 0 for a frame under 60 px on a side, and t1_scan_rows (Scanner.h:288, `y += skip`) then never
// advances: an upstream infinite loop, reported once as a finding in the integration PR. Without the
// floor nearly every mutated (short) input forms such a frame and hangs, so the whole target stalls
// (Mayhem run #3: 0 edges). Frames are built at >= 64 px instead of rejecting short inputs.
#include "cimbar_js/cimbar_recv_js.h"
#include <opencv2/core.hpp>
#include <opencv2/core/ocl.hpp>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

static const int kModes[] = {4, 8, 66, 67, 68};
static const int kFormats[] = {3, 4, 12, 420};
static const unsigned kMinDim = 64;   // > 60, see Scanner.h:170 above; even, for 4:2:0
static const unsigned kMaxDim = 1200;

extern "C" int LLVMFuzzerInitialize(int*, char***)
{
	cv::setNumThreads(0);
	cv::ocl::setUseOpenCL(false);
	return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size < 4)
		return -1;
	cimbard_configure_decode(kModes[data[0] % 5]);
	int format = kFormats[data[1] % 4];
	unsigned w = (data[2] | (data[3] << 8)) % (kMaxDim + 1);
	data += 4; size -= 4;
	const bool yuv = (format == 12 || format == 420);
	// Bytes per "row unit": one row for RGB/RGBA, a pair of rows (Y + half-res chroma) for 4:2:0.
	const size_t unit = (format == 4) ? 4 : 3;
	const unsigned rowsPerUnit = yuv ? 2 : 1;
	w = std::max(w, kMinDim);
	if (yuv)
		w &= ~1u;
	unsigned h = (unsigned)std::min<size_t>(size / ((size_t)w * unit), kMaxDim) * rowsPerUnit;
	h = std::min(std::max(h, kMinDim), kMaxDim);
	// Caller contract (cimbar_recv_js.h: "imgsize=width*height*channels"): the API trusts imgw/imgh/
	// format to describe the buffer, so pass exactly that many bytes (the input, tiled; zeros if empty).
	size_t need = (format == 4) ? (size_t)w * h * 4 : (format == 3) ? (size_t)w * h * 3 : (size_t)w * h * 3 / 2;
	std::vector<unsigned char> px(need, 0);
	if (size > 0)
		for (size_t off = 0; off < need; off += size)
			memcpy(px.data() + off, data, std::min(size, need - off));
	std::vector<unsigned char> out(cimbard_get_bufsize());
	try {
		cimbard_scan_extract_decode(px.data(), w, h, format, out.data(), out.size());
	} catch (const cv::Exception&) {
	}
	return 0;
}
