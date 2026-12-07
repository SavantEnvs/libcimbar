// Fuzz the `cimbar --encode` path and round-trip it through the decoder, as upstream's
// EncoderRoundTripTest/testStreaming does: Encoder::create_fountain_encoder (zstd_compressor,
// fountain_encoder_stream / wirehair encode), Encoder::encode_next (reed_solomon_stream,
// CimbWriter/CimbEncoder, Interleave) -> Decoder::decode_fountain -> fountain_decoder_sink ->
// zstd_decompressor. If the file is reassembled it must equal the input (abort otherwise).
// Input: byte0 = mode selector, byte1 = compression level selector, rest = file contents.
#include <utility>
#include "cimb_translator/Config.h"
#include "compression/zstd_decompressor.h"
#include "encoder/Decoder.h"
#include "encoder/Encoder.h"
#include "fountain/fountain_decoder_sink.h"

#include <opencv2/core.hpp>
#include <opencv2/core/ocl.hpp>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

static const int kModes[] = {4, 8, 66, 67, 68};

extern "C" int LLVMFuzzerInitialize(int*, char***)
{
	cv::setNumThreads(0);
	cv::ocl::setUseOpenCL(false);
	return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size < 3 || size > 2 + 16384)   // keep each round trip to a few frames
		return -1;
	cimbar::Config::update(kModes[data[0] % 5]);
	int level = data[1] % 7;            // CLI -z: 0 == no compression
	std::string input((const char*)data + 2, size - 2);

	std::stringstream in(input);
	Encoder enc;
	enc.set_encode_id(109);              // the CLI's encode id
	fountain_encoder_stream::ptr fes = enc.create_fountain_encoder(in, "fuzz.bin", level);
	if (!fes || !fes->good())
		return 0;

	std::string recovered;
	bool stored = false;
	auto on_store = [&](const std::string& fallback, const std::vector<uint8_t>& bytes) {
		stored = true;
		if (level <= 0)
			recovered.assign((const char*)bytes.data(), bytes.size());
		else
		{
			cimbar::zstd_decompressor<std::stringstream> dec;
			if (dec.write((const char*)bytes.data(), bytes.size()))
				recovered = dec.str();
		}
		return fallback;
	};
	Decoder dec;
	fountain_decoder_sink sink(cimbar::Config::fountain_chunk_size(), on_store);
	for (int i = 0; i < 8 && !sink.num_done(); ++i)
	{
		std::optional<cv::Mat> frame = enc.encode_next(*fes);
		if (!frame)
			break;
		dec.decode_fountain(*frame, sink);
	}
	if (stored && recovered != input)
		abort();   // lossless round trip of a clean, undistorted frame failed
	return 0;
}
