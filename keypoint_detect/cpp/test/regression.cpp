#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <opencv2/imgcodecs.hpp>

#include "features/aliked.h"
#include "features/superpoint.h"
#include "features/traqpoint.h"
#include "matchers/lightglue.h"

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Function>
void rejects(Function function, const std::string& message) {
    try {
        function();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(message);
}

class Probe : public SuperPoint {
public:
    Probe() : SuperPoint(512, 4, 4) {}
    using FeatureExtractor::inference;
    mutable std::atomic<int> active{0};
    mutable std::atomic<bool> overlap{false};

protected:
    InputTensor preprocess(const cv::Mat& image) const override {
        if (active.fetch_add(1) != 0) overlap = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        return SuperPoint::preprocess(image);
    }
    RawFeatures postprocess(const std::vector<Ort::Value>& outputs) const override {
        RawFeatures result = SuperPoint::postprocess(outputs);
        --active;
        return result;
    }
};

Features prefix(const Features& source, int count) {
    Features result;
    result.keypoints.assign(source.keypoints.begin(), source.keypoints.begin() + count);
    result.keypoints_norm = source.keypoints_norm.rowRange(0, count);
    result.descriptors = source.descriptors.rowRange(0, count);
    return result;
}
}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 3) throw std::invalid_argument("Usage: regression case keypoint-root");
        const std::string test = argv[1], root = argv[2];
        const char* configured_provider = std::getenv("KEYPOINT_TEST_PROVIDER");
        const std::string provider = configured_provider ? configured_provider : "CPUExecutionProvider";
        const std::string model = root + "/models/superpoint/superpoint_512x512.q.onnx";
        const cv::Mat image = cv::imread(root + "/assets/1.jpg");
        require(!image.empty(), "test image is missing");
        if (test == "channels") {
            Aliked aliked;
            rejects([&] { aliked.load_model(model, "CPUExecutionProvider", 1); },
                    "ALIKED accepted a grayscale model");
            rejects([&] { aliked.extract(image); }, "extract succeeded after a rejected load");
            TraqPoint traqpoint;
            rejects([&] { traqpoint.load_model(model, "CPUExecutionProvider", 1); },
                    "TraqPoint accepted a grayscale model");
        } else if (test == "buffer") {
            Probe extractor;
            extractor.load_model(model, provider, 1);
            rejects([&] { extractor.inference({}); }, "short input was accepted");
        } else if (test == "concurrency") {
            Probe extractor;
            extractor.load_model(model, provider, 1);
            std::atomic<bool> start{false};
            auto extract = [&] {
                while (!start.load()) std::this_thread::yield();
                return extractor.extract(image);
            };
            auto first = std::async(std::launch::async, extract);
            auto second = std::async(std::launch::async, extract);
            start = true;
            const Features a = first.get(), b = second.get();
            require(!extractor.overlap, "extract calls shared mutable state concurrently");
            require(extractor.break_copy_ms_ >= 0 && !extractor.break_desc_shape_.empty(),
                    "legacy profiling fields are unavailable after extraction");
            require(a.keypoints == b.keypoints &&
                    cv::norm(a.descriptors, b.descriptors, cv::NORM_INF) == 0,
                    "concurrent extraction produced inconsistent results");
        } else if (test == "empty") {
            SuperPoint extractor(512, 4, 4);
            extractor.load_model(model, provider, 1);
            const Features empty = extractor.extract(cv::Mat::zeros(512, 512, CV_8UC3));
            require(empty.size() == 0, "blank image produced keypoints");
            LightGlue matcher(0.0);
            matcher.load_model(root + "/models/superpoint/lightglue_for_superpoint_512_depth1.fp16.onnx",
                               provider, 1);
            require(matcher.match(empty, empty).size() == 0, "empty features produced matches");
        } else if (test == "lightglue") {
            SuperPoint extractor(512, 4, 4);
            extractor.load_model(model, provider, 1);
            const Features features = extractor.extract(image);
            require(features.size() >= 257, "test image has too few keypoints");
            LightGlue matcher(0.0);
            matcher.load_model(root + "/models/superpoint/lightglue_for_superpoint_512_depth1.fp16.onnx",
                               provider, 1);
            for (const int count : {128, 257}) {
                const Features first = prefix(features, 128), second = prefix(features, count);
                const Matches matches = matcher.match(first, second);
                require(matches.size() > 0, "identical feature prefixes produced no matches");
                for (int row = 0; row < matches.size(); ++row) {
                    require(matches.indices.at<int>(row, 0) < first.size() &&
                            matches.indices.at<int>(row, 1) < second.size(),
                            "padding leaked into matches");
                }
            }
            Features invalid = prefix(features, 128);
            invalid.descriptors = cv::Mat::zeros(128, 64, CV_32F);
            rejects([&] { matcher.match(prefix(features, 128), invalid); },
                    "invalid second descriptor dimension was accepted");
        } else {
            throw std::invalid_argument("Unknown test " + test);
        }
        std::cout << "PASS " << test << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
