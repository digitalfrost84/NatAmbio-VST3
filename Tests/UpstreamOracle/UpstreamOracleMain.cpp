#include "nae.hpp"

extern "C" {
#include "xtc.h"
}

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr const char* kUpstreamCommit =
    "6723da8807807aacc71b5d60610dc4f6b808a120";

class Arguments {
public:
    Arguments(int argc, char** argv)
    {
        for (int i = 1; i < argc; ++i) {
            const std::string key = argv[i];
            if (key.rfind("--", 0) != 0)
                throw std::runtime_error("Unexpected positional argument: " + key);
            if (i + 1 >= argc || std::string(argv[i + 1]).rfind("--", 0) == 0)
                throw std::runtime_error("Missing value for " + key);
            values_[key] = argv[++i];
        }
    }

    std::string require(const std::string& key) const
    {
        const auto it = values_.find(key);
        if (it == values_.end())
            throw std::runtime_error("Missing required argument " + key);
        return it->second;
    }

    int integer(const std::string& key) const { return std::stoi(require(key)); }
    double real(const std::string& key) const { return std::stod(require(key)); }

private:
    std::map<std::string, std::string> values_;
};

template <typename T>
std::vector<T> readBinary(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input)
        throw std::runtime_error("Cannot open input: " + path.string());
    const std::streamoff bytes = input.tellg();
    if (bytes < 0 || bytes % static_cast<std::streamoff>(sizeof(T)) != 0)
        throw std::runtime_error("Invalid binary input length: " + path.string());
    std::vector<T> result(static_cast<size_t>(bytes) / sizeof(T));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(result.data()), bytes);
    if (!input)
        throw std::runtime_error("Failed reading input: " + path.string());
    return result;
}

template <typename T>
void writeBinary(const fs::path& path, const std::vector<T>& data)
{
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output)
        throw std::runtime_error("Cannot create output: " + path.string());
    output.write(reinterpret_cast<const char*>(data.data()),
                 static_cast<std::streamsize>(data.size() * sizeof(T)));
    if (!output)
        throw std::runtime_error("Failed writing output: " + path.string());
}

void runXtc(const Arguments& args)
{
    const fs::path outputDir = args.require("--output");
    const int sampleRate = args.integer("--sample-rate");
    const int filterLen = args.integer("--filter-len");
    const int azimuth = args.integer("--azimuth");
    const int itdUs = args.integer("--itd");
    const double ildDb = args.real("--ild");
    const double ildAlpha = args.real("--ild-alpha");
    const int delaySamples = static_cast<int>(
        std::lround(static_cast<double>(itdUs) * 1.0e-6 * sampleRate));

    if (sampleRate <= 0 || filterLen < 2 || delaySamples <= 0)
        throw std::runtime_error("Invalid XTC sample rate, filter length, or delay");
    if (filterLen <= 31 * delaySamples) {
        throw std::runtime_error(
            "Refusing undefined upstream XTC domain: filter_len must exceed 31*delay");
    }

    std::vector<double> direct(static_cast<size_t>(filterLen));
    std::vector<double> cross(static_cast<size_t>(filterLen));
    const int rc = ::process(itdUs, ildDb, ildAlpha, azimuth, sampleRate,
                             filterLen, direct.data(), cross.data());
    if (rc != 0)
        throw std::runtime_error("Upstream XTC process failed with code " + std::to_string(rc));

    fs::create_directories(outputDir);
    writeBinary(outputDir / "xtc_direct.f64", direct);
    writeBinary(outputDir / "xtc_cross.f64", cross);

    std::ofstream metadata(outputDir / "metadata.json");
    metadata << std::setprecision(17)
             << "{\n"
             << "  \"mode\": \"xtc\",\n"
             << "  \"upstream_commit\": \"" << kUpstreamCommit << "\",\n"
             << "  \"sample_rate\": " << sampleRate << ",\n"
             << "  \"filter_len\": " << filterLen << ",\n"
             << "  \"azimuth_deg\": " << azimuth << ",\n"
             << "  \"itd_us\": " << itdUs << ",\n"
             << "  \"itd_samples\": " << delaySamples << ",\n"
             << "  \"ild_db\": " << ildDb << ",\n"
             << "  \"ild_alpha\": " << ildAlpha << "\n"
             << "}\n";
}

void runNae(const Arguments& args)
{
    const fs::path inputPath = args.require("--input");
    const fs::path outputDir = args.require("--output");
    const int sampleRate = args.integer("--sample-rate");
    const int blockSize = args.integer("--block-size");
    const int covsteps = args.integer("--covsteps");
    const double gainMain = args.real("--gain-main-linear");
    const double gainAmb = args.real("--gain-amb-linear");

    if (sampleRate <= 0 || blockSize <= 1 || covsteps <= 0)
        throw std::runtime_error("Invalid NAE sample rate, block size, or covsteps");

    const auto interleaved = readBinary<float>(inputPath);
    if ((interleaved.size() % 2) != 0)
        throw std::runtime_error("NAE input must contain interleaved stereo float32 samples");
    const size_t frames = interleaved.size() / 2;
    if ((frames % static_cast<size_t>(blockSize)) != 0)
        throw std::runtime_error("NAE input frame count must be a whole number of blocks");

    std::vector<float> left(static_cast<size_t>(blockSize));
    std::vector<float> right(static_cast<size_t>(blockSize));
    std::vector<float> outLeft(static_cast<size_t>(blockSize));
    std::vector<float> outRight(static_cast<size_t>(blockSize));
    std::vector<float> output(interleaved.size(), 0.0f);

    NAE oracle("compiled-upstream-oracle", 0);
    oracle.setQuiet();
    oracle.setSampleCount(blockSize);
    oracle.setCovStepsLength(covsteps);
    oracle.setMainGain(gainMain);
    oracle.setAmbGain(gainAmb);
    oracle.setSurrGain(1.0);
    oracle.load(0, SCHED_OTHER);

    for (size_t offset = 0; offset < frames; offset += static_cast<size_t>(blockSize)) {
        for (int i = 0; i < blockSize; ++i) {
            const size_t source = 2 * (offset + static_cast<size_t>(i));
            left[static_cast<size_t>(i)] = interleaved[source];
            right[static_cast<size_t>(i)] = interleaved[source + 1];
        }

        oracle.fillInputBuffer(LEFT, left.data());
        oracle.fillInputBuffer(RIGHT, right.data());
        oracle.signal();
        oracle.wait();

        std::fill(outLeft.begin(), outLeft.end(), 0.0f);
        std::fill(outRight.begin(), outRight.end(), 0.0f);
        oracle.fillOutputBuffer(LEFT, outLeft.data());
        oracle.fillOutputBuffer(RIGHT, outRight.data());

        for (int i = 0; i < blockSize; ++i) {
            const size_t destination = 2 * (offset + static_cast<size_t>(i));
            output[destination] = outLeft[static_cast<size_t>(i)];
            output[destination + 1] = outRight[static_cast<size_t>(i)];
        }
    }

    fs::create_directories(outputDir);
    writeBinary(outputDir / "nae_out.f32", output);
    std::ofstream metadata(outputDir / "metadata.json");
    metadata << std::setprecision(17)
             << "{\n"
             << "  \"mode\": \"nae_front\",\n"
             << "  \"upstream_commit\": \"" << kUpstreamCommit << "\",\n"
             << "  \"sample_rate\": " << sampleRate << ",\n"
             << "  \"block_size\": " << blockSize << ",\n"
             << "  \"covsteps\": " << covsteps << ",\n"
             << "  \"gain_main_linear\": " << gainMain << ",\n"
             << "  \"gain_amb_linear\": " << gainAmb << ",\n"
             << "  \"frames\": " << frames << ",\n"
             << "  \"latency_convention\": \"synchronous_dsp_no_jack_transport\"\n"
             << "}\n";
}

void printUsage()
{
    std::cerr
        << "Usage:\n"
        << "  natambio_upstream_oracle --mode xtc --output DIR --sample-rate N"
           " --filter-len N --azimuth N --itd N --ild X --ild-alpha X\n"
        << "  natambio_upstream_oracle --mode nae --input stereo.f32 --output DIR"
           " --sample-rate N --block-size N --covsteps N"
           " --gain-main-linear X --gain-amb-linear X\n";
}

} // namespace

int main(int argc, char** argv)
{
    try {
        const Arguments args(argc, argv);
        const std::string mode = args.require("--mode");
        if (mode == "xtc")
            runXtc(args);
        else if (mode == "nae")
            runNae(args);
        else
            throw std::runtime_error("Unknown oracle mode: " + mode);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "natambio_upstream_oracle: " << error.what() << "\n";
        printUsage();
        return 2;
    }
}
