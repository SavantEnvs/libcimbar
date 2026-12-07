// Fuzz the `cimbar` CLI decode path (src/exe/cimbar/cimbar.cpp: decode()) on an image file.
//   FUZZ_NO_DESKEW=1 : `cimbar --no-deskew` — image is treated as an already-extracted frame.
//   FUZZ_NO_DESKEW=0 : default decode — optional Undistort, Extractor::extract (Scanner, Deskewer),
//                      then decode.
// Input layout: byte0 = mode selector, byte1 = flags, rest = an encoded image (PNG/JPG/...).
// The decoded bytes go to an in-memory fountain_decoder_sink whose on_store callback mirrors the
// CLI's decompress_on_store (zstd header filename check + zstd_decompressor), but into a
// stringstream instead of a file.
#include "cimb_translator/Config.h"
#include "compression/zstd_decompressor.h"
#include "compression/zstd_header_check.h"
#include "encoder/Decoder.h"
#include "extractor/Extractor.h"
#include "extractor/SimpleCameraCalibration.h"
#include "extractor/Undistort.h"
#include "fountain/fountain_decoder_sink.h"

#include <opencv2/opencv.hpp>
#include <opencv2/core/ocl.hpp>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <vector>

static const int kModes[] = {4, 8, 66, 67, 68};

extern "C" int LLVMFuzzerInitialize(int*, char***)
{
	// Bound how large an image OpenCV will decode (resource cap, not a validity check).
	setenv("OPENCV_IO_MAX_IMAGE_PIXELS", "4194304", 0);
	cv::setNumThreads(0);
	cv::ocl::setUseOpenCL(false);
	return 0;
}

static std::string store_decompressed(const std::string& fallback, const std::vector<uint8_t>& data)
{
	std::string filename = cimbar::zstd_header_check::get_filename(data.data(), data.size());
	cimbar::zstd_decompressor<std::stringstream> f;
	f.write((const char*)data.data(), data.size());
	return filename.empty() ? fallback : filename;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size < 3)
		return -1;
	cimbar::Config::update(kModes[data[0] % 5]);   // Config is thread_local static state: set per input
	uint8_t flags = data[1];
	bool fountain = !(flags & 1);
	bool preprocess = flags & 2;
	int color_correct = (flags >> 2) % 3;
	bool undistort = flags & 16;

	std::vector<uint8_t> buf(data + 2, data + size);
	cv::Mat raw;
	try {
		raw = cv::imdecode(buf, cv::IMREAD_COLOR);
	} catch (const cv::Exception&) {
		return 0;
	}
	if (raw.empty())
		return 0;   // the CLI's cv::imread would fail the same way; nothing to decode

	try {
		cv::UMat img = raw.getUMat(cv::ACCESS_RW);
		cv::cvtColor(img, img, cv::COLOR_BGR2RGB);
#if !FUZZ_NO_DESKEW
		if (undistort)
		{
			Undistort<SimpleCameraCalibration> und;
			und.undistort(img, img);
		}
		Extractor ext;
		int res = ext.extract(img, img);
		if (!res)
			return 0;
		if (res == Extractor::NEEDS_SHARPEN)
			preprocess = true;
#else
		(void)undistort;
#endif
		Decoder d;
		if (fountain)
		{
			fountain_decoder_sink sink(cimbar::Config::fountain_chunk_size(), store_decompressed);
			d.decode_fountain(img, sink, preprocess, color_correct);
		}
		else
		{
			std::stringstream out;
			d.decode(img, out, preprocess, color_correct);
		}
	} catch (const cv::Exception&) {
		// OpenCV signals bad arguments by exception; the CLI would terminate. Not a memory bug.
	}
	return 0;
}
