// Fuzz the fountain-chunk reassembly + decompression stage of the cimbar receiver:
// fountain_decoder_sink::decode_frame (FountainMetadata header, wirehair decoder) and, once a file
// is reassembled, the CLI's decompress_on_store logic: zstd_header_check::get_filename and
// cimbar::zstd_decompressor (in memory instead of to a file).
// Input: byte0 = mode selector, rest = a stream of decoded chunks, cut into fountain_chunk_size()
// pieces exactly like cimbard_fountain_decode does.
#include <utility>  // FountainDecoder.h uses std::exchange without including it
#include "cimb_translator/Config.h"
#include "compression/zstd_decompressor.h"
#include "compression/zstd_header_check.h"
#include "fountain/fountain_decoder_sink.h"
#include "util/File.h"

#include <cstdint>
#include <sstream>
#include <vector>

static const int kModes[] = {4, 8, 66, 67, 68};

static std::string store_decompressed(const std::string& fallback, const std::vector<uint8_t>& data)
{
	std::string filename = cimbar::zstd_header_check::get_filename(data.data(), data.size());
	if (!filename.empty())
		filename = File::basename(filename);
	cimbar::zstd_decompressor<std::stringstream> f;
	f.write((const char*)data.data(), data.size());
	return filename.empty() ? fallback : filename;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size < 2)
		return -1;
	cimbar::Config::update(kModes[data[0] % 5]);
	data++; size--;
	unsigned chunk = cimbar::Config::fountain_chunk_size();
	fountain_decoder_sink sink(chunk, store_decompressed);
	chunk = sink.chunk_size();
	std::vector<char> frame(chunk, 0);
	for (size_t off = 0; off < size; off += chunk)
	{
		size_t n = std::min<size_t>(chunk, size - off);
		std::fill(frame.begin(), frame.end(), 0);
		std::copy(data + off, data + off + n, frame.begin());
		sink.decode_frame(frame.data(), chunk);
	}
	return 0;
}
