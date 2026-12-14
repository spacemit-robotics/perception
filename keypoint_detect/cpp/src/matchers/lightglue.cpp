/**
 * @file matchers/lightglue.cpp
 * @brief LightGlue inference and match post-processing.
 */

#include "matchers/lightglue.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

LightGlue::LightGlue(double filter_threshold) : filter_threshold_(filter_threshold) {}

void LightGlue::load_model(const std::string& model_path, const std::string& provider,
                            int num_threads) {
    model_.load(model_path, provider, num_threads);
}

int LightGlue::descriptor_dim() const {
    for (size_t i = 0; i < model_.input_names().size(); ++i) {
        if (model_.input_names()[i].rfind("desc", 0) == 0) {
            const std::vector<int64_t> shape = model_.input_shape(i);
            return shape.back() > 0 ? static_cast<int>(shape.back()) : -1;
        }
    }
    return -1;
}

Matches LightGlue::match(const Features& feats0, const Features& feats1) const {
    if (!model_.loaded()) {
        throw std::runtime_error("load_model() must be called before match()");
    }
    const int expected_dim = descriptor_dim();
    if (expected_dim > 0 && feats0.descriptor_dim() != expected_dim) {
        throw std::invalid_argument(
            "LightGlue model expects " + std::to_string(expected_dim) + "-dim descriptors, got " +
            std::to_string(feats0.descriptor_dim()) +
            "; use a matching extractor model or the MNN matcher");
    }
    if (feats0.size() != feats1.size()) {
        throw std::invalid_argument(
            "LightGlue models in this demo expect the same keypoint count for both images");
    }
    const int num_keypoints = feats0.size();
    const int descriptor_dim = feats0.descriptor_dim();

    // (2, N, 2) keypoints and (2, N, D) descriptors, stacked image0 then image1.
    std::vector<float> keypoints(static_cast<size_t>(2 * num_keypoints * 2));
    std::vector<float> descriptors(static_cast<size_t>(2 * num_keypoints * descriptor_dim));
    const cv::Mat kpts_list[2] = {feats0.keypoints_norm, feats1.keypoints_norm};
    const cv::Mat desc_list[2] = {feats0.descriptors, feats1.descriptors};
    for (int image = 0; image < 2; ++image) {
        std::copy_n(kpts_list[image].ptr<float>(), static_cast<size_t>(num_keypoints * 2),
                    keypoints.data() + static_cast<size_t>(image) * num_keypoints * 2);
        std::copy_n(
            desc_list[image].ptr<float>(), static_cast<size_t>(num_keypoints * descriptor_dim),
            descriptors.data() + static_cast<size_t>(image) * num_keypoints * descriptor_dim);
    }

    // Bind inputs by name: "desc*" gets descriptors, "keypoints"/"kpts*" gets keypoints.
    std::vector<Ort::Value> inputs;
    for (const std::string& name : model_.input_names()) {
        if (name.rfind("desc", 0) == 0) {
            inputs.push_back(
                OrtModel::make_tensor(descriptors.data(), {2, num_keypoints, descriptor_dim}));
        } else if (name.rfind("keypoints", 0) == 0 || name.rfind("kpts", 0) == 0) {
            inputs.push_back(OrtModel::make_tensor(keypoints.data(), {2, num_keypoints, 2}));
        } else {
            throw std::invalid_argument("Unexpected LightGlue input name: " + name);
        }
    }
    const std::vector<Ort::Value> outputs = model_.run(inputs);

    const std::vector<int64_t> shape = tensor_shape(outputs[0]);
    cv::Mat scores(static_cast<int>(shape[1]), static_cast<int>(shape[2]), CV_32F);
    std::copy_n(outputs[0].GetTensorData<float>(), static_cast<size_t>(shape[1] * shape[2]),
                scores.ptr<float>());
    return postprocess(scores);
}

Matches LightGlue::postprocess(const cv::Mat& scores) const {
    const int num_keypoints = scores.rows;

    // Image 0 -> image 1: best column per row, and the reverse.
    std::vector<int> best_0to1(static_cast<size_t>(num_keypoints));
    std::vector<float> best_score_0to1(static_cast<size_t>(num_keypoints));
    std::vector<int> best_1to0(static_cast<size_t>(num_keypoints));
    for (int row = 0; row < num_keypoints; ++row) {
        const float* row_ptr = scores.ptr<float>(row);
        const int best =
            static_cast<int>(std::max_element(row_ptr, row_ptr + num_keypoints) - row_ptr);
        best_0to1[static_cast<size_t>(row)] = best;
        best_score_0to1[static_cast<size_t>(row)] = row_ptr[best];
    }
    for (int col = 0; col < num_keypoints; ++col) {
        int best_row = 0;
        float best_value = scores.at<float>(0, col);
        for (int row = 1; row < num_keypoints; ++row) {
            if (scores.at<float>(row, col) > best_value) {
                best_value = scores.at<float>(row, col);
                best_row = row;
            }
        }
        best_1to0[static_cast<size_t>(col)] = best_row;
    }

    std::vector<cv::Vec2i> kept;
    Matches matches;
    for (int i = 0; i < num_keypoints; ++i) {
        const int match = best_0to1[static_cast<size_t>(i)];
        const bool is_mutual = best_1to0[static_cast<size_t>(match)] == i;
        const float confidence = std::exp(best_score_0to1[static_cast<size_t>(i)]);
        if (is_mutual && confidence > filter_threshold_) {
            kept.emplace_back(i, match);
            matches.scores.push_back(confidence);
        }
    }
    matches.indices = cv::Mat(static_cast<int>(kept.size()), 2, CV_32S, kept.data()).clone();
    if (kept.empty()) {
        matches.indices = cv::Mat(0, 2, CV_32S);
    }
    return matches;
}
